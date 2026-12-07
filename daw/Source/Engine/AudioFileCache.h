#pragma once

#include <juce_audio_formats/juce_audio_formats.h>
#include <map>
#include <memory>

namespace cadence
{

// Loads audio files into memory, converted to the engine's sample rate.
// Used from the message thread only; the audio thread gets shared pointers.
class AudioFileCache
{
public:
    AudioFileCache();

    using Buffer = std::shared_ptr<const juce::AudioBuffer<float>>;

    Buffer get (const juce::File& file, double targetSampleRate);

    struct Info { bool ok = false; double sampleRate = 0; int channels = 0; juce::int64 lengthSamples = 0;
                  juce::int64 bwfTimeReference = -1; double lengthSeconds() const { return sampleRate > 0 ? lengthSamples / sampleRate : 0.0; } };
    Info getInfo (const juce::File& file);

    void clear() { cache.clear(); }
    void purgeUnused();

    juce::AudioFormatManager& getFormatManager() { return formats; }

private:
    juce::AudioFormatManager formats;
    std::map<juce::String, Buffer> cache;
};

} // namespace cadence
