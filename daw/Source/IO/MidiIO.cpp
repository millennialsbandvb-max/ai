#include "MidiIO.h"

namespace cadence::MidiIO
{

static const char* majorKeys[] = { "Cb", "Gb", "Db", "Ab", "Eb", "Bb", "F", "C", "G", "D", "A", "E", "B", "F#", "C#" };
static const char* minorKeys[] = { "Ab", "Eb", "Bb", "F", "C", "G", "D", "A", "E", "B", "F#", "C#", "G#", "D#", "A#" };

bool parseKey (const juce::String& key, int& sharpsOrFlats, bool& minor)
{
    const auto tonic = key.upToFirstOccurrenceOf (" ", false, false).trim();
    minor = key.containsIgnoreCase ("minor");
    auto& table = minor ? minorKeys : majorKeys;
    for (int i = 0; i < 15; ++i)
        if (tonic.equalsIgnoreCase (table[i]))
        {
            sharpsOrFlats = i - 7;
            return true;
        }
    return false;
}

juce::String keyName (int sharpsOrFlats, bool minor)
{
    const int i = juce::jlimit (0, 14, sharpsOrFlats + 7);
    return juce::String (minor ? minorKeys[i] : majorKeys[i]) + (minor ? " minor" : " major");
}

ImportedFile read (const juce::File& file)
{
    ImportedFile result;
    juce::FileInputStream in (file);
    juce::MidiFile midi;
    int fileType = 1;
    if (! in.openedOk() || ! midi.readFrom (in, true, &fileType))
        return result;
    result.ok = true;

    const short timeFormat = midi.getTimeFormat();
    double firstTempoSecondsPerQuarter = 0.5;
    bool foundTempo = false;

    // Find tempo, time signature, key and markers in any track.
    for (int t = 0; t < midi.getNumTracks(); ++t)
    {
        const auto* seq = midi.getTrack (t);
        for (int i = 0; i < seq->getNumEvents(); ++i)
        {
            const auto& m = seq->getEventPointer (i)->message;
            if (m.isTempoMetaEvent() && ! foundTempo)
            {
                firstTempoSecondsPerQuarter = m.getTempoSecondsPerQuarterNote();
                foundTempo = true;
            }
            else if (m.isTimeSignatureMetaEvent() && result.timeSigNumerator == 0)
                m.getTimeSignatureInfo (result.timeSigNumerator, result.timeSigDenominator);
            else if (m.isKeySignatureMetaEvent() && result.key.isEmpty())
                result.key = keyName (m.getKeySignatureNumberOfSharpsOrFlats(), ! m.isKeySignatureMajorKey());
        }
    }
    if (foundTempo && firstTempoSecondsPerQuarter > 0)
        result.bpm = 60.0 / firstTempoSecondsPerQuarter;

    auto toBeats = [&] (double ticks) -> double
    {
        if (timeFormat > 0)
            return ticks / timeFormat;
        // SMPTE time: ticks are frames * subframes per second.
        const double fps = (double) -(timeFormat >> 8);
        const double sub = (double) (timeFormat & 0xff);
        const double seconds = ticks / (fps * sub);
        return seconds / firstTempoSecondsPerQuarter;
    };

    for (int t = 0; t < midi.getNumTracks(); ++t)
    {
        juce::MidiMessageSequence seq (*midi.getTrack (t));
        seq.updateMatchedPairs();
        juce::String trackName;
        std::map<int, ImportedTrack> byChannel;   // type 0 files mix channels in one track

        for (int i = 0; i < seq.getNumEvents(); ++i)
        {
            auto* e = seq.getEventPointer (i);
            const auto& m = e->message;
            if (m.isTrackNameEvent() && trackName.isEmpty())
                trackName = m.getTextFromTextMetaEvent();
            else if (m.isTextMetaEvent() && m.getMetaEventType() == 6)
                result.markers.push_back ({ toBeats (m.getTimeStamp()), m.getTextFromTextMetaEvent() });
            else if (m.isNoteOn())
            {
                MidiNote n;
                n.startBeat = toBeats (m.getTimeStamp());
                const double endTicks = e->noteOffObject != nullptr ? e->noteOffObject->message.getTimeStamp()
                                                                    : m.getTimeStamp() + (timeFormat > 0 ? timeFormat / 4 : 1);
                n.lengthBeats = juce::jmax (0.001, toBeats (endTicks) - n.startBeat);
                n.note = m.getNoteNumber();
                n.velocity = m.getFloatVelocity();
                n.channel = m.getChannel();
                byChannel[fileType == 0 ? n.channel : 0].notes.push_back (n);
            }
        }

        for (auto& [channel, track] : byChannel)
        {
            if (track.notes.empty())
                continue;
            track.name = trackName.isNotEmpty() ? trackName : file.getFileNameWithoutExtension();
            if (byChannel.size() > 1)
                track.name << " (Ch " << channel << ")";
            result.tracks.push_back (std::move (track));
        }
    }
    return result;
}

int import (Project& project, const juce::File& file, double atBeat, bool applyTempo, juce::StringArray& log)
{
    auto imported = read (file);
    if (! imported.ok)
    {
        log.add ("Could not read MIDI file " + file.getFileName());
        return 0;
    }

    if (applyTempo)
    {
        if (imported.bpm > 0)
            project.bpm = imported.bpm;
        if (imported.timeSigNumerator > 0 && imported.timeSigDenominator > 0)
        {
            project.timeSigNumerator = imported.timeSigNumerator;
            project.timeSigDenominator = imported.timeSigDenominator;
        }
        if (imported.key.isNotEmpty())
            project.key = imported.key;
        for (auto& m : imported.markers)
            project.markers.push_back ({ m.beat + atBeat, m.name });
        log.add ("Tempo " + juce::String (project.bpm, 2) + " BPM, "
                 + juce::String (project.timeSigNumerator) + "/" + juce::String (project.timeSigDenominator)
                 + ", " + project.key + " (from " + file.getFileName() + ")");
    }

    const double bar = project.beatsPerBar();
    int added = 0;
    for (auto& it : imported.tracks)
    {
        auto& track = project.addTrack (Track::Type::instrument, it.name);
        Region r;
        r.id = Project::newId();
        r.kind = Region::Kind::midi;
        r.name = it.name;
        r.startBeat = atBeat;
        double end = 0.0;
        for (auto& n : it.notes)
            end = juce::jmax (end, n.startBeat + n.lengthBeats);
        r.lengthBeats = juce::jmax (bar, std::ceil (end / bar) * bar);
        r.notes = std::move (it.notes);
        track.regions.push_back (std::move (r));
        log.add ("MIDI track \"" + it.name + "\": " + juce::String ((int) track.regions.back().notes.size()) + " notes");
        ++added;
    }
    return added;
}

bool write (const Project& project, const juce::File& file, juce::String& error)
{
    static constexpr int ppq = 960;
    juce::MidiFile midi;
    midi.setTicksPerQuarterNote (ppq);

    juce::MidiMessageSequence conductor;
    auto add = [] (juce::MidiMessageSequence& seq, juce::MidiMessage m, double beat)
    {
        m.setTimeStamp (std::round (beat * ppq));
        seq.addEvent (m);
    };
    add (conductor, juce::MidiMessage::textMetaEvent (3, project.name), 0);
    add (conductor, juce::MidiMessage::tempoMetaEvent ((int) std::round (60000000.0 / project.bpm)), 0);
    add (conductor, juce::MidiMessage::timeSignatureMetaEvent (project.timeSigNumerator, project.timeSigDenominator), 0);
    int sharps = 0;
    bool minor = false;
    if (parseKey (project.key, sharps, minor))
        add (conductor, juce::MidiMessage::keySignatureMetaEvent (sharps, minor), 0);
    for (auto& m : project.markers)
        add (conductor, juce::MidiMessage::textMetaEvent (6, m.name), m.beat);
    conductor.updateMatchedPairs();
    midi.addTrack (conductor);

    for (auto& t : project.tracks)
    {
        if (t->type != Track::Type::instrument)
            continue;
        juce::MidiMessageSequence seq;
        add (seq, juce::MidiMessage::textMetaEvent (3, t->name), 0);
        for (auto& r : t->regions)
        {
            if (r.kind != Region::Kind::midi || r.muted)
                continue;
            for (auto& n : r.notes)
            {
                if (n.startBeat < 0 || n.startBeat >= r.lengthBeats)
                    continue;
                const double on = r.startBeat + n.startBeat;
                const double off = juce::jmin (r.endBeat(), on + n.lengthBeats);
                add (seq, juce::MidiMessage::noteOn (n.channel, n.note, n.velocity), on);
                add (seq, juce::MidiMessage::noteOff (n.channel, n.note), off);
            }
        }
        seq.sort();
        seq.updateMatchedPairs();
        midi.addTrack (seq);
    }

    file.deleteFile();
    juce::FileOutputStream out (file);
    if (! out.openedOk() || ! midi.writeTo (out, 1))
    {
        error = "Could not write " + file.getFullPathName();
        return false;
    }
    return true;
}

} // namespace cadence::MidiIO
