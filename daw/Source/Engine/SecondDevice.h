#pragma once

#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <atomic>

namespace thinkin
{

// Carries audio from one device's callback to another's when the two run on
// different clocks (an ASIO interface and the computer's built-in headphone
// output, say). The writer pushes blocks at its rate; the reader pulls at its
// own rate, resampling and nudging the ratio so the buffer stays near its
// target fill. Single writer thread, single reader thread, no locks.
class DriftFifo
{
public:
    static constexpr int maxChannels = 8;

    explicit DriftFifo (int capacityFrames = 32768);

    void setWriterRate (double hz) { writerRate.store (hz); }
    void setReaderRate (double hz) { readerRate.store (hz); }
    // Writer and reader block sizes set how much is buffered (the latency).
    void setBlockSizes (int writerBlock, int readerBlock);
    void requestReset() { resetRequested.store (true); }

    // Writer thread. Frames that do not fit are dropped.
    void write (const float* const* channels, int numChannels, int numFrames);

    // Reader thread. Fills numFrames per channel; silence while (re)buffering.
    void read (float* const* channels, int numChannels, int numFrames);

    int getNumReady() const { return fifo.getNumReady(); }
    int getTargetFill() const { return target.load(); }
    int getUnderruns() const { return underruns.load(); }

private:
    juce::AbstractFifo fifo;
    juce::AudioBuffer<float> storage, scratch;
    juce::LagrangeInterpolator interpolators[maxChannels];
    std::atomic<double> writerRate { 48000.0 }, readerRate { 48000.0 };
    std::atomic<int> target { 2048 };
    std::atomic<bool> resetRequested { true };
    std::atomic<int> underruns { 0 };
    bool running = false;          // reader side
    double correction = 1.0;       // reader side, smoothed
};

// A second output device (on Windows: Windows Audio or DirectSound, never
// ASIO) that plays chosen outputs alongside the main interface.
class SecondDevice : private juce::AudioIODeviceCallback
{
public:
    SecondDevice();
    ~SecondDevice() override;

    // The second device's own manager: it offers every device type but ASIO,
    // which only ever drives one interface at a time.
    class Manager : public juce::AudioDeviceManager
    {
    public:
        void createAudioDeviceTypes (juce::OwnedArray<juce::AudioIODeviceType>&) override;
    };

    Manager& getManager() { return manager; }
    void restore (const juce::XmlElement* savedState);   // opens nothing when there is no saved state
    std::unique_ptr<juce::XmlElement> createState() const;
    void close();

    bool isOpen() const;
    juce::String getDeviceName() const;
    int getNumOutputs() const;

    // Main audio thread: the frames for the second device's outputs.
    void push (const float* const* channels, int numChannels, int numFrames, double sampleRate, int blockSize);

private:
    void audioDeviceIOCallbackWithContext (const float* const*, int, float* const* outputs, int numOutputs,
                                           int numSamples, const juce::AudioIODeviceCallbackContext&) override;
    void audioDeviceAboutToStart (juce::AudioIODevice*) override;
    void audioDeviceStopped() override;

    Manager manager;
    DriftFifo fifo;
    std::atomic<int> readerBlock { 512 }, writerBlock { 512 };
    std::atomic<bool> active { false };
    juce::AudioBuffer<float> temp { DriftFifo::maxChannels, 4096 };
    std::array<int, DriftFifo::maxChannels> outputMap {};   // device output -> callback index
};

} // namespace thinkin
