#pragma once

#include "../Model/Project.h"
#include "SerialPort.h"
#include <array>
#include <mutex>

namespace thinkin
{

class AudioEngine;

// Plays the DMX tracks to the lights. A thread works out the 512 channel
// values at the playhead about 40 times a second and sends them to an
// Enttec DMX USB Pro (or compatible). Tracks are merged highest-takes-precedence;
// a value set on the live faders overrides the tracks until released.
class DmxOutput : private juce::Thread, private Project::Listener
{
public:
    static constexpr int numChannels = 512;
    using Frame = std::array<juce::uint8, numChannels>;

    DmxOutput (Project&, AudioEngine&);
    ~DmxOutput() override;

    // ---- the interface
    bool openPort (const juce::String& name, juce::String& error);   // remembered for next time
    void closePort();
    bool isOpen() const;
    juce::String getPortName() const;
    juce::String getStatus() const;

    // ---- live faders (Logic has none; this is thinkin's DMX programmer)
    void setLive (int channel, int value);   // channel 1..512, value 0..255, or -1 to release
    int getLive (int channel) const;
    void releaseAll();
    bool hasLiveValues() const;

    Frame getLastFrame() const;   // what was last sent (or would be, with no interface)

    // ---- the parts the tests use
    struct Show
    {
        struct RegionData { double start = 0, end = 0; std::vector<DmxLane> lanes; };
        struct TrackData { int universe = 1; std::vector<RegionData> regions; };
        std::vector<TrackData> tracks;   // only tracks that should sound: mutes and solos applied
    };
    static Show makeShow (const Project&);
    static void render (const Show&, double beat, Frame& out);
    static std::vector<juce::uint8> enttecPacket (const Frame&);   // "Output Only Send DMX Packet" (label 6)

private:
    void run() override;
    void projectChanged (bool) override { rebuild(); }
    void rebuild();
    void saveSettings();
    juce::File settingsFile() const;

    Project& project;
    AudioEngine& engine;

    mutable std::mutex lock;   // guards show, port, status and lastFrame
    std::shared_ptr<const Show> show;
    SerialPort port;
    juce::String wantedPort, status;
    Frame lastFrame {};
    std::array<std::atomic<int>, numChannels> live;
    juce::uint32 lastRetry = 0;
};

} // namespace thinkin
