#pragma once

#include "../Model/Project.h"
#include "AudioFileCache.h"
#include "PluginHost.h"
#include "SecondDevice.h"
#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include <array>

namespace thinkin
{

// Plays the project. The message thread turns the model into an immutable
// Snapshot (positions in samples, audio files in memory); the audio thread only
// reads the current snapshot. Swapping it happens under callbackLock, which the
// audio thread only ever try-locks, so it never waits on the UI.
class AudioEngine : public juce::AudioIODeviceCallback,
                    private Project::Listener,
                    private juce::AsyncUpdater,
                    private juce::ChangeListener,
                    private juce::Timer
{
public:
    AudioEngine (Project&, PluginHost&);
    ~AudioEngine() override;

    // Opens the audio device (restoring the saved setup). Safe to skip in tests.
    void openAudioDevice();
    void saveDeviceSetup();
    juce::AudioDeviceManager& getDeviceManager() { return deviceManager; }
    SecondDevice& getSecondDevice()               { return secondDevice; }
    AudioFileCache& getFileCache()               { return fileCache; }
    PluginHost& getPluginHost()                  { return pluginHost; }
    juce::MidiMessageCollector& getMidiCollector() { return midiCollector; }

    double getSampleRate() const { return sampleRate; }
    int getBlockSize() const     { return blockSize; }

    // ---- transport
    void play();
    void stop();
    void togglePlay();
    void pause();            // stop where the playhead is (Logic's Pause)
    void toggleRecord();
    bool isPlaying() const   { return playing.load(); }
    bool isRecording() const { return recording.load(); }
    void setPositionBeats (double beats);
    double getPositionBeats() const;
    // The playhead between audio callbacks too (for pictures): moves smoothly
    // instead of in buffer-sized steps.
    double getSmoothPositionBeats() const;
    void setMetronome (bool on) { metronome.store (on); }
    bool isMetronomeOn() const  { return metronome.load(); }
    void setMasterVolumeDb (float db);
    // Highest level since the last call (the meter reads and resets it).
    float takeMasterPeak (int ch) { return ch == 0 ? masterPeakL.exchange (0.0f) : masterPeakR.exchange (0.0f); }
    double getCpuUsage() const { return deviceManager.getCpuUsage(); }

    // Track that receives live MIDI when no instrument track is record-armed.
    void setSelectedTrack (Track* t) { selectedLive.store (t != nullptr ? t->live.get() : nullptr); }

    // ---- MainStage (Perform mode)
    // In Perform mode live MIDI plays the active patch's strips (by key range)
    // instead of the selected track. The patch before keeps sounding until its
    // notes are let go.
    void setPerformMode (bool on);
    bool isPerformMode() const { return performMode.load(); }
    void setActivePatch (const Patch* patch);
    // MIDI controller and program change messages from the keyboard, for the
    // screen controls (read on the message thread).
    struct ControlMessage { int channel, controller, value; bool programChange; };
    std::vector<ControlMessage> takeControlMessages();
    // Controllers mapped to screen controls are kept from the instruments.
    void setControllerBlocked (int cc, bool blocked) { if (cc >= 0 && cc < 128) blockedCC[(size_t) cc].store (blocked); }
    void clearBlockedControllers() { for (auto& b : blockedCC) b.store (false); }
    // DMX piano roll: while a DMX track is selected, notes from the keyboard
    // are passed to the DMX output (which lights that track's groups).
    void setDmxThru (bool on) { dmxThru.store (on); }
    struct NoteMessage { int note; float velocity; bool on; };
    std::vector<NoteMessage> takeDmxNotes();   // called from one thread only (the DMX output)

    // Plays MIDI as if from a keyboard (the on-screen keyboard).
    void injectMidi (const juce::MidiMessage& m);

    // Called after recording stops and new regions were added.
    std::function<void (const juce::StringArray& messages)> onRecordingFinished;

    // ---- instruments and plugins
    void giveDefaultInstrument (Track& t);
    // Replaces the processor in a slot (pass nullptr to empty it).
    void setSlotProcessor (Track& t, int slotIndex /* -1 = instrument */, std::unique_ptr<juce::AudioProcessor> p,
                           const juce::String& builtinId, const juce::PluginDescription& desc);
    void setSlotBypassed (Track& t, int slotIndex, bool bypassed);
    void restoreAllPlugins (juce::StringArray& errors);

    // Rebuilds the playback snapshot now (normally done automatically).
    void rebuildSnapshot();

    // ---- offline rendering (bounces and stem export)
    struct RenderOptions
    {
        std::function<bool (const Track&)> includeTrack;   // null = all tracks
        double startBeat = 0.0, endBeat = 0.0;
        double tailSeconds = 2.0;
        bool applyMasterVolume = true;
    };
    // Renders into the writer. progress() returns false to cancel.
    bool render (const RenderOptions& options, juce::AudioFormatWriter& writer,
                 std::function<bool (double)> progress = {});

    // ---- device callback
    void audioDeviceIOCallbackWithContext (const float* const* inputChannelData, int numInputChannels,
                                           float* const* outputChannelData, int numOutputChannels,
                                           int numSamples, const juce::AudioIODeviceCallbackContext&) override;
    void audioDeviceAboutToStart (juce::AudioIODevice*) override;
    void audioDeviceStopped() override;

private:
    struct Snapshot
    {
        struct Clip
        {
            AudioFileCache::Buffer data;
            juce::int64 start = 0, length = 0, offset = 0, fadeIn = 0, fadeOut = 0;
            float gain = 1.0f;
        };
        struct Event { juce::int64 time; juce::MidiMessage message; };
        struct TrackState
        {
            juce::String id;
            std::shared_ptr<TrackLive> live;
            std::shared_ptr<TrackProcessors> procs;
            bool instrument = false;
            int inputChannel = 0;
            bool stereoInput = false;
            OutputRoute output;
            bool aux = false;
            int inputBus = 0;
            int sendBus[Track::numSends] {};
            std::vector<std::shared_ptr<TrackLive>> feeds, fedBy;   // for implicit solo
            std::vector<Clip> clips;
            std::vector<Event> events;   // sorted by time
            juce::AudioBuffer<float> scratch;
            juce::MidiBuffer midi;
            bool rendered = false;
            // MainStage patch strip: notes it started (by input key), so their
            // note-offs reach it after the patch changes.
            bool perf = false;
            std::array<bool, 128> held {};
            bool sustainDown = false;
            juce::int64 idleSamples = std::numeric_limits<juce::int64>::max() / 2;
        };
        double sampleRate = 48000.0;
        double samplesPerBeat = 24000.0;
        double beatsPerBar = 4.0;
        juce::int64 cycleStart = 0, cycleEnd = 0;
        bool cycle = false;
        int capacity = 512;
        std::vector<std::unique_ptr<TrackState>> tracks;
        std::vector<std::unique_ptr<TrackState>> auxes;      // sorted by input bus
        std::array<int, Project::numBuses> busSlot {};      // bus -> busBuffers index, -1 = unused
        std::vector<juce::AudioBuffer<float>> busBuffers;
        struct OutputState { OutputRoute route; std::shared_ptr<TrackLive> live; };
        std::vector<OutputState> outputs;   // output channel strips in use
        OutputRoute clickOutput;
        bool stereoOutToSecond = false;
        juce::MidiBuffer emptyMidi;
    };

    struct RecordTake
    {
        juce::String trackId;
        juce::File file;
        std::unique_ptr<juce::AudioFormatWriter::ThreadedWriter> writer;
        int inputChannel = 0, numChannels = 1;
        juce::int64 samplesWritten = 0;
    };

    struct RecordedMidi { juce::int64 time; juce::uint8 data[3]; int size; };

    struct RenderContext
    {
        bool playing = false;
        bool recording = false;
        bool metronome = false;
        bool liveInput = false;
        const float* const* inputs = nullptr;
        int numInputs = 0;
        const std::array<int, 128>* inputIndex = nullptr;   // device channel -> inputs[] index
        juce::MidiBuffer* liveMidi = nullptr;
        TrackLive* thruTarget = nullptr;
        bool anyArmedInstrument = false;
        bool perform = false;
        float masterGain = 1.0f;
    };

    void projectChanged (bool structureChanged) override;
    void handleAsyncUpdate() override { rebuildSnapshot(); }
    void timerCallback() override;

    std::unique_ptr<Snapshot> buildSnapshot();
    void prepareAllProcessors();
    void renderChunk (Snapshot&, juce::int64 pos, int num, int outOffset, juce::AudioBuffer<float>& out,
                      const RenderContext&, bool sendAllNotesOff, bool forOffline,
                      const std::function<bool (const juce::String&)>& includeTrack);
    // Logic-style: every input of a newly chosen interface is switched on, so
    // all 18 inputs of an X18 (say) appear in the channel strips' input menus.
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void enableAllChannelsIfNewDevice();
    // Device channel -> index in the callback's channel arrays (only active
    // channels are passed), or -1. Filled when the device starts.
    std::array<int, 128> inputIndex {}, outputIndex {};
    int numDeviceOutputs = 0;
    int mixChannelFor (const OutputRoute&) const;
    void addToDestination (Snapshot&, juce::AudioBuffer<float>& out, const OutputRoute&, const juce::AudioBuffer<float>& src,
                           int srcLeft, int srcRight, int outOffset, int num, float lg, float rg, int lowestBus);
    juce::String lastDeviceKey;

    void renderMetronome (const Snapshot&, juce::int64 pos, int num, int outOffset, juce::AudioBuffer<float>& out);
    void startRecording();
    void finishRecording();
    void drainRecordedMidi();

    Project& project;
    PluginHost& pluginHost;
    AudioFileCache fileCache;
    juce::AudioDeviceManager deviceManager;
    SecondDevice secondDevice;
    juce::MidiMessageCollector midiCollector;
    juce::TimeSliceThread writerThread { "thinkin recorder" };

    juce::CriticalSection callbackLock;
    std::unique_ptr<Snapshot> snapshot;   // guarded by callbackLock

    double sampleRate = 48000.0;
    int blockSize = 512;
    bool deviceRunning = false;

    // transport (audio thread owns positionSamples while running)
    juce::int64 positionSamples = 0;
    std::atomic<juce::int64> publishedPosition { 0 };
    std::atomic<double> publishedAtMs { 0.0 };
    std::atomic<juce::int64> seekRequest { -1 };
    std::atomic<bool> playing { false }, recording { false }, metronome { false }, allNotesOff { false };
    std::atomic<float> masterGain { 1.0f }, masterPeakL { 0.0f }, masterPeakR { 0.0f };
    std::atomic<TrackLive*> selectedLive { nullptr };
    std::atomic<bool> performMode { false }, dmxThru { false };
    juce::AbstractFifo dmxNoteFifo { 1024 };
    std::vector<NoteMessage> dmxNoteData = std::vector<NoteMessage> (1024);
    std::array<std::atomic<bool>, 128> blockedCC {};
    juce::AbstractFifo controlFifo { 1024 };
    std::vector<ControlMessage> controlFifoData = std::vector<ControlMessage> (1024);
    void routePerformMidi (Snapshot::TrackState&, int outOffset, int num, const juce::MidiBuffer& in);

    // metronome voice
    double clickPhase = 0.0, clickFreq = 1000.0;
    int clickSamplesLeft = 0;

    // recording
    std::vector<std::unique_ptr<RecordTake>> takes;   // guarded by callbackLock
    juce::int64 recordStartSample = 0;
    juce::int64 recordLatency = 0;
    juce::AbstractFifo midiFifo { 8192 };
    std::vector<RecordedMidi> midiFifoData = std::vector<RecordedMidi> (8192);
    std::vector<RecordedMidi> recordedMidi;
    juce::String midiRecordTrackId;

    juce::AudioBuffer<float> mixBuffer;
    juce::MidiBuffer liveMidiBuffer;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AudioEngine)
};

} // namespace thinkin
