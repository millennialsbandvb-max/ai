#include "StemsIO.h"
#include "MidiIO.h"

namespace thinkin::StemsIO
{

bool isAudioFile (const juce::File& f)
{
    return f.hasFileExtension ("wav;wave;aif;aiff;aifc;flac;ogg;bwf;caf");
}

bool isMidiFile (const juce::File& f)
{
    return f.hasFileExtension ("mid;midi;smf");
}

int importAudioFiles (Project& project, AudioFileCache& cache, const juce::Array<juce::File>& files,
                      double atBeat, juce::StringArray& log)
{
    struct Item { juce::File file; AudioFileCache::Info info; };
    std::vector<Item> items;
    juce::int64 minRef = std::numeric_limits<juce::int64>::max();
    double refRate = 0.0;

    for (auto& f : files)
    {
        auto info = cache.getInfo (f);
        if (! info.ok)
        {
            log.add ("Skipped " + f.getFileName() + " (not a readable audio file)");
            continue;
        }
        if (info.bwfTimeReference >= 0)
        {
            minRef = juce::jmin (minRef, info.bwfTimeReference);
            refRate = info.sampleRate;
        }
        items.push_back ({ f, info });
    }

    if (project.tracks.empty() && ! items.empty())
        project.sampleRate = items.front().info.sampleRate;

    int added = 0;
    for (auto& it : items)
    {
        double start = atBeat;
        if (it.info.bwfTimeReference >= 0 && minRef != std::numeric_limits<juce::int64>::max())
            start += project.secondsToBeats ((double) (it.info.bwfTimeReference - minRef) / it.info.sampleRate);
        juce::ignoreUnused (refRate);

        auto& track = project.addTrack (Track::Type::audio, it.file.getFileNameWithoutExtension());
        track.stereoInput = it.info.channels > 1;
        Region r;
        r.id = Project::newId();
        r.kind = Region::Kind::audio;
        r.name = it.file.getFileNameWithoutExtension();
        r.audioFile = it.file;
        r.startBeat = start;
        r.lengthBeats = project.secondsToBeats (it.info.lengthSeconds());
        track.regions.push_back (r);
        log.add ("Audio track \"" + track.name + "\" at bar " + project.formatPosition (start).upToFirstOccurrenceOf (" ", false, false));
        ++added;
    }
    return added;
}

int importFolder (Project& project, AudioFileCache& cache, const juce::File& folder, juce::StringArray& log)
{
    auto children = folder.findChildFiles (juce::File::findFiles, false);
    children.sort();

    int added = 0;
    bool tempoApplied = false;
    for (auto& f : children)
        if (isMidiFile (f))
        {
            added += MidiIO::import (project, f, 0.0, ! tempoApplied, log);
            tempoApplied = true;
        }

    juce::Array<juce::File> audio;
    for (auto& f : children)
        if (isAudioFile (f))
            audio.add (f);
    added += importAudioFiles (project, cache, audio, 0.0, log);
    if (! tempoApplied && ! audio.isEmpty())
        log.add ("No MIDI file found, so the tempo was not changed. Set it to match the Logic project.");
    return added;
}

static std::unique_ptr<juce::AudioFormatWriter> createWav (const juce::File& file, double sampleRate, int bits,
                                                          juce::String& error)
{
    file.deleteFile();
    auto stream = file.createOutputStream();
    if (stream == nullptr)
    {
        error = "Could not create " + file.getFullPathName();
        return nullptr;
    }
    juce::WavAudioFormat wav;
    // Time reference 0 = bar 1, so tools that read BWF stamps line the files up.
    auto metadata = juce::WavAudioFormat::createBWAVMetadata ("Exported from thinkin", "thinkin", {},
                                                             juce::Time::getCurrentTime(), 0, {});
    std::unique_ptr<juce::AudioFormatWriter> writer (wav.createWriterFor (stream.get(), sampleRate, 2,
                                                                          bits, metadata, 0));
    if (writer == nullptr)
    {
        error = "Could not create a " + juce::String (bits) + "-bit WAV writer";
        return nullptr;
    }
    stream.release();
    return writer;
}

bool exportStems (Project& project, AudioEngine& engine, const juce::File& folder, const ExportOptions& options,
                  juce::StringArray& log, std::function<bool (double)> progress)
{
    if (! folder.createDirectory())
    {
        log.add ("Could not create " + folder.getFullPathName());
        return false;
    }

    const double endBeat = project.endBeat();
    if (endBeat <= 0.0)
    {
        log.add ("The project has no regions to export.");
        return false;
    }

    std::vector<Track*> toExport;
    for (auto& t : project.tracks)
        if (t->hasChannelStrip() && (! options.skipEmptyTracks || ! t->regions.empty())
            && (options.onlyTrackId.isEmpty() || t->id == options.onlyTrackId))
            toExport.push_back (t.get());

    int index = 0;
    for (auto* track : toExport)
    {
        ++index;
        const auto name = (options.onlyTrackId.isEmpty() ? juce::String (index).paddedLeft ('0', 2) + " " : juce::String())
                          + juce::File::createLegalFileName (track->name) + ".wav";
        const auto file = folder.getChildFile (name);
        juce::String error;
        auto writer = createWav (file, engine.getSampleRate(), options.bitDepth, error);
        if (writer == nullptr)
        {
            log.add (error);
            return false;
        }

        AudioEngine::RenderOptions ro;
        const auto id = track->id;
        ro.includeTrack = [id] (const Track& t) { return t.id == id; };
        ro.startBeat = 0.0;
        ro.endBeat = endBeat;
        ro.applyMasterVolume = false;
        const double base = (double) (index - 1) / (double) toExport.size();
        const double scale = 1.0 / (double) toExport.size();
        const bool ok = engine.render (ro, *writer, [&] (double p) { return ! progress || progress (base + p * scale); });
        writer.reset();
        if (! ok)
        {
            log.add ("Export cancelled.");
            return false;
        }
        log.add ("Wrote " + name);
    }

    bool hasMidi = false;
    for (auto& t : project.tracks)
        if (t->type == Track::Type::instrument && ! t->regions.empty())
            hasMidi = true;

    if (options.includeMidiFile && hasMidi)
    {
        juce::String error;
        const auto midiFile = folder.getChildFile (juce::File::createLegalFileName (project.name) + " - MIDI.mid");
        if (MidiIO::write (project, midiFile, error))
            log.add ("Wrote " + midiFile.getFileName());
        else
            log.add (error);
    }

    if (options.includeInfoFile)
    {
        juce::String info;
        info << "Project: " << project.name << "\n"
             << "Tempo: " << juce::String (project.bpm, 3) << " BPM\n"
             << "Time signature: " << project.timeSigNumerator << "/" << project.timeSigDenominator << "\n"
             << "Key: " << project.key << "\n"
             << "Sample rate: " << juce::String (engine.getSampleRate(), 0) << " Hz\n"
             << "Length: " << juce::String (project.beatsToSeconds (endBeat), 2) << " s (+2 s tail)\n\n"
             << "Every audio file starts at bar 1. In Logic, set the tempo above, then drag all\n"
             << "the files into the Tracks area at bar 1 (or File > Import > Audio File).\n";
        folder.getChildFile ("Project Info.txt").replaceWithText (info);
    }
    return true;
}

bool bounceMix (Project& project, AudioEngine& engine, const juce::File& file, int bitDepth,
                juce::String& error, std::function<bool (double)> progress)
{
    auto writer = createWav (file, engine.getSampleRate(), bitDepth, error);
    if (writer == nullptr)
        return false;
    AudioEngine::RenderOptions ro;
    ro.startBeat = 0.0;
    ro.endBeat = juce::jmax (project.beatsPerBar(), project.endBeat());
    const bool ok = engine.render (ro, *writer, progress);
    if (! ok)
        error = "Bounce cancelled.";
    return ok;
}

} // namespace thinkin::StemsIO
