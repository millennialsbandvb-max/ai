#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <atomic>
#include <map>
#include <memory>
#include <vector>

namespace thinkin
{

//==============================================================================
// Positions in the arrangement are stored in beats (quarter notes) from bar 1,
// just like Logic shows them. The project has one tempo and one time signature.

struct MidiNote
{
    double startBeat = 0.0;      // relative to the start of the region
    double lengthBeats = 0.25;
    int note = 60;
    float velocity = 0.8f;       // 0..1
    int channel = 1;             // 1..16
};

// DMX lighting: one lane per DMX channel, with breakpoints in beats from the
// region start. Values glide in a straight line between points and hold
// before the first and after the last, like Logic's automation.
struct DmxPoint
{
    double beat = 0.0;
    int value = 0;               // 0..255
};

struct DmxLane
{
    int channel = 1;             // 1..512
    std::vector<DmxPoint> points;   // kept in time order
    int valueAt (double beat) const;
};

// DMX piano roll: a note number on a DMX track stands for a group of faders
// (channel -> value). While a note plays, its group is on, scaled by velocity.
struct DmxGroup
{
    juce::String name;
    std::vector<std::pair<int, int>> values;   // channel 1..512, value 0..255
    bool isEmpty() const { return values.empty(); }
};

struct Region
{
    enum class Kind { audio, midi, dmx, video };

    juce::String id;
    Kind kind = Kind::audio;
    juce::String name;
    double startBeat = 0.0;
    double lengthBeats = 4.0;
    bool muted = false;

    // audio regions
    juce::File audioFile;
    double sourceOffsetSeconds = 0.0; // where in the file the region starts
    float gainDb = 0.0f;
    double fadeInSeconds = 0.0;
    double fadeOutSeconds = 0.0;

    // MIDI regions
    std::vector<MidiNote> notes;

    // DMX regions: lanes of channel values, and notes that switch on a group
    // of channel values (the track's DmxGroup for that note number).
    std::vector<DmxLane> dmxLanes;
    DmxLane* findLane (int channel);

    // video regions (sourceOffsetSeconds is the time in the movie the region starts at)
    juce::File videoFile;

    double endBeat() const { return startBeat + lengthBeats; }
};

//==============================================================================
// Values the audio thread reads while playing. They live outside the model so
// faders and mute buttons act at once, without rebuilding the playback state.
struct TrackLive
{
    std::atomic<float> gain { 1.0f };
    std::atomic<float> pan { 0.0f };          // -1..1
    std::atomic<bool> mute { false };
    std::atomic<bool> solo { false };
    std::atomic<bool> armed { false };
    std::atomic<bool> monitor { false };
    std::atomic<float> peakL { 0.0f }, peakR { 0.0f };
    std::atomic<float> sendGain[8] {};        // 0 when the send is empty or muted
    std::atomic<bool> sendPre[8] {};
    // MainStage patch strips: key range and transposition, and whether the
    // strip's patch is the one being played.
    std::atomic<int> lowKey { 0 }, highKey { 127 }, transpose { 0 };
    std::atomic<bool> perfActive { false };
};

//==============================================================================
// Where a channel strip sends its signal: Logic's Output slot. "Stereo Out" is
// the main mix (played on Output 1-2); "Output 3-4" or "Output 5" go straight
// to those interface outputs through an output channel strip.
struct OutputRoute
{
    // device: an output of the main interface. bus: Logic's Bus N, which an Aux
    // channel strip picks up. second: an output of the second device (built-in
    // headphones, say) that plays alongside the main interface.
    enum class Kind { stereoOut, device, none, bus, second };
    Kind kind = Kind::stereoOut;
    int first = 0;          // 0-based output channel (device, second) or bus number - 1 (bus)
    bool stereo = true;

    static OutputRoute stereoOut()                 { return {}; }
    static OutputRoute none()                      { return { Kind::none, 0, true }; }
    static OutputRoute device (int first, bool st) { return { Kind::device, first, st }; }
    static OutputRoute bus (int index)             { return { Kind::bus, index, true }; }
    static OutputRoute second (int first, bool st) { return { Kind::second, first, st }; }

    bool hasStrip() const { return kind == Kind::device || kind == Kind::second; }   // gets an output channel strip
    juce::String label() const;  // "Stereo Out", "Output 3-4", "Output 5", "Bus 2", "Device 2: Output 1-2", "No Output"
    static OutputRoute fromLabel (const juce::String&);
    bool operator== (const OutputRoute& o) const
    {
        return kind == o.kind && (kind == Kind::stereoOut || kind == Kind::none
                                  || (first == o.first && (kind == Kind::bus || stereo == o.stereo)));
    }
    bool operator!= (const OutputRoute& o) const { return ! operator== (o); }
};

// An output channel strip ("Output 3-4"): fader, balance and mute for what the
// tracks routed to that output send there.
struct OutputStrip
{
    float volumeDb = 0.0f;
    float balance = 0.0f;
    bool mute = false;
    std::shared_ptr<TrackLive> live = std::make_shared<TrackLive>();
    void pushToLive();
};

//==============================================================================
// The instrument and insert effects of a track. Built-in instrument or VST3.
struct PluginSlot
{
    juce::String builtinId;                     // "synth" for the built-in synth
    juce::PluginDescription description;        // used when builtinId is empty
    std::unique_ptr<juce::AudioProcessor> processor;
    bool bypassed = false;

    bool isEmpty() const { return processor == nullptr; }
    juce::String displayName() const;
};

struct TrackProcessors
{
    static constexpr int numInserts = 6;

    PluginSlot instrument;
    PluginSlot inserts[numInserts];
};

//==============================================================================
// A send (Logic's Sends slots): a copy of the channel to a bus, before or
// after the fader.
struct Send
{
    int bus = -1;            // 0-based bus, -1 = empty
    float levelDb = 0.0f;
    bool pre = false;        // pre fader (and pre pan); otherwise post pan
    bool mute = false;
    bool isEmpty() const { return bus < 0; }
};

//==============================================================================
// Audio and instrument tracks, and Aux channel strips (which have no regions
// and take their input from a bus).
struct Track
{
    enum class Type { audio, instrument, aux, dmx, video };
    static constexpr int numSends = 8;

    juce::String id;
    Type type = Type::audio;
    juce::String name;
    juce::Colour colour;
    float volumeDb = 0.0f;
    float pan = 0.0f;
    bool mute = false, solo = false, armed = false, monitor = false;
    int inputChannel = 0;        // first device input channel used for recording
    bool stereoInput = false;
    OutputRoute output;
    int inputBus = 0;            // aux: 0-based bus it takes its input from
    Send sends[numSends];
    std::vector<Region> regions;

    // dmx: universe (1 = the Enttec's output). video: where the picture goes,
    // 0 = the Movie window only, n = full screen on display n.
    int dmxUniverse = 1;
    std::map<int, DmxGroup> dmxGroups;   // dmx: note number -> group of faders
    int videoDisplay = 0;
    float videoOpacity = 1.0f;

    // MainStage patch channel strips: the keys this strip plays (a split or a
    // layer) and how far it shifts them.
    int lowKey = 0, highKey = 127, transpose = 0;

    // Audio, instrument and aux tracks have a channel strip; DMX and video tracks do not.
    bool hasChannelStrip() const { return type == Type::audio || type == Type::instrument || type == Type::aux; }
    static bool regionFits (Type t, Region::Kind k)
    {
        return (t == Type::audio && k == Region::Kind::audio) || (t == Type::instrument && k == Region::Kind::midi)
            || (t == Type::dmx && k == Region::Kind::dmx) || (t == Type::video && k == Region::Kind::video);
    }

    std::shared_ptr<TrackLive> live = std::make_shared<TrackLive>();
    std::shared_ptr<TrackProcessors> processors = std::make_shared<TrackProcessors>();
    juce::var pluginStateToLoad;  // filled when a project is read; consumed by PluginHost

    void pushToLive();           // copies volume, pan, mute... into `live`
    Region* findRegion (const juce::String& regionId);
    double endBeat() const;
};

struct Marker
{
    double beat = 0.0;
    juce::String name;
};

//==============================================================================
// MainStage mode: a concert of sets and patches, and the screen controls.
struct ControlTarget
{
    enum class Kind { none, stripVolume, stripPan, pluginParameter, masterVolume, dmxChannel,
                      playStop, nextPatch, previousPatch };
    Kind kind = Kind::none;
    int strip = 0;        // index of the channel strip in the patch
    int slot = -1;        // pluginParameter: -1 = instrument, 0.. = audio effect slot
    int parameter = 0;    // pluginParameter: parameter index; dmxChannel: channel 1..512
    juce::String describe() const;
};

struct ScreenControl
{
    enum class Kind { knob, fader, button, keyboard };
    juce::String id;
    Kind kind = Kind::knob;
    juce::String label;
    juce::Rectangle<float> bounds;   // in the workspace, 0..1 of its width and height
    int midiCC = -1;                 // hardware assignment (-1 = none)
    int midiChannel = 0;             // 0 = any
    float value = 0.0f;              // 0..1
    ControlTarget target;            // default mapping, used by patches that do not map it
};

struct Patch
{
    juce::String id, name;
    std::vector<juce::String> strips;          // ids of channel strips in Project::patchStrips
    std::map<juce::String, ControlTarget> mappings;   // screen control id -> target, for this patch
    int playbackMarker = -1;                   // jump the timeline to this marker on selection (-1 = no)
    bool startPlayback = false;                // and start playing
    bool stopPlayback = false;                 // or stop it
    double tempo = 0.0;                        // set the tempo (0 = leave it)
    int programChange = -1;                    // MIDI program change that selects it (-1 = by position)
};

struct PatchSet
{
    juce::String id, name;
    std::vector<Patch> patches;
};

struct Concert
{
    std::vector<PatchSet> sets;
    std::vector<ScreenControl> controls;
    juce::String activePatchId;
    juce::String releasingPatchId;   // the patch before: it keeps sounding until its notes are let go

    Patch* findPatch (const juce::String& id);
    std::vector<Patch*> allPatches();          // in concert order
    void addDefaultControls();
    bool isEmpty() const { return sets.empty(); }
};

//==============================================================================
class Project
{
public:
    Project();
    ~Project();

    struct Listener
    {
        virtual ~Listener() = default;
        // structure: tracks or regions changed. mixOnly: only mixer values changed.
        virtual void projectChanged (bool structureChanged) = 0;
    };

    // ---- settings
    juce::String name { "Untitled" };
    double bpm = 120.0;
    int timeSigNumerator = 4;
    int timeSigDenominator = 4;
    juce::String key { "C major" };
    double sampleRate = 48000.0;
    double cycleStartBeat = 0.0, cycleEndBeat = 16.0;
    bool cycleEnabled = false;
    float masterVolumeDb = 0.0f;
    OutputRoute clickOutput;     // where the metronome plays (Logic: Metronome Settings > Output)
    std::vector<Marker> markers;

    // Output channel strips, keyed by OutputRoute::label(). Created on demand.
    std::map<juce::String, OutputStrip> outputStrips;
    OutputStrip& outputStrip (const OutputRoute&);
    // Device outputs some track (or the click) is routed to, in channel order.
    std::vector<OutputRoute> usedOutputs() const;
    // Second output device (e.g. built-in headphones) playing alongside the main
    // interface. Its Output 1-2 can also carry a copy of the Stereo Out.
    bool stereoOutToSecond = false;

    std::vector<std::unique_ptr<Track>> tracks;
    std::vector<std::unique_ptr<Track>> auxes;   // Aux channel strips, in the order they were made
    std::vector<std::unique_ptr<Track>> patchStrips;   // MainStage patch channel strips (not in the tracks area)
    Concert concert;

    // MainStage: makes a patch (with one software instrument strip) in a set, and its strips.
    Patch& addPatch (PatchSet& set, const juce::String& name);
    Track& addPatchStrip (Patch& patch, Track::Type type);
    void removePatchStrip (Patch& patch, const juce::String& stripId);
    void removePatch (const juce::String& patchId);

    // Folder the project lives in ("<folder>/<name>.thinkin").
    juce::File projectFile;
    juce::File getAudioFilesFolder() const;   // "<folder>/Audio Files"

    // ---- time helpers
    double beatsPerBar() const       { return timeSigNumerator * 4.0 / timeSigDenominator; }
    double secondsPerBeat() const    { return 60.0 / bpm; }
    double beatsToSeconds (double b) const { return b * secondsPerBeat(); }
    double secondsToBeats (double s) const { return s / secondsPerBeat(); }
    juce::String formatPosition (double beat) const;    // "5 2 3 1" (bar beat div tick)
    double endBeat() const;                             // end of the last region

    // ---- tracks and regions
    Track& addTrack (Track::Type type, const juce::String& name = {});
    void removeTrack (const juce::String& trackId);
    Track* findTrack (const juce::String& trackId);       // tracks, auxes and patch strips
    // Aux channel strips. Picking a bus in a send or output makes one, as in Logic.
    Track& addAux (int bus);
    Track* findAuxForBus (int bus);
    void ensureAuxForBus (int bus);
    void removeAux (const juce::String& auxId);
    // Logic removes an Aux it made for a bus once nothing sends or outputs to that bus.
    void removeUnusedAuxes();
    bool isBusUsed (int bus) const;
    static constexpr int numBuses = 64;
    int indexOf (const Track* t) const;
    Region* findRegion (const juce::String& regionId, Track** owner = nullptr);
    // Cuts `left` at `cut` beats from its start and returns the right-hand part (with a new id).
    Region splitRegion (Region& left, double cut) const;
    void clear();

    static juce::String newId();
    static juce::Colour defaultColourFor (Track::Type type, int index);

    // ---- undo: call beginEdit() before changing tracks or regions.
    void beginEdit (const juce::String& description);
    bool undo();
    bool redo();
    bool canUndo() const { return ! undoStack.empty(); }
    bool canRedo() const { return ! redoStack.empty(); }
    juce::String undoDescription() const { return undoStack.empty() ? juce::String() : undoStack.back().description; }
    void clearUndoHistory();

    // ---- dirty tracking + notifications
    void changed (bool structure = true);
    bool isDirty() const { return dirty; }
    void setClean() { dirty = false; }
    void markDirty() { dirty = true; }

    void addListener (Listener* l)    { listeners.add (l); }
    void removeListener (Listener* l) { listeners.remove (l); }

    // Serialisation of the arrangement (no plugin state) used by undo and save.
    juce::var arrangementToVar (bool includePluginState) const;
    void arrangementFromVar (const juce::var& v, const juce::File& baseFolder);

    // Factory for built-in processors; set by the engine so the model can
    // recreate the instrument of a restored track.
    std::function<void (Track&)> onTrackCreated;

private:
    struct UndoState { juce::String description; juce::var state; };
    std::vector<UndoState> undoStack, redoStack;
    std::map<juce::String, std::unique_ptr<Track>> removedTracks; // kept so undo can bring back their plugins
    bool dirty = false;
    juce::ListenerList<Listener> listeners;

    void restore (const juce::var& state);
};

// Serialisation helpers shared with the project file reader and writer.
juce::var regionToVar (const Region& r, const juce::File& baseFolder);
Region regionFromVar (const juce::var& v, const juce::File& baseFolder);
juce::String pathRelativeTo (const juce::File& f, const juce::File& base);
juce::File resolvePath (const juce::String& path, const juce::File& base);

} // namespace thinkin
