#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <atomic>
#include <map>
#include <memory>
#include <vector>

namespace cadence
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

struct Region
{
    enum class Kind { audio, midi };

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
struct Track
{
    enum class Type { audio, instrument };

    juce::String id;
    Type type = Type::audio;
    juce::String name;
    juce::Colour colour;
    float volumeDb = 0.0f;
    float pan = 0.0f;
    bool mute = false, solo = false, armed = false, monitor = false;
    int inputChannel = 0;        // first device input channel used for recording
    bool stereoInput = false;
    std::vector<Region> regions;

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
    std::vector<Marker> markers;

    std::vector<std::unique_ptr<Track>> tracks;

    // Folder the project lives in ("<folder>/<name>.cadproj").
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
    Track* findTrack (const juce::String& trackId);
    int indexOf (const Track* t) const;
    Region* findRegion (const juce::String& regionId, Track** owner = nullptr);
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

} // namespace cadence
