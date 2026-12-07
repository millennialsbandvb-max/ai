#include "SecondDevice.h"

namespace thinkin
{

//==============================================================================
DriftFifo::DriftFifo (int capacityFrames)
    : fifo (capacityFrames), storage (maxChannels, capacityFrames), scratch (maxChannels, capacityFrames)
{
    storage.clear();
}

void DriftFifo::setBlockSizes (int writerBlock, int readerBlock)
{
    // Enough for one block of each side plus a margin for scheduling jitter.
    const int t = juce::jlimit (256, fifo.getTotalSize() / 3, writerBlock + readerBlock + 512);
    target.store (t);
}

void DriftFifo::write (const float* const* channels, int numChannels, int numFrames)
{
    int start1, size1, start2, size2;
    fifo.prepareToWrite (numFrames, start1, size1, start2, size2);
    for (int ch = 0; ch < maxChannels; ++ch)
    {
        const float* src = ch < numChannels ? channels[ch] : nullptr;
        if (src != nullptr)
        {
            if (size1 > 0) storage.copyFrom (ch, start1, src, size1);
            if (size2 > 0) storage.copyFrom (ch, start2, src + size1, size2);
        }
        else
        {
            if (size1 > 0) storage.clear (ch, start1, size1);
            if (size2 > 0) storage.clear (ch, start2, size2);
        }
    }
    fifo.finishedWrite (size1 + size2);
}

void DriftFifo::read (float* const* channels, int numChannels, int numFrames)
{
    auto silence = [&]
    {
        for (int ch = 0; ch < numChannels; ++ch)
            if (channels[ch] != nullptr)
                juce::FloatVectorOperations::clear (channels[ch], numFrames);
    };

    if (resetRequested.exchange (false))
    {
        fifo.finishedRead (fifo.getNumReady());
        running = false;
    }

    const double ratio = writerRate.load() / juce::jmax (1.0, readerRate.load());
    const int tgt = target.load();
    int ready = fifo.getNumReady();

    if (! running)
    {
        if (ready < tgt)
        {
            silence();
            return;
        }
        running = true;
        correction = 1.0;
        for (auto& i : interpolators)
            i.reset();
    }

    // Far too full (the reader stalled): drop the excess rather than lag behind.
    if (ready > 3 * tgt + (int) (numFrames * ratio))
    {
        fifo.finishedRead (ready - tgt);
        ready = tgt;
    }

    // Nudge the read speed so the fill drifts back to the target. 0.5 % at
    // most, smoothed, so the pitch change is inaudible.
    const double err = (double) (ready - tgt) / (double) tgt;
    const double wanted = 1.0 + juce::jlimit (-0.005, 0.005, err * 0.01);
    correction += (wanted - correction) * 0.05;
    const double speed = ratio * correction;

    const int needed = (int) std::ceil (numFrames * speed) + 8;
    if (needed > scratch.getNumSamples() || ready < needed)
    {
        silence();
        running = false;
        underruns.fetch_add (1);
        return;
    }

    int start1, size1, start2, size2;
    fifo.prepareToRead (needed, start1, size1, start2, size2);
    for (int ch = 0; ch < maxChannels; ++ch)
    {
        if (size1 > 0) scratch.copyFrom (ch, 0, storage, ch, start1, size1);
        if (size2 > 0) scratch.copyFrom (ch, size1, storage, ch, start2, size2);
    }

    int used = 0;
    for (int ch = 0; ch < maxChannels; ++ch)
    {
        float* dst = ch < numChannels ? channels[ch] : nullptr;
        if (dst != nullptr)
            used = interpolators[ch].process (speed, scratch.getReadPointer (ch), dst, numFrames);
        else
        {
            // Keep every interpolator in step even when a channel is not wanted.
            float dummy[64];
            int left = numFrames, u = 0;
            const float* src = scratch.getReadPointer (ch);
            while (left > 0)
            {
                const int n = juce::jmin (left, 64);
                u += interpolators[ch].process (speed, src + u, dummy, n);
                left -= n;
            }
            used = u;
        }
    }
    fifo.finishedRead (juce::jmin (used, size1 + size2));
}

//==============================================================================
void SecondDevice::Manager::createAudioDeviceTypes (juce::OwnedArray<juce::AudioIODeviceType>& types)
{
    juce::AudioDeviceManager::createAudioDeviceTypes (types);
    for (int i = types.size(); --i >= 0;)
        if (types[i]->getTypeName().containsIgnoreCase ("ASIO"))
            types.remove (i);
}

SecondDevice::SecondDevice()
{
    manager.addAudioCallback (this);
}

SecondDevice::~SecondDevice()
{
    manager.removeAudioCallback (this);
    manager.closeAudioDevice();
}

void SecondDevice::restore (const juce::XmlElement* savedState)
{
    if (savedState == nullptr || savedState->getStringAttribute ("audioOutputDeviceName").isEmpty())
        return;
    manager.initialise (0, DriftFifo::maxChannels, savedState, false);
}

std::unique_ptr<juce::XmlElement> SecondDevice::createState() const
{
    if (manager.getCurrentAudioDevice() == nullptr)
        return nullptr;
    return manager.createStateXml();
}

void SecondDevice::close()
{
    manager.closeAudioDevice();
}

bool SecondDevice::isOpen() const
{
    return manager.getCurrentAudioDevice() != nullptr;
}

juce::String SecondDevice::getDeviceName() const
{
    auto* d = manager.getCurrentAudioDevice();
    return d != nullptr ? d->getName() : juce::String();
}

int SecondDevice::getNumOutputs() const
{
    auto* d = manager.getCurrentAudioDevice();
    return d != nullptr ? juce::jmin (DriftFifo::maxChannels, d->getOutputChannelNames().size()) : 0;
}

void SecondDevice::push (const float* const* channels, int numChannels, int numFrames, double sampleRate, int blockSize)
{
    if (! active.load())
        return;
    fifo.setWriterRate (sampleRate);
    if (writerBlock.exchange (blockSize) != blockSize)
        fifo.setBlockSizes (blockSize, readerBlock.load());
    fifo.write (channels, numChannels, numFrames);
}

void SecondDevice::audioDeviceAboutToStart (juce::AudioIODevice* device)
{
    fifo.setReaderRate (device->getCurrentSampleRate());
    readerBlock.store (device->getCurrentBufferSizeSamples());
    fifo.setBlockSizes (writerBlock.load(), readerBlock.load());
    const int needed = juce::jmax (4096, device->getCurrentBufferSizeSamples() * 2);
    temp.setSize (DriftFifo::maxChannels, needed);
    const auto activeOuts = device->getActiveOutputChannels();
    int next = 0;
    for (int ch = 0; ch < DriftFifo::maxChannels; ++ch)
        outputMap[(size_t) ch] = activeOuts[ch] ? next++ : -1;
    fifo.requestReset();
    active.store (true);
}

void SecondDevice::audioDeviceStopped()
{
    active.store (false);
}

void SecondDevice::audioDeviceIOCallbackWithContext (const float* const*, int, float* const* outputs, int numOutputs,
                                                     int numSamples, const juce::AudioIODeviceCallbackContext&)
{
    for (int ch = 0; ch < numOutputs; ++ch)
        if (outputs[ch] != nullptr)
            juce::FloatVectorOperations::clear (outputs[ch], numSamples);

    int done = 0;
    while (done < numSamples)
    {
        const int n = juce::jmin (numSamples - done, temp.getNumSamples());
        fifo.read (temp.getArrayOfWritePointers(), DriftFifo::maxChannels, n);
        for (int ch = 0; ch < DriftFifo::maxChannels; ++ch)
        {
            const int idx = outputMap[(size_t) ch];
            if (idx >= 0 && idx < numOutputs && outputs[idx] != nullptr)
                juce::FloatVectorOperations::copy (outputs[idx] + done, temp.getReadPointer (ch), n);
        }
        done += n;
    }
}

} // namespace thinkin
