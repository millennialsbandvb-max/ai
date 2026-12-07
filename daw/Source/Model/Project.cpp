#include "Project.h"

namespace thinkin
{

juce::String PluginSlot::displayName() const
{
    if (processor == nullptr)
        return {};
    if (builtinId.isNotEmpty())
        return processor->getName();
    return description.name.isNotEmpty() ? description.name : processor->getName();
}

//==============================================================================
void Track::pushToLive()
{
    live->gain.store (volumeDb <= -96.0f ? 0.0f : juce::Decibels::decibelsToGain (volumeDb));
    live->pan.store (pan);
    live->mute.store (mute);
    live->solo.store (solo);
    live->armed.store (armed);
    live->monitor.store (monitor);
}

void OutputStrip::pushToLive()
{
    live->gain.store (volumeDb <= -96.0f ? 0.0f : juce::Decibels::decibelsToGain (volumeDb));
    live->pan.store (balance);
    live->mute.store (mute);
}

juce::String OutputRoute::label() const
{
    switch (kind)
    {
        case Kind::stereoOut: return "Stereo Out";
        case Kind::none:      return "No Output";
        case Kind::device:    break;
    }
    return stereo ? "Output " + juce::String (first + 1) + "-" + juce::String (first + 2)
                  : "Output " + juce::String (first + 1);
}

OutputRoute OutputRoute::fromLabel (const juce::String& text)
{
    const auto s = text.trim();
    if (s.equalsIgnoreCase ("No Output"))
        return none();
    if (! s.startsWithIgnoreCase ("Output "))
        return stereoOut();
    const auto rest = s.fromFirstOccurrenceOf (" ", false, false);
    const int a = rest.upToFirstOccurrenceOf ("-", false, false).getIntValue();
    if (a < 1)
        return stereoOut();
    if (rest.containsChar ('-'))
    {
        const int b = rest.fromFirstOccurrenceOf ("-", false, false).getIntValue();
        if (b != a + 1)
            return stereoOut();
        return a == 1 ? stereoOut() : device (a - 1, true);   // Output 1-2 is the Stereo Out
    }
    return device (a - 1, false);
}

Region* Track::findRegion (const juce::String& regionId)
{
    for (auto& r : regions)
        if (r.id == regionId)
            return &r;
    return nullptr;
}

double Track::endBeat() const
{
    double e = 0.0;
    for (auto& r : regions)
        e = juce::jmax (e, r.endBeat());
    return e;
}

//==============================================================================
Project::Project() = default;
Project::~Project() = default;

juce::File Project::getAudioFilesFolder() const
{
    if (projectFile == juce::File())
        return juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("thinkin Unsaved Audio");
    return projectFile.getParentDirectory().getChildFile ("Audio Files");
}

juce::String Project::formatPosition (double beat) const
{
    // Logic shows "bar beat division tick" with 16th divisions and 240 ticks per 16th.
    beat = juce::jmax (0.0, beat);
    const double beatLen = 4.0 / timeSigDenominator;           // length of one counted beat in quarters
    const double bpb = beatsPerBar();
    const int bar = (int) std::floor (beat / bpb);
    double inBar = beat - bar * bpb;
    const int beatInBar = (int) std::floor (inBar / beatLen);
    double inBeat = inBar - beatInBar * beatLen;
    const double divLen = 0.25;                                 // sixteenths
    const int div = (int) std::floor (inBeat / divLen);
    const int tick = (int) std::floor ((inBeat - div * divLen) / divLen * 240.0);
    return juce::String (bar + 1) + " " + juce::String (beatInBar + 1) + " "
         + juce::String (div + 1) + " " + juce::String (tick + 1).paddedLeft (' ', 3);
}

double Project::endBeat() const
{
    double e = 0.0;
    for (auto& t : tracks)
        e = juce::jmax (e, t->endBeat());
    return e;
}

juce::String Project::newId()
{
    return juce::Uuid().toString().substring (0, 12);
}

juce::Colour Project::defaultColourFor (Track::Type type, int index)
{
    // Audio tracks lean blue, instrument tracks lean green, like Logic's defaults,
    // with a little variation so neighbouring tracks are easy to tell apart.
    static const juce::uint32 audio[] = { 0xff3f8fdb, 0xff2fa7c9, 0xff4f78e0, 0xff35a0b8 };
    static const juce::uint32 inst[]  = { 0xff4fbf5a, 0xff76c043, 0xff3fae7c, 0xff9bc23a };
    auto& table = type == Track::Type::audio ? audio : inst;
    return juce::Colour (table[index % 4]);
}

Track& Project::addTrack (Track::Type type, const juce::String& trackName)
{
    auto t = std::make_unique<Track>();
    t->id = newId();
    t->type = type;
    int count = 0;
    for (auto& existing : tracks)
        if (existing->type == type)
            ++count;
    t->name = trackName.isNotEmpty() ? trackName
                                     : (type == Track::Type::audio ? "Audio " : "Inst ") + juce::String (count + 1);
    t->colour = defaultColourFor (type, count);
    t->pushToLive();
    auto& ref = *t;
    tracks.push_back (std::move (t));
    if (onTrackCreated)
        onTrackCreated (ref);
    return ref;
}

void Project::removeTrack (const juce::String& trackId)
{
    for (auto it = tracks.begin(); it != tracks.end(); ++it)
    {
        if ((*it)->id == trackId)
        {
            removedTracks[trackId] = std::move (*it);
            tracks.erase (it);
            return;
        }
    }
}

Track* Project::findTrack (const juce::String& trackId)
{
    for (auto& t : tracks)
        if (t->id == trackId)
            return t.get();
    return nullptr;
}

int Project::indexOf (const Track* t) const
{
    for (int i = 0; i < (int) tracks.size(); ++i)
        if (tracks[(size_t) i].get() == t)
            return i;
    return -1;
}

Region* Project::findRegion (const juce::String& regionId, Track** owner)
{
    for (auto& t : tracks)
        if (auto* r = t->findRegion (regionId))
        {
            if (owner != nullptr)
                *owner = t.get();
            return r;
        }
    return nullptr;
}

void Project::clear()
{
    tracks.clear();
    removedTracks.clear();
    markers.clear();
    name = "Untitled";
    bpm = 120.0;
    timeSigNumerator = timeSigDenominator = 4;
    key = "C major";
    cycleStartBeat = 0.0;
    cycleEndBeat = 16.0;
    cycleEnabled = false;
    masterVolumeDb = 0.0f;
    clickOutput = OutputRoute::stereoOut();
    outputStrips.clear();
    projectFile = juce::File();
    clearUndoHistory();
    dirty = false;
}

OutputStrip& Project::outputStrip (const OutputRoute& route)
{
    auto& strip = outputStrips[route.label()];
    return strip;
}

std::vector<OutputRoute> Project::usedOutputs() const
{
    std::vector<OutputRoute> used;
    auto add = [&used] (const OutputRoute& r)
    {
        if (r.kind == OutputRoute::Kind::device && std::find (used.begin(), used.end(), r) == used.end())
            used.push_back (r);
    };
    for (auto& t : tracks)
        add (t->output);
    add (clickOutput);
    std::sort (used.begin(), used.end(), [] (const OutputRoute& a, const OutputRoute& b)
    {
        return a.first != b.first ? a.first < b.first : a.stereo && ! b.stereo;
    });
    return used;
}

//==============================================================================
void Project::changed (bool structure)
{
    dirty = true;
    for (auto& t : tracks)
        t->pushToLive();
    for (auto& [label, strip] : outputStrips)
        strip.pushToLive();
    listeners.call ([structure] (Listener& l) { l.projectChanged (structure); });
}

void Project::beginEdit (const juce::String& description)
{
    undoStack.push_back ({ description, arrangementToVar (false) });
    if (undoStack.size() > 200)
        undoStack.erase (undoStack.begin());
    redoStack.clear();
}

bool Project::undo()
{
    if (undoStack.empty())
        return false;
    auto state = undoStack.back();
    undoStack.pop_back();
    redoStack.push_back ({ state.description, arrangementToVar (false) });
    restore (state.state);
    return true;
}

bool Project::redo()
{
    if (redoStack.empty())
        return false;
    auto state = redoStack.back();
    redoStack.pop_back();
    undoStack.push_back ({ state.description, arrangementToVar (false) });
    restore (state.state);
    return true;
}

void Project::clearUndoHistory()
{
    undoStack.clear();
    redoStack.clear();
}

void Project::restore (const juce::var& state)
{
    // Keep the existing track objects (and so their plugins) where the id matches.
    std::map<juce::String, std::unique_ptr<Track>> pool;
    for (auto& t : tracks)
        pool[t->id] = std::move (t);
    tracks.clear();
    for (auto& [id, t] : removedTracks)
        if (pool.find (id) == pool.end())
            pool[id] = std::move (t);
    removedTracks.clear();

    const juce::File base = projectFile.getParentDirectory();
    if (auto* arr = state["tracks"].getArray())
    {
        for (auto& tv : *arr)
        {
            const juce::String tid = tv["id"].toString();
            std::unique_ptr<Track> t;
            if (auto it = pool.find (tid); it != pool.end())
            {
                t = std::move (it->second);
                pool.erase (it);
            }
            else
            {
                t = std::make_unique<Track>();
                t->id = tid;
            }
            t->type = tv["type"].toString() == "instrument" ? Track::Type::instrument : Track::Type::audio;
            t->name = tv["name"].toString();
            t->colour = juce::Colour::fromString (tv["colour"].toString());
            t->volumeDb = (float) (double) tv["volume"];
            t->pan = (float) (double) tv["pan"];
            t->mute = (bool) tv["mute"];
            t->solo = (bool) tv["solo"];
            t->armed = (bool) tv["armed"];
            t->monitor = (bool) tv["monitor"];
            t->inputChannel = (int) tv["input"];
            t->stereoInput = (bool) tv["stereoInput"];
            t->output = OutputRoute::fromLabel (tv["output"].toString());
            t->regions.clear();
            if (auto* regs = tv["regions"].getArray())
                for (auto& rv : *regs)
                    t->regions.push_back (regionFromVar (rv, base));
            const bool needsInstrument = t->type == Track::Type::instrument && t->processors->instrument.isEmpty();
            tracks.push_back (std::move (t));
            if (needsInstrument && onTrackCreated)
                onTrackCreated (*tracks.back());
        }
    }
    for (auto& [id, t] : pool)
        removedTracks[id] = std::move (t);

    changed (true);
}

//==============================================================================
juce::String pathRelativeTo (const juce::File& f, const juce::File& base)
{
    if (base != juce::File() && f.isAChildOf (base))
        return f.getRelativePathFrom (base).replaceCharacter ('\\', '/');
    return f.getFullPathName();
}

juce::File resolvePath (const juce::String& path, const juce::File& base)
{
    if (path.isEmpty())
        return {};
    if (juce::File::isAbsolutePath (path))
        return juce::File (path);
    return base.getChildFile (path);
}

juce::var regionToVar (const Region& r, const juce::File& base)
{
    auto* o = new juce::DynamicObject();
    o->setProperty ("id", r.id);
    o->setProperty ("kind", r.kind == Region::Kind::audio ? "audio" : "midi");
    o->setProperty ("name", r.name);
    o->setProperty ("start", r.startBeat);
    o->setProperty ("length", r.lengthBeats);
    o->setProperty ("muted", r.muted);
    if (r.kind == Region::Kind::audio)
    {
        o->setProperty ("file", pathRelativeTo (r.audioFile, base));
        o->setProperty ("offset", r.sourceOffsetSeconds);
        o->setProperty ("gain", r.gainDb);
        o->setProperty ("fadeIn", r.fadeInSeconds);
        o->setProperty ("fadeOut", r.fadeOutSeconds);
    }
    else
    {
        juce::Array<juce::var> notes;
        for (auto& n : r.notes)
        {
            juce::Array<juce::var> nv { n.startBeat, n.lengthBeats, n.note, n.velocity, n.channel };
            notes.add (nv);
        }
        o->setProperty ("notes", notes);
    }
    return juce::var (o);
}

Region regionFromVar (const juce::var& v, const juce::File& base)
{
    Region r;
    r.id = v["id"].toString();
    if (r.id.isEmpty())
        r.id = Project::newId();
    r.kind = v["kind"].toString() == "midi" ? Region::Kind::midi : Region::Kind::audio;
    r.name = v["name"].toString();
    r.startBeat = (double) v["start"];
    r.lengthBeats = (double) v["length"];
    r.muted = (bool) v["muted"];
    if (r.kind == Region::Kind::audio)
    {
        r.audioFile = resolvePath (v["file"].toString(), base);
        r.sourceOffsetSeconds = (double) v["offset"];
        r.gainDb = (float) (double) v["gain"];
        r.fadeInSeconds = (double) v["fadeIn"];
        r.fadeOutSeconds = (double) v["fadeOut"];
    }
    else if (auto* notes = v["notes"].getArray())
    {
        for (auto& nv : *notes)
        {
            MidiNote n;
            n.startBeat = (double) nv[0];
            n.lengthBeats = (double) nv[1];
            n.note = (int) nv[2];
            n.velocity = (float) (double) nv[3];
            n.channel = juce::jlimit (1, 16, (int) nv[4]);
            r.notes.push_back (n);
        }
    }
    return r;
}

static juce::var slotToVar (const PluginSlot& s)
{
    auto* o = new juce::DynamicObject();
    if (s.processor == nullptr)
        return {};
    o->setProperty ("builtin", s.builtinId);
    if (s.builtinId.isEmpty())
        if (auto xml = s.description.createXml())
            o->setProperty ("description", xml->toString (juce::XmlElement::TextFormat().singleLine()));
    juce::MemoryBlock state;
    s.processor->getStateInformation (state);
    o->setProperty ("state", state.toBase64Encoding());
    o->setProperty ("bypassed", s.bypassed);
    return juce::var (o);
}

juce::var Project::arrangementToVar (bool includePluginState) const
{
    const juce::File base = projectFile.getParentDirectory();
    auto* root = new juce::DynamicObject();
    juce::Array<juce::var> trackArray;
    for (auto& t : tracks)
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("id", t->id);
        o->setProperty ("type", t->type == Track::Type::instrument ? "instrument" : "audio");
        o->setProperty ("name", t->name);
        o->setProperty ("colour", t->colour.toString());
        o->setProperty ("volume", t->volumeDb);
        o->setProperty ("pan", t->pan);
        o->setProperty ("mute", t->mute);
        o->setProperty ("solo", t->solo);
        o->setProperty ("armed", t->armed);
        o->setProperty ("monitor", t->monitor);
        o->setProperty ("input", t->inputChannel);
        o->setProperty ("stereoInput", t->stereoInput);
        o->setProperty ("output", t->output.label());
        juce::Array<juce::var> regs;
        for (auto& r : t->regions)
            regs.add (regionToVar (r, base));
        o->setProperty ("regions", regs);

        if (includePluginState)
        {
            auto* p = new juce::DynamicObject();
            p->setProperty ("instrument", slotToVar (t->processors->instrument));
            juce::Array<juce::var> inserts;
            for (auto& s : t->processors->inserts)
                inserts.add (slotToVar (s));
            p->setProperty ("inserts", inserts);
            o->setProperty ("plugins", juce::var (p));
        }
        trackArray.add (juce::var (o));
    }
    root->setProperty ("tracks", trackArray);
    return juce::var (root);
}

void Project::arrangementFromVar (const juce::var& v, const juce::File& base)
{
    tracks.clear();
    removedTracks.clear();
    if (auto* arr = v["tracks"].getArray())
    {
        for (auto& tv : *arr)
        {
            auto t = std::make_unique<Track>();
            t->id = tv["id"].toString().isNotEmpty() ? tv["id"].toString() : newId();
            t->type = tv["type"].toString() == "instrument" ? Track::Type::instrument : Track::Type::audio;
            t->name = tv["name"].toString();
            t->colour = tv["colour"].toString().isNotEmpty() ? juce::Colour::fromString (tv["colour"].toString())
                                                             : defaultColourFor (t->type, (int) tracks.size());
            t->volumeDb = (float) (double) tv["volume"];
            t->pan = (float) (double) tv["pan"];
            t->mute = (bool) tv["mute"];
            t->solo = (bool) tv["solo"];
            t->armed = false;
            t->monitor = (bool) tv["monitor"];
            t->inputChannel = (int) tv["input"];
            t->stereoInput = (bool) tv["stereoInput"];
            t->output = OutputRoute::fromLabel (tv["output"].toString());
            if (auto* regs = tv["regions"].getArray())
                for (auto& rv : *regs)
                    t->regions.push_back (regionFromVar (rv, base));
            t->pluginStateToLoad = tv["plugins"];
            t->pushToLive();
            tracks.push_back (std::move (t));
        }
    }
}

} // namespace thinkin
