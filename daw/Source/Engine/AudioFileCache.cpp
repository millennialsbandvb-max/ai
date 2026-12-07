#include "AudioFileCache.h"

namespace cadence
{

AudioFileCache::AudioFileCache()
{
    formats.registerBasicFormats();
}

AudioFileCache::Info AudioFileCache::getInfo (const juce::File& file)
{
    Info info;
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
    if (reader == nullptr)
        return info;
    info.ok = true;
    info.sampleRate = reader->sampleRate;
    info.channels = (int) reader->numChannels;
    info.lengthSamples = reader->lengthInSamples;
    const auto ref = reader->metadataValues[juce::WavAudioFormat::bwavTimeReference];
    if (ref.isNotEmpty())
        info.bwfTimeReference = ref.getLargeIntValue();
    return info;
}

AudioFileCache::Buffer AudioFileCache::get (const juce::File& file, double targetSampleRate)
{
    const auto key = file.getFullPathName() + "@" + juce::String (targetSampleRate)
                   + "@" + juce::String (file.getLastModificationTime().toMilliseconds());
    if (auto it = cache.find (key); it != cache.end())
        return it->second;

    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
    if (reader == nullptr || reader->lengthInSamples <= 0)
        return nullptr;

    const int channels = juce::jlimit (1, 2, (int) reader->numChannels);
    const auto length = (int) juce::jmin<juce::int64> (reader->lengthInSamples, std::numeric_limits<int>::max() / 2);
    juce::AudioBuffer<float> raw (channels, length);
    reader->read (&raw, 0, length, 0, true, channels > 1);

    std::shared_ptr<juce::AudioBuffer<float>> result;
    if (std::abs (reader->sampleRate - targetSampleRate) < 1.0)
    {
        result = std::make_shared<juce::AudioBuffer<float>> (std::move (raw));
    }
    else
    {
        const double ratio = reader->sampleRate / targetSampleRate;
        const int outLength = (int) std::ceil (length / ratio);
        result = std::make_shared<juce::AudioBuffer<float>> (channels, outLength);
        for (int ch = 0; ch < channels; ++ch)
        {
            juce::LagrangeInterpolator interp;
            interp.process (ratio, raw.getReadPointer (ch), result->getWritePointer (ch), outLength,
                            length, 0);
        }
    }

    cache[key] = result;
    return result;
}

void AudioFileCache::purgeUnused()
{
    for (auto it = cache.begin(); it != cache.end();)
    {
        if (it->second.use_count() <= 1)
            it = cache.erase (it);
        else
            ++it;
    }
}

} // namespace cadence
