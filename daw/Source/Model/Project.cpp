#include "Project.h"

namespace thinkin
{

juce::var concertToVar (const Concert&);
Concert concertFromVar (const juce::var&);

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
    live->lowKey.store (lowKey);
    live->highKey.store (highKey);
    live->transpose.store (transpose);
    for (int i = 0; i < numSends; ++i)
    {
        const auto& snd = sends[i];
        const bool active = ! snd.isEmpty() && ! snd.mute && snd.levelDb > -96.0f;
        live->sendGain[i].store (active ? juce::Decibels::decibelsToGain (snd.levelDb) : 0.0f);
        live->sendPre[i].store (snd.pre);
    }
}

void OutputStrip::pushToLive()
{
    live->gain.store (volumeDb <= -96.0f ? 0.0f : juce::Decibels::decibelsToGain (volumeDb));
    live->pan.store (balance);
    live->mute.store (mute);
}

juce::String OutputRoute::label() const
{
    const auto out = stereo ? "Output " + juce::String (first + 1) + "-" + juce::String (first + 2)
                            : "Output " + juce::String (first + 1);
    switch (kind)
    {
        case Kind::stereoOut: return "Stereo Out";
        case Kind::none:      return "No Output";
        case Kind::bus:       return "Bus " + juce::String (first + 1);
        case Kind::second:    return "Device 2: " + out;
        case Kind::device:    break;
    }
    return out;
}

OutputRoute OutputRoute::fromLabel (const juce::String& text)
{
    const auto s = text.trim();
    if (s.equalsIgnoreCase ("No Output"))
        return none();
    if (s.startsWithIgnoreCase ("Bus "))
    {
        const int n = s.substring (4).getIntValue();
        return n >= 1 && n <= Project::numBuses ? bus (n - 1) : stereoOut();
    }
    if (s.startsWithIgnoreCase ("Device 2: "))
    {
        auto r = fromLabel (s.substring (10));
        if (r.kind == Kind::stereoOut && s.containsIgnoreCase ("Output 1-2"))
            return second (0, true);
        return r.kind == Kind::device ? second (r.first, r.stereo) : stereoOut();
    }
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

int DmxLane::valueAt (double beat) const
{
    if (points.empty())
        return 0;
    if (beat <= points.front().beat)
        return points.front().value;
    if (beat >= points.back().beat)
        return points.back().value;
    auto it = std::upper_bound (points.begin(), points.end(), beat, [] (double b, const DmxPoint& p) { return b < p.beat; });
    const auto& b = *it;
    const auto& a = *(it - 1);
    if (b.beat - a.beat <= 1e-9)
        return b.value;
    const double t = (beat - a.beat) / (b.beat - a.beat);
    return juce::jlimit (0, 255, (int) std::lround (a.value + (b.value - a.value) * t));
}

DmxLane* Region::findLane (int channel)
{
    for (auto& l : dmxLanes)
        if (l.channel == channel)
            return &l;
    return nullptr;
}

Region Project::splitRegion (Region& r, double cut) const
{
    Region right = r;
    right.id = newId();
    right.startBeat = r.startBeat + cut;
    right.lengthBeats = r.lengthBeats - cut;
    switch (r.kind)
    {
        case Region::Kind::audio:
            right.sourceOffsetSeconds += beatsToSeconds (cut);
            right.fadeInSeconds = 0;
            r.fadeOutSeconds = 0;
            break;
        case Region::Kind::video:
            right.sourceOffsetSeconds += beatsToSeconds (cut);
            break;
        case Region::Kind::midi:
        {
            std::vector<MidiNote> left, rightNotes;
            for (auto& n : r.notes)
            {
                if (n.startBeat < cut) left.push_back (n);
                else { auto m = n; m.startBeat -= cut; rightNotes.push_back (m); }
            }
            r.notes = left;
            right.notes = rightNotes;
            break;
        }
        case Region::Kind::dmx:
        {
            // Notes that start before the cut stay left; those that cross it are cut in two.
            std::vector<MidiNote> left, rightNotes;
            for (auto& n : r.notes)
            {
                if (n.startBeat < cut)
                {
                    auto a = n;
                    if (a.startBeat + a.lengthBeats > cut)
                    {
                        auto b = n;
                        b.startBeat = 0.0;
                        b.lengthBeats = a.startBeat + a.lengthBeats - cut;
                        rightNotes.push_back (b);
                        a.lengthBeats = cut - a.startBeat;
                    }
                    left.push_back (a);
                }
                else { auto m = n; m.startBeat -= cut; rightNotes.push_back (m); }
            }
            r.notes = left;
            right.notes = rightNotes;
        }
            // Keep the light exactly as it was: both halves get a point at the cut.
            for (size_t i = 0; i < r.dmxLanes.size(); ++i)
            {
                auto& l = r.dmxLanes[i];
                auto& rl = right.dmxLanes[i];
                const int v = l.valueAt (cut);
                rl.points.clear();
                rl.points.push_back ({ 0.0, v });
                std::vector<DmxPoint> keep;
                for (auto& pt : l.points)
                {
                    if (pt.beat < cut - 1e-9) keep.push_back (pt);
                    else if (pt.beat > cut + 1e-9) rl.points.push_back ({ pt.beat - cut, pt.value });
                }
                keep.push_back ({ cut, v });
                l.points = keep;
            }
            break;
    }
    r.lengthBeats = cut;
    return right;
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
    static const juce::uint32 dmx[]   = { 0xffd9a23f, 0xffe08a3a, 0xffc9b23a, 0xffe0703f };
    static const juce::uint32 video[] = { 0xffa05fd6, 0xff8a5fe0, 0xffb85fc8, 0xff7d6be0 };
    const juce::uint32* table = type == Track::Type::audio ? audio : type == Track::Type::dmx ? dmx : type == Track::Type::video ? video : inst;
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
                                     : (type == Track::Type::audio ? "Audio " : type == Track::Type::dmx ? "DMX "
                                        : type == Track::Type::video ? "Video " : "Inst ") + juce::String (count + 1);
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
    for (auto& a : auxes)
        if (a->id == trackId)
            return a.get();
    for (auto& p : patchStrips)
        if (p->id == trackId)
            return p.get();
    return nullptr;
}

Track& Project::addAux (int bus)
{
    auto a = std::make_unique<Track>();
    a->id = newId();
    a->type = Track::Type::aux;
    a->inputBus = juce::jlimit (0, numBuses - 1, bus);
    int n = 1;
    for (bool taken = true; taken; )
    {
        taken = false;
        for (auto& existing : auxes)
            if (existing->name == "Aux " + juce::String (n))
            {
                taken = true;
                ++n;
            }
    }
    a->name = "Aux " + juce::String (n);
    a->colour = juce::Colour (0xff8a8f99);
    a->pushToLive();
    auto& ref = *a;
    auxes.push_back (std::move (a));
    return ref;
}

Track* Project::findAuxForBus (int bus)
{
    for (auto& a : auxes)
        if (a->inputBus == bus)
            return a.get();
    return nullptr;
}

void Project::ensureAuxForBus (int bus)
{
    if (bus >= 0 && findAuxForBus (bus) == nullptr)
        addAux (bus);
}

bool Project::isBusUsed (int bus) const
{
    auto feeds = [bus] (const Track& t)
    {
        if (t.output.kind == OutputRoute::Kind::bus && t.output.first == bus)
            return true;
        for (auto& snd : t.sends)
            if (snd.bus == bus)
                return true;
        return false;
    };
    for (auto& t : tracks)
        if (feeds (*t))
            return true;
    for (auto& a : auxes)
        if (a->inputBus != bus && feeds (*a))
            return true;
    for (auto& p : patchStrips)
        if (feeds (*p))
            return true;
    return false;
}

void Project::removeUnusedAuxes()
{
    for (bool again = true; again; )
    {
        again = false;
        for (auto& a : auxes)
            if (! isBusUsed (a->inputBus))
            {
                removeAux (a->id);
                again = true;
                break;
            }
    }
}

void Project::removeAux (const juce::String& auxId)
{
    for (auto it = auxes.begin(); it != auxes.end(); ++it)
        if ((*it)->id == auxId)
        {
            removedTracks[auxId] = std::move (*it);
            auxes.erase (it);
            return;
        }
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
    auxes.clear();
    patchStrips.clear();
    concert = {};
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
    stereoOutToSecond = false;
    outputStrips.clear();
    auxes.clear();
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
        if (r.hasStrip() && std::find (used.begin(), used.end(), r) == used.end())
            used.push_back (r);
    };
    for (auto& t : tracks)
        add (t->output);
    for (auto& a : auxes)
        add (a->output);
    for (auto& p : patchStrips)
        add (p->output);
    add (clickOutput);
    std::sort (used.begin(), used.end(), [] (const OutputRoute& a, const OutputRoute& b)
    {
        if (a.kind != b.kind) return a.kind == OutputRoute::Kind::device;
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
    for (auto& a : auxes)
        a->pushToLive();
    for (auto& p : patchStrips)
        p->pushToLive();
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

// Reads the fields shared by tracks and auxes (everything but id and plugins).
static void readTrackFields (Track& t, const juce::var& tv, const juce::File& base, int index)
{
    const auto type = tv["type"].toString();
    t.type = type == "instrument" ? Track::Type::instrument : type == "aux" ? Track::Type::aux
           : type == "dmx" ? Track::Type::dmx : type == "video" ? Track::Type::video : Track::Type::audio;
    t.dmxUniverse = tv.hasProperty ("dmxUniverse") ? juce::jmax (1, (int) tv["dmxUniverse"]) : 1;
    t.dmxGroups.clear();
    if (auto* groups = tv["dmxGroups"].getArray())
        for (auto& gv : *groups)
        {
            auto& g = t.dmxGroups[juce::jlimit (0, 127, (int) gv["note"])];
            g.name = gv["name"].toString();
            if (auto* vals = gv["values"].getArray())
                for (auto& vv : *vals)
                    g.values.push_back ({ juce::jlimit (1, 512, (int) vv[0]), juce::jlimit (0, 255, (int) vv[1]) });
        }
    t.videoDisplay = juce::jmax (0, (int) tv["videoDisplay"]);
    t.videoOpacity = tv.hasProperty ("videoOpacity") ? (float) (double) tv["videoOpacity"] : 1.0f;
    t.name = tv["name"].toString();
    t.colour = tv["colour"].toString().isNotEmpty() ? juce::Colour::fromString (tv["colour"].toString())
                                                    : Project::defaultColourFor (t.type, index);
    t.volumeDb = (float) (double) tv["volume"];
    t.pan = (float) (double) tv["pan"];
    t.mute = (bool) tv["mute"];
    t.solo = (bool) tv["solo"];
    t.armed = (bool) tv["armed"];
    t.monitor = (bool) tv["monitor"];
    t.inputChannel = (int) tv["input"];
    t.stereoInput = (bool) tv["stereoInput"];
    t.output = OutputRoute::fromLabel (tv["output"].toString());
    t.inputBus = juce::jlimit (0, Project::numBuses - 1, (int) tv["inputBus"]);
    for (auto& snd : t.sends)
        snd = {};
    if (auto* arr = tv["sends"].getArray())
        for (int i = 0; i < juce::jmin (Track::numSends, arr->size()); ++i)
        {
            const auto& sv = arr->getReference (i);
            const auto route = OutputRoute::fromLabel (sv["bus"].toString());
            if (route.kind != OutputRoute::Kind::bus)
                continue;
            t.sends[i].bus = route.first;
            t.sends[i].levelDb = (float) (double) sv["level"];
            t.sends[i].pre = (bool) sv["pre"];
            t.sends[i].mute = (bool) sv["mute"];
        }
    t.regions.clear();
    if (auto* regs = tv["regions"].getArray())
        for (auto& rv : *regs)
            t.regions.push_back (regionFromVar (rv, base));
}

static void readPerformFields (Track& t, const juce::var& tv)
{
    t.lowKey = tv.hasProperty ("lowKey") ? juce::jlimit (0, 127, (int) tv["lowKey"]) : 0;
    t.highKey = tv.hasProperty ("highKey") ? juce::jlimit (0, 127, (int) tv["highKey"]) : 127;
    t.transpose = juce::jlimit (-48, 48, (int) tv["transpose"]);
}

void Project::restore (const juce::var& state)
{
    // Keep the existing track objects (and so their plugins) where the id matches.
    std::map<juce::String, std::unique_ptr<Track>> pool;
    for (auto& t : tracks)
        pool[t->id] = std::move (t);
    for (auto& a : auxes)
        pool[a->id] = std::move (a);
    for (auto& p : patchStrips)
        pool[p->id] = std::move (p);
    tracks.clear();
    auxes.clear();
    patchStrips.clear();
    for (auto& [id, t] : removedTracks)
        if (pool.find (id) == pool.end())
            pool[id] = std::move (t);
    removedTracks.clear();

    const juce::File base = projectFile.getParentDirectory();
    auto take = [&pool] (const juce::String& tid)
    {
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
        return t;
    };
    if (auto* arr = state["tracks"].getArray())
        for (auto& tv : *arr)
        {
            auto t = take (tv["id"].toString());
            readTrackFields (*t, tv, base, (int) tracks.size());
            const bool needsInstrument = t->type == Track::Type::instrument && t->processors->instrument.isEmpty();
            tracks.push_back (std::move (t));
            if (needsInstrument && onTrackCreated)
                onTrackCreated (*tracks.back());
        }
    if (auto* arr = state["auxes"].getArray())
        for (auto& av : *arr)
        {
            auto a = take (av["id"].toString());
            readTrackFields (*a, av, base, 0);
            a->type = Track::Type::aux;
            auxes.push_back (std::move (a));
        }
    if (auto* arr = state["patchStrips"].getArray())
        for (auto& pv : *arr)
        {
            auto p = take (pv["id"].toString());
            readTrackFields (*p, pv, base, 0);
            readPerformFields (*p, pv);
            const bool needsInstrument = p->type == Track::Type::instrument && p->processors->instrument.isEmpty();
            patchStrips.push_back (std::move (p));
            if (needsInstrument && onTrackCreated)
                onTrackCreated (*patchStrips.back());
        }
    concert = concertFromVar (state["concert"]);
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
    o->setProperty ("kind", r.kind == Region::Kind::audio ? "audio" : r.kind == Region::Kind::midi ? "midi"
                          : r.kind == Region::Kind::dmx ? "dmx" : "video");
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
    else if (r.kind == Region::Kind::video)
    {
        o->setProperty ("file", pathRelativeTo (r.videoFile, base));
        o->setProperty ("offset", r.sourceOffsetSeconds);
    }
    else if (r.kind == Region::Kind::dmx)
    {
        juce::Array<juce::var> lanes;
        for (auto& l : r.dmxLanes)
        {
            auto* lo = new juce::DynamicObject();
            lo->setProperty ("channel", l.channel);
            juce::Array<juce::var> pts;
            for (auto& pt : l.points)
                pts.add (juce::Array<juce::var> { pt.beat, pt.value });
            lo->setProperty ("points", pts);
            lanes.add (juce::var (lo));
        }
        o->setProperty ("lanes", lanes);
        juce::Array<juce::var> notes;
        for (auto& n : r.notes)
            notes.add (juce::Array<juce::var> { n.startBeat, n.lengthBeats, n.note, n.velocity, n.channel });
        if (! notes.isEmpty())
            o->setProperty ("notes", notes);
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
    const auto kind = v["kind"].toString();
    r.kind = kind == "midi" ? Region::Kind::midi : kind == "dmx" ? Region::Kind::dmx
           : kind == "video" ? Region::Kind::video : Region::Kind::audio;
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
    else if (r.kind == Region::Kind::video)
    {
        r.videoFile = resolvePath (v["file"].toString(), base);
        r.sourceOffsetSeconds = (double) v["offset"];
    }
    else if (r.kind == Region::Kind::dmx)
    {
        if (auto* lanes = v["lanes"].getArray())
            for (auto& lv : *lanes)
            {
                DmxLane l;
                l.channel = juce::jlimit (1, 512, (int) lv["channel"]);
                if (auto* pts = lv["points"].getArray())
                    for (auto& pv : *pts)
                        l.points.push_back ({ (double) pv[0], juce::jlimit (0, 255, (int) pv[1]) });
                std::sort (l.points.begin(), l.points.end(), [] (auto& a, auto& b) { return a.beat < b.beat; });
                r.dmxLanes.push_back (l);
            }
    }
    if (auto* notes = v["notes"].getArray(); notes != nullptr && (r.kind == Region::Kind::midi || r.kind == Region::Kind::dmx))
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

static juce::var trackToVar (const Track& t, const juce::File& base, bool includePluginState)
{
    auto* o = new juce::DynamicObject();
    o->setProperty ("id", t.id);
    o->setProperty ("type", t.type == Track::Type::instrument ? "instrument" : t.type == Track::Type::aux ? "aux"
                          : t.type == Track::Type::dmx ? "dmx" : t.type == Track::Type::video ? "video" : "audio");
    if (t.type == Track::Type::dmx)
    {
        o->setProperty ("dmxUniverse", t.dmxUniverse);
        juce::Array<juce::var> groups;
        for (auto& [note, g] : t.dmxGroups)
        {
            if (g.isEmpty() && g.name.isEmpty())
                continue;
            auto* go = new juce::DynamicObject();
            go->setProperty ("note", note);
            go->setProperty ("name", g.name);
            juce::Array<juce::var> vals;
            for (auto& [ch, v] : g.values)
                vals.add (juce::Array<juce::var> { ch, v });
            go->setProperty ("values", vals);
            groups.add (juce::var (go));
        }
        if (! groups.isEmpty())
            o->setProperty ("dmxGroups", groups);
    }
    if (t.type == Track::Type::video)
    {
        o->setProperty ("videoDisplay", t.videoDisplay);
        o->setProperty ("videoOpacity", t.videoOpacity);
    }
    o->setProperty ("name", t.name);
    o->setProperty ("colour", t.colour.toString());
    o->setProperty ("volume", t.volumeDb);
    o->setProperty ("pan", t.pan);
    o->setProperty ("mute", t.mute);
    o->setProperty ("solo", t.solo);
    o->setProperty ("armed", t.armed);
    o->setProperty ("monitor", t.monitor);
    o->setProperty ("input", t.inputChannel);
    o->setProperty ("stereoInput", t.stereoInput);
    o->setProperty ("output", t.output.label());
    if (t.type == Track::Type::aux)
        o->setProperty ("inputBus", t.inputBus);
    juce::Array<juce::var> sends;
    int lastUsed = -1;
    for (int i = 0; i < Track::numSends; ++i)
        if (! t.sends[i].isEmpty())
            lastUsed = i;
    for (int i = 0; i <= lastUsed; ++i)
    {
        auto* so = new juce::DynamicObject();
        const auto& snd = t.sends[i];
        so->setProperty ("bus", snd.isEmpty() ? juce::String() : OutputRoute::bus (snd.bus).label());
        so->setProperty ("level", snd.levelDb);
        so->setProperty ("pre", snd.pre);
        so->setProperty ("mute", snd.mute);
        sends.add (juce::var (so));
    }
    if (! sends.isEmpty())
        o->setProperty ("sends", sends);
    juce::Array<juce::var> regs;
    for (auto& r : t.regions)
        regs.add (regionToVar (r, base));
    o->setProperty ("regions", regs);

    if (includePluginState)
    {
        auto* p = new juce::DynamicObject();
        p->setProperty ("instrument", slotToVar (t.processors->instrument));
        juce::Array<juce::var> inserts;
        for (auto& sl : t.processors->inserts)
            inserts.add (slotToVar (sl));
        p->setProperty ("inserts", inserts);
        o->setProperty ("plugins", juce::var (p));
    }
    return juce::var (o);
}

juce::var Project::arrangementToVar (bool includePluginState) const
{
    const juce::File base = projectFile.getParentDirectory();
    auto* root = new juce::DynamicObject();
    juce::Array<juce::var> trackArray, auxArray;
    for (auto& t : tracks)
        trackArray.add (trackToVar (*t, base, includePluginState));
    for (auto& a : auxes)
        auxArray.add (trackToVar (*a, base, includePluginState));
    root->setProperty ("tracks", trackArray);
    root->setProperty ("auxes", auxArray);
    juce::Array<juce::var> stripArray;
    for (auto& p : patchStrips)
    {
        auto v = trackToVar (*p, base, includePluginState);
        if (auto* o = v.getDynamicObject())
        {
            o->setProperty ("lowKey", p->lowKey);
            o->setProperty ("highKey", p->highKey);
            o->setProperty ("transpose", p->transpose);
        }
        stripArray.add (v);
    }
    root->setProperty ("patchStrips", stripArray);
    root->setProperty ("concert", concertToVar (concert));
    return juce::var (root);
}

void Project::arrangementFromVar (const juce::var& v, const juce::File& base)
{
    tracks.clear();
    auxes.clear();
    patchStrips.clear();
    removedTracks.clear();
    auto read = [&] (const juce::var& tv, bool aux)
    {
        auto t = std::make_unique<Track>();
        t->id = tv["id"].toString().isNotEmpty() ? tv["id"].toString() : newId();
        readTrackFields (*t, tv, base, (int) tracks.size());
        t->armed = false;
        if (aux)
            t->type = Track::Type::aux;
        t->pluginStateToLoad = tv["plugins"];
        t->pushToLive();
        (aux ? auxes : tracks).push_back (std::move (t));
    };
    if (auto* arr = v["tracks"].getArray())
        for (auto& tv : *arr)
            read (tv, false);
    if (auto* arr = v["auxes"].getArray())
        for (auto& av : *arr)
            read (av, true);
    if (auto* arr = v["patchStrips"].getArray())
        for (auto& pv : *arr)
        {
            auto t = std::make_unique<Track>();
            t->id = pv["id"].toString().isNotEmpty() ? pv["id"].toString() : newId();
            readTrackFields (*t, pv, base, 0);
            readPerformFields (*t, pv);
            t->armed = false;
            t->pluginStateToLoad = pv["plugins"];
            t->pushToLive();
            patchStrips.push_back (std::move (t));
        }
    concert = concertFromVar (v["concert"]);
}

//==============================================================================
// MainStage
juce::String ControlTarget::describe() const
{
    switch (kind)
    {
        case Kind::none:            return "Unmapped";
        case Kind::stripVolume:     return "Strip " + juce::String (strip + 1) + " Volume";
        case Kind::stripPan:        return "Strip " + juce::String (strip + 1) + " Pan";
        case Kind::pluginParameter: return "Strip " + juce::String (strip + 1) + (slot < 0 ? " Instrument" : " Slot " + juce::String (slot + 1))
                                         + " Param " + juce::String (parameter + 1);
        case Kind::masterVolume:    return "Master Volume";
        case Kind::dmxChannel:      return "DMX Channel " + juce::String (parameter);
        case Kind::playStop:        return "Play/Stop";
        case Kind::nextPatch:       return "Next Patch";
        case Kind::previousPatch:   return "Previous Patch";
    }
    return {};
}

Patch* Concert::findPatch (const juce::String& patchId)
{
    for (auto& set : sets)
        for (auto& p : set.patches)
            if (p.id == patchId)
                return &p;
    return nullptr;
}

std::vector<Patch*> Concert::allPatches()
{
    std::vector<Patch*> all;
    for (auto& set : sets)
        for (auto& p : set.patches)
            all.push_back (&p);
    return all;
}

void Concert::addDefaultControls()
{
    controls.clear();
    auto add = [this] (ScreenControl::Kind kind, const juce::String& label, juce::Rectangle<float> r, ControlTarget target)
    {
        ScreenControl c;
        c.id = Project::newId();
        c.kind = kind;
        c.label = label;
        c.bounds = r;
        c.target = target;
        c.value = kind == ScreenControl::Kind::fader ? 0.75f : kind == ScreenControl::Kind::knob ? 0.5f : 0.0f;
        controls.push_back (c);
    };
    // As MainStage's default keyboard layout: a row of knobs, faders with buttons, and a keyboard.
    for (int i = 0; i < 8; ++i)
    {
        const float x = 0.02f + (float) i * 0.07f;
        ControlTarget knobTarget;
        if (i < 4) { knobTarget.kind = ControlTarget::Kind::stripPan; knobTarget.strip = i; }
        add (ScreenControl::Kind::knob, "Knob " + juce::String (i + 1), { x, 0.03f, 0.06f, 0.18f }, knobTarget);
        ControlTarget faderTarget;
        if (i < 4) { faderTarget.kind = ControlTarget::Kind::stripVolume; faderTarget.strip = i; }
        add (ScreenControl::Kind::fader, "Fader " + juce::String (i + 1), { x, 0.24f, 0.06f, 0.36f }, faderTarget);
        ControlTarget buttonTarget;
        if (i == 0) buttonTarget.kind = ControlTarget::Kind::previousPatch;
        if (i == 1) buttonTarget.kind = ControlTarget::Kind::nextPatch;
        if (i == 2) buttonTarget.kind = ControlTarget::Kind::playStop;
        add (ScreenControl::Kind::button, i == 0 ? "Prev" : i == 1 ? "Next" : i == 2 ? "Play" : "Button " + juce::String (i + 1),
             { x, 0.63f, 0.06f, 0.08f }, buttonTarget);
    }
    ControlTarget master;
    master.kind = ControlTarget::Kind::masterVolume;
    add (ScreenControl::Kind::fader, "Master", { 0.60f, 0.24f, 0.06f, 0.36f }, master);
    add (ScreenControl::Kind::keyboard, "Keyboard", { 0.02f, 0.75f, 0.96f, 0.23f }, {});
}

static juce::var targetToVar (const ControlTarget& t)
{
    auto* o = new juce::DynamicObject();
    o->setProperty ("kind", (int) t.kind);
    o->setProperty ("strip", t.strip);
    o->setProperty ("slot", t.slot);
    o->setProperty ("parameter", t.parameter);
    return juce::var (o);
}

static ControlTarget targetFromVar (const juce::var& v)
{
    ControlTarget t;
    t.kind = (ControlTarget::Kind) juce::jlimit (0, (int) ControlTarget::Kind::previousPatch, (int) v["kind"]);
    t.strip = juce::jmax (0, (int) v["strip"]);
    t.slot = juce::jlimit (-1, TrackProcessors::numInserts - 1, (int) v.getProperty ("slot", -1));
    t.parameter = juce::jmax (0, (int) v["parameter"]);
    return t;
}

juce::var concertToVar (const Concert& c)
{
    auto* root = new juce::DynamicObject();
    juce::Array<juce::var> sets;
    for (auto& set : c.sets)
    {
        auto* so = new juce::DynamicObject();
        so->setProperty ("id", set.id);
        so->setProperty ("name", set.name);
        juce::Array<juce::var> patches;
        for (auto& p : set.patches)
        {
            auto* po = new juce::DynamicObject();
            po->setProperty ("id", p.id);
            po->setProperty ("name", p.name);
            juce::Array<juce::var> strips;
            for (auto& s : p.strips)
                strips.add (s);
            po->setProperty ("strips", strips);
            auto* mo = new juce::DynamicObject();
            for (auto& [controlId, target] : p.mappings)
                mo->setProperty (controlId, targetToVar (target));
            po->setProperty ("mappings", juce::var (mo));
            po->setProperty ("marker", p.playbackMarker);
            po->setProperty ("start", p.startPlayback);
            po->setProperty ("stop", p.stopPlayback);
            po->setProperty ("tempo", p.tempo);
            po->setProperty ("program", p.programChange);
            patches.add (juce::var (po));
        }
        so->setProperty ("patches", patches);
        sets.add (juce::var (so));
    }
    root->setProperty ("sets", sets);
    juce::Array<juce::var> controls;
    for (auto& sc : c.controls)
    {
        auto* co = new juce::DynamicObject();
        co->setProperty ("id", sc.id);
        co->setProperty ("kind", (int) sc.kind);
        co->setProperty ("label", sc.label);
        co->setProperty ("bounds", juce::Array<juce::var> { sc.bounds.getX(), sc.bounds.getY(), sc.bounds.getWidth(), sc.bounds.getHeight() });
        co->setProperty ("cc", sc.midiCC);
        co->setProperty ("channel", sc.midiChannel);
        co->setProperty ("value", sc.value);
        co->setProperty ("target", targetToVar (sc.target));
        controls.add (juce::var (co));
    }
    root->setProperty ("controls", controls);
    root->setProperty ("active", c.activePatchId);
    return juce::var (root);
}

Concert concertFromVar (const juce::var& v)
{
    Concert c;
    if (auto* sets = v["sets"].getArray())
        for (auto& sv : *sets)
        {
            PatchSet set;
            set.id = sv["id"].toString().isNotEmpty() ? sv["id"].toString() : Project::newId();
            set.name = sv["name"].toString();
            if (auto* patches = sv["patches"].getArray())
                for (auto& pv : *patches)
                {
                    Patch p;
                    p.id = pv["id"].toString().isNotEmpty() ? pv["id"].toString() : Project::newId();
                    p.name = pv["name"].toString();
                    if (auto* strips = pv["strips"].getArray())
                        for (auto& s : *strips)
                            p.strips.push_back (s.toString());
                    if (auto* mo = pv["mappings"].getDynamicObject())
                        for (auto& prop : mo->getProperties())
                            p.mappings[prop.name.toString()] = targetFromVar (prop.value);
                    p.playbackMarker = (int) pv.getProperty ("marker", -1);
                    p.startPlayback = (bool) pv["start"];
                    p.stopPlayback = (bool) pv["stop"];
                    p.tempo = (double) pv["tempo"];
                    p.programChange = (int) pv.getProperty ("program", -1);
                    set.patches.push_back (std::move (p));
                }
            c.sets.push_back (std::move (set));
        }
    if (auto* controls = v["controls"].getArray())
        for (auto& cv : *controls)
        {
            ScreenControl sc;
            sc.id = cv["id"].toString().isNotEmpty() ? cv["id"].toString() : Project::newId();
            sc.kind = (ScreenControl::Kind) juce::jlimit (0, (int) ScreenControl::Kind::keyboard, (int) cv["kind"]);
            sc.label = cv["label"].toString();
            if (auto* b = cv["bounds"].getArray(); b != nullptr && b->size() == 4)
                sc.bounds = { (float) (double) b->getReference (0), (float) (double) b->getReference (1),
                              (float) (double) b->getReference (2), (float) (double) b->getReference (3) };
            sc.midiCC = (int) cv.getProperty ("cc", -1);
            sc.midiChannel = (int) cv["channel"];
            sc.value = juce::jlimit (0.0f, 1.0f, (float) (double) cv["value"]);
            sc.target = targetFromVar (cv["target"]);
            c.controls.push_back (sc);
        }
    c.activePatchId = v["active"].toString();
    if (c.findPatch (c.activePatchId) == nullptr)
        c.activePatchId = c.sets.empty() || c.sets.front().patches.empty() ? juce::String() : c.sets.front().patches.front().id;
    return c;
}

Patch& Project::addPatch (PatchSet& set, const juce::String& patchName)
{
    Patch p;
    p.id = newId();
    p.name = patchName;
    set.patches.push_back (p);
    auto& ref = set.patches.back();
    addPatchStrip (ref, Track::Type::instrument);
    return ref;
}

Track& Project::addPatchStrip (Patch& patch, Track::Type type)
{
    auto t = std::make_unique<Track>();
    t->id = newId();
    t->type = type == Track::Type::audio ? Track::Type::audio : Track::Type::instrument;
    t->name = (t->type == Track::Type::instrument ? "Inst " : "Audio ") + juce::String ((int) patch.strips.size() + 1);
    t->colour = defaultColourFor (t->type, (int) patch.strips.size());
    // Audio strips in a patch hear their input live, as in MainStage.
    t->monitor = t->type == Track::Type::audio;
    t->pushToLive();
    auto& ref = *t;
    patch.strips.push_back (t->id);
    patchStrips.push_back (std::move (t));
    if (onTrackCreated)
        onTrackCreated (ref);
    return ref;
}

void Project::removePatchStrip (Patch& patch, const juce::String& stripId)
{
    patch.strips.erase (std::remove (patch.strips.begin(), patch.strips.end(), stripId), patch.strips.end());
    for (auto it = patchStrips.begin(); it != patchStrips.end(); ++it)
        if ((*it)->id == stripId)
        {
            removedTracks[stripId] = std::move (*it);
            patchStrips.erase (it);
            return;
        }
}

void Project::removePatch (const juce::String& patchId)
{
    for (auto& set : concert.sets)
        for (auto it = set.patches.begin(); it != set.patches.end(); ++it)
            if (it->id == patchId)
            {
                auto strips = it->strips;
                for (auto& s : strips)
                    removePatchStrip (*it, s);
                set.patches.erase (it);
                if (concert.activePatchId == patchId)
                {
                    auto all = concert.allPatches();
                    concert.activePatchId = all.empty() ? juce::String() : all.front()->id;
                }
                return;
            }
}

} // namespace thinkin
