#include "AudioEngine.h"
#include "SynthProcessor.h"
#include <set>

namespace thinkin
{

AudioEngine::AudioEngine (Project& p, PluginHost& host)
    : project (p), pluginHost (host)
{
    project.addListener (this);
    project.onTrackCreated = [this] (Track& t)
    {
        if (t.type == Track::Type::instrument)
            giveDefaultInstrument (t);
    };
    writerThread.startThread();
    midiCollector.reset (sampleRate);
    mixBuffer.setSize (2, blockSize);
    liveMidiBuffer.ensureSize (4096);
    rebuildSnapshot();
    startTimerHz (20);
}

AudioEngine::~AudioEngine()
{
    stopTimer();
    if (recording.load())
        finishRecording();
    deviceManager.removeChangeListener (this);
    deviceManager.removeMidiInputDeviceCallback ({}, &midiCollector);
    deviceManager.removeAudioCallback (this);
    deviceManager.closeAudioDevice();
    project.removeListener (this);
    project.onTrackCreated = nullptr;
    {
        const juce::ScopedLock sl (callbackLock);
        snapshot.reset();
    }
    writerThread.stopThread (2000);
}

void AudioEngine::openAudioDevice()
{
    std::unique_ptr<juce::XmlElement> saved;
    if (auto* settings = pluginHost.getSettings())
        saved = settings->getXmlValue ("audioDeviceState");

    auto error = deviceManager.initialise (8, 2, saved.get(), true);
    if (error.isNotEmpty())
    {
        DBG ("Audio device: " << error);
    }

    // A saved setup keeps its channel choice; a first run switches on every
    // input and output of the interface.
    if (auto* dev = deviceManager.getCurrentAudioDevice(); dev != nullptr && saved != nullptr
        && saved->getStringAttribute ("thinkinChannels") == "all")
        lastDeviceKey = dev->getTypeName() + "/" + dev->getName();
    enableAllChannelsIfNewDevice();
    deviceManager.addChangeListener (this);

    for (auto& input : juce::MidiInput::getAvailableDevices())
        deviceManager.setMidiInputDeviceEnabled (input.identifier, true);
    deviceManager.addMidiInputDeviceCallback ({}, &midiCollector);
    deviceManager.addAudioCallback (this);

    if (auto* settings = pluginHost.getSettings())
        if (auto second = settings->getXmlValue ("secondDeviceState"))
            secondDevice.restore (second.get());
}

void AudioEngine::changeListenerCallback (juce::ChangeBroadcaster*)
{
    enableAllChannelsIfNewDevice();
}

void AudioEngine::enableAllChannelsIfNewDevice()
{
    auto* dev = deviceManager.getCurrentAudioDevice();
    if (dev == nullptr)
        return;
    const auto key = dev->getTypeName() + "/" + dev->getName();
    if (key == lastDeviceKey)
        return;
    lastDeviceKey = key;
    const int ins = juce::jmin ((int) inputIndex.size(), dev->getInputChannelNames().size());
    const int outs = juce::jmin ((int) outputIndex.size(), dev->getOutputChannelNames().size());
    if (dev->getActiveInputChannels().countNumberOfSetBits() == ins
        && dev->getActiveOutputChannels().countNumberOfSetBits() == outs)
        return;

    auto setup = deviceManager.getAudioDeviceSetup();
    setup.useDefaultInputChannels = false;
    setup.useDefaultOutputChannels = false;
    setup.inputChannels.clear();
    setup.inputChannels.setRange (0, ins, true);
    setup.outputChannels.clear();
    setup.outputChannels.setRange (0, outs, true);
    deviceManager.setAudioDeviceSetup (setup, true);   // sends a change message; the key now matches
}

void AudioEngine::saveDeviceSetup()
{
    if (auto* settings = pluginHost.getSettings())
    {
        if (auto xml = deviceManager.createStateXml())
        {
            xml->setAttribute ("thinkinChannels", "all");
            settings->setValue ("audioDeviceState", xml.get());
        }
        if (auto second = secondDevice.createState())
            settings->setValue ("secondDeviceState", second.get());
        else
            settings->removeValue ("secondDeviceState");
        settings->saveIfNeeded();
    }
}

//==============================================================================
void AudioEngine::play()
{
    playing.store (true);
}

void AudioEngine::stop()
{
    if (recording.load())
    {
        finishRecording();
        return;
    }
    if (! playing.load())
        setPositionBeats (0.0);   // stop while stopped returns to the start, like Logic
    playing.store (false);
    allNotesOff.store (true);
}

void AudioEngine::pause()
{
    if (recording.load())
    {
        finishRecording();
        return;
    }
    playing.store (false);
    allNotesOff.store (true);
}

void AudioEngine::togglePlay()
{
    if (playing.load())
        stop();
    else
        play();
}

void AudioEngine::toggleRecord()
{
    if (recording.load())
        finishRecording();
    else
        startRecording();
}

double AudioEngine::getPositionBeats() const
{
    return (double) publishedPosition.load() / (sampleRate * 60.0 / project.bpm);
}

double AudioEngine::getSmoothPositionBeats() const
{
    const auto pos = publishedPosition.load();
    const double samplesPerBeat = sampleRate * 60.0 / project.bpm;
    if (! playing.load() || ! deviceRunning)
        return (double) pos / samplesPerBeat;
    // Time since the audio thread last moved the playhead, at most two buffers.
    const double elapsed = juce::Time::getMillisecondCounterHiRes() - publishedAtMs.load();
    const double ahead = juce::jlimit (0.0, 2.0 * blockSize, elapsed * 0.001 * sampleRate);
    return ((double) pos + ahead) / samplesPerBeat;
}

void AudioEngine::setPositionBeats (double beats)
{
    const auto samples = (juce::int64) std::llround (juce::jmax (0.0, beats) * sampleRate * 60.0 / project.bpm);
    publishedPosition.store (samples);
    if (deviceRunning)
        seekRequest.store (samples);
    else
        positionSamples = samples;
    allNotesOff.store (true);
}

void AudioEngine::setMasterVolumeDb (float db)
{
    masterGain.store (db <= -96.0f ? 0.0f : juce::Decibels::decibelsToGain (db));
}

//==============================================================================
void AudioEngine::giveDefaultInstrument (Track& t)
{
    juce::String error;
    auto synth = pluginHost.create (SynthProcessor::builtinId, {}, sampleRate, blockSize, error);
    const juce::ScopedLock sl (callbackLock);
    t.processors->instrument.builtinId = SynthProcessor::builtinId;
    t.processors->instrument.processor = std::move (synth);
}

void AudioEngine::setSlotProcessor (Track& t, int slotIndex, std::unique_ptr<juce::AudioProcessor> p,
                                    const juce::String& builtinId, const juce::PluginDescription& desc)
{
    if (p != nullptr)
        PluginHost::prepare (*p, sampleRate, blockSize);

    auto& slot = slotIndex < 0 ? t.processors->instrument : t.processors->inserts[slotIndex];
    std::unique_ptr<juce::AudioProcessor> old;
    {
        const juce::ScopedLock sl (callbackLock);
        old = std::move (slot.processor);
        slot.processor = std::move (p);
        slot.builtinId = builtinId;
        slot.description = desc;
        slot.bypassed = false;
    }
    old.reset();
    rebuildSnapshot();
}

void AudioEngine::setSlotBypassed (Track& t, int slotIndex, bool bypassed)
{
    auto& slot = slotIndex < 0 ? t.processors->instrument : t.processors->inserts[slotIndex];
    const juce::ScopedLock sl (callbackLock);
    slot.bypassed = bypassed;
}

void AudioEngine::restoreAllPlugins (juce::StringArray& errors)
{
    std::vector<Track*> all;
    for (auto& t : project.tracks) all.push_back (t.get());
    for (auto& a : project.auxes)  all.push_back (a.get());
    for (auto& p : project.patchStrips)  all.push_back (p.get());
    for (auto* t : all)
    {
        auto fresh = std::make_shared<TrackProcessors>();
        Track temp;
        temp.type = t->type;
        temp.processors = fresh;
        temp.pluginStateToLoad = t->pluginStateToLoad;
        pluginHost.restoreTrackPlugins (temp, sampleRate, blockSize, errors);
        const juce::ScopedLock sl (callbackLock);
        t->processors = fresh;
        t->pluginStateToLoad = juce::var();
    }
    rebuildSnapshot();
}

void AudioEngine::prepareAllProcessors()
{
    std::vector<Track*> all;
    for (auto& t : project.tracks) all.push_back (t.get());
    for (auto& a : project.auxes)  all.push_back (a.get());
    for (auto& p : project.patchStrips)  all.push_back (p.get());
    for (auto* t : all)
    {
        auto& procs = *t->processors;
        if (procs.instrument.processor != nullptr)
            PluginHost::prepare (*procs.instrument.processor, sampleRate, blockSize);
        for (auto& s : procs.inserts)
            if (s.processor != nullptr)
                PluginHost::prepare (*s.processor, sampleRate, blockSize);
    }
}

//==============================================================================
void AudioEngine::projectChanged (bool structureChanged)
{
    setMasterVolumeDb (project.masterVolumeDb);
    if (structureChanged)
        triggerAsyncUpdate();
}

std::unique_ptr<AudioEngine::Snapshot> AudioEngine::buildSnapshot()
{
    auto s = std::make_unique<Snapshot>();
    s->sampleRate = sampleRate;
    s->samplesPerBeat = sampleRate * 60.0 / project.bpm;
    s->beatsPerBar = project.beatsPerBar();
    s->cycle = project.cycleEnabled && project.cycleEndBeat > project.cycleStartBeat;
    s->cycleStart = (juce::int64) std::llround (project.cycleStartBeat * s->samplesPerBeat);
    s->cycleEnd = (juce::int64) std::llround (project.cycleEndBeat * s->samplesPerBeat);
    s->emptyMidi.ensureSize (512);
    const double spb = s->samplesPerBeat;

    s->capacity = blockSize;
    std::vector<Track*> all;
    for (auto& t : project.tracks)
        if (t->hasChannelStrip())   // DMX and video tracks make no sound
            all.push_back (t.get());
    for (auto& a : project.auxes)
        all.push_back (a.get());
    std::set<const Track*> perfStrips;
    for (auto& p : project.patchStrips)
    {
        all.push_back (p.get());
        perfStrips.insert (p.get());
    }
    for (auto* t : all)
    {
        auto ts = std::make_unique<Snapshot::TrackState>();
        ts->id = t->id;
        ts->perf = perfStrips.count (t) > 0;
        ts->aux = t->type == Track::Type::aux;
        ts->inputBus = t->inputBus;
        for (int i = 0; i < Track::numSends; ++i)
            ts->sendBus[i] = t->sends[i].bus;
        ts->live = t->live;
        ts->procs = t->processors;
        ts->output = t->output;
        ts->instrument = t->type == Track::Type::instrument;
        ts->inputChannel = t->inputChannel;
        ts->stereoInput = t->stereoInput;

        int channels = 2;
        auto considerSlot = [&channels] (const PluginSlot& slot)
        {
            if (slot.processor != nullptr)
                channels = juce::jmax (channels, slot.processor->getTotalNumInputChannels(),
                                       slot.processor->getTotalNumOutputChannels());
        };
        considerSlot (t->processors->instrument);
        for (auto& slot : t->processors->inserts)
            considerSlot (slot);
        ts->scratch.setSize (channels, blockSize);
        ts->midi.ensureSize (4096);

        for (auto& r : t->regions)
        {
            if (r.muted)
                continue;
            const auto regionStart = (juce::int64) std::llround (r.startBeat * spb);
            const auto regionEnd = (juce::int64) std::llround (r.endBeat() * spb);

            if (r.kind == Region::Kind::audio && ! ts->instrument)
            {
                auto data = fileCache.get (r.audioFile, sampleRate);
                if (data == nullptr)
                    continue;
                Snapshot::Clip c;
                c.data = data;
                c.start = regionStart;
                c.length = regionEnd - regionStart;
                c.offset = (juce::int64) std::llround (r.sourceOffsetSeconds * sampleRate);
                c.gain = juce::Decibels::decibelsToGain (r.gainDb);
                c.fadeIn = (juce::int64) (r.fadeInSeconds * sampleRate);
                c.fadeOut = (juce::int64) (r.fadeOutSeconds * sampleRate);
                ts->clips.push_back (c);
            }
            else if (r.kind == Region::Kind::midi && ts->instrument)
            {
                for (auto& n : r.notes)
                {
                    if (n.startBeat >= r.lengthBeats || n.startBeat < 0.0)
                        continue;
                    const auto on = (juce::int64) std::llround ((r.startBeat + n.startBeat) * spb);
                    const auto off = juce::jmin (regionEnd, (juce::int64) std::llround ((r.startBeat + n.startBeat + n.lengthBeats) * spb));
                    if (off <= on)
                        continue;
                    ts->events.push_back ({ on, juce::MidiMessage::noteOn (n.channel, n.note, n.velocity) });
                    ts->events.push_back ({ off, juce::MidiMessage::noteOff (n.channel, n.note) });
                }
            }
        }
        std::stable_sort (ts->events.begin(), ts->events.end(), [] (const auto& a, const auto& b)
        {
            if (a.time != b.time)
                return a.time < b.time;
            return a.message.isNoteOff() && ! b.message.isNoteOff();   // note-offs first
        });
        (ts->aux ? s->auxes : s->tracks).push_back (std::move (ts));
    }
    // Auxes run in bus order, so an aux may feed a higher-numbered bus in the same block.
    std::stable_sort (s->auxes.begin(), s->auxes.end(), [] (const auto& a, const auto& b) { return a->inputBus < b->inputBus; });

    // One stereo buffer per bus that something feeds or an aux listens to.
    s->busSlot.fill (-1);
    auto useBus = [&s] (int bus)
    {
        if (bus >= 0 && bus < (int) s->busSlot.size() && s->busSlot[(size_t) bus] < 0)
        {
            s->busSlot[(size_t) bus] = (int) s->busBuffers.size();
            s->busBuffers.emplace_back (2, s->capacity);
        }
    };
    for (auto* group : { &s->tracks, &s->auxes })
        for (auto& ts : *group)
        {
            for (int b : ts->sendBus)
                useBus (b);
            if (ts->output.kind == OutputRoute::Kind::bus)
                useBus (ts->output.first);
            if (ts->aux)
                useBus (ts->inputBus);
        }
    // Implicit solo, as in Logic: a soloed track keeps the auxes it feeds
    // audible, and a soloed aux keeps the channels that feed it audible.
    for (auto& ts : s->tracks)
        for (auto& aux : s->auxes)
        {
            bool feeds = ts->output.kind == OutputRoute::Kind::bus && ts->output.first == aux->inputBus;
            for (int b : ts->sendBus)
                feeds = feeds || b == aux->inputBus;
            if (feeds)
            {
                ts->feeds.push_back (aux->live);
                aux->fedBy.push_back (ts->live);
            }
        }
    for (auto& route : project.usedOutputs())
    {
        auto& strip = project.outputStrip (route);
        strip.pushToLive();
        s->outputs.push_back ({ route, strip.live });
    }
    s->clickOutput = project.clickOutput;
    s->stereoOutToSecond = project.stereoOutToSecond;
    return s;
}

void AudioEngine::rebuildSnapshot()
{
    auto s = buildSnapshot();
    {
        const juce::ScopedLock sl (callbackLock);
        // Patch strips keep their held notes across rebuilds, so no note hangs.
        if (snapshot != nullptr)
            for (auto& ts : s->tracks)
                if (ts->perf)
                    for (auto& old : snapshot->tracks)
                        if (old->id == ts->id)
                        {
                            ts->held = old->held;
                            ts->sustainDown = old->sustainDown;
                            ts->idleSamples = old->idleSamples;
                        }
        std::swap (snapshot, s);
    }
    s.reset();
    fileCache.purgeUnused();
}

//==============================================================================
void AudioEngine::audioDeviceAboutToStart (juce::AudioIODevice* device)
{
    sampleRate = device->getCurrentSampleRate();
    blockSize = juce::jmax (32, device->getCurrentBufferSizeSamples());
    recordLatency = device->getInputLatencyInSamples() + device->getOutputLatencyInSamples();
    auto mapChannels = [] (const juce::BigInteger& active, std::array<int, 128>& map)
    {
        int next = 0;
        for (size_t ch = 0; ch < map.size(); ++ch)
            map[ch] = active[(int) ch] ? next++ : -1;
    };
    mapChannels (device->getActiveInputChannels(), inputIndex);
    mapChannels (device->getActiveOutputChannels(), outputIndex);
    numDeviceOutputs = juce::jmin ((int) outputIndex.size(), device->getOutputChannelNames().size());
    {
        const juce::ScopedLock sl (callbackLock);
        prepareAllProcessors();
        mixBuffer.setSize (2 + numDeviceOutputs + DriftFifo::maxChannels, blockSize);
        midiCollector.reset (sampleRate);
    }
    deviceRunning = true;
    // Positions depend on the sample rate, so rebuild on the message thread.
    triggerAsyncUpdate();
}

void AudioEngine::audioDeviceStopped()
{
    deviceRunning = false;
}

void AudioEngine::audioDeviceIOCallbackWithContext (const float* const* inputs, int numInputs,
                                                    float* const* outputs, int numOutputs,
                                                    int numSamples, const juce::AudioIODeviceCallbackContext&)
{
    for (int ch = 0; ch < numOutputs; ++ch)
        if (outputs[ch] != nullptr)
            juce::FloatVectorOperations::clear (outputs[ch], numSamples);

    const juce::ScopedTryLock sl (callbackLock);
    if (! sl.isLocked() || snapshot == nullptr || std::abs (snapshot->sampleRate - sampleRate) > 0.5)
        return;

    auto& snap = *snapshot;

    const auto seek = seekRequest.exchange (-1);
    if (seek >= 0)
        positionSamples = seek;

    liveMidiBuffer.clear();
    midiCollector.removeNextBlockOfMessages (liveMidiBuffer, numSamples);
    if (dmxThru.load() && ! performMode.load())
        for (const auto meta : liveMidiBuffer)
        {
            const auto m = meta.getMessage();
            if (! m.isNoteOnOrOff())
                continue;
            int start1, size1, start2, size2;
            dmxNoteFifo.prepareToWrite (1, start1, size1, start2, size2);
            if (size1 + size2 < 1)
                break;
            dmxNoteData[(size_t) (size1 > 0 ? start1 : start2)] = { m.getNoteNumber(), m.getFloatVelocity(), m.isNoteOn() };
            dmxNoteFifo.finishedWrite (1);
        }
    if (performMode.load() && ! liveMidiBuffer.isEmpty())
    {
        // Controllers and program changes go to the screen controls too.
        for (const auto meta : liveMidiBuffer)
        {
            const auto m = meta.getMessage();
            if (! (m.isController() || m.isProgramChange()))
                continue;
            int start1, size1, start2, size2;
            controlFifo.prepareToWrite (1, start1, size1, start2, size2);
            if (size1 + size2 < 1)
                break;
            controlFifoData[(size_t) (size1 > 0 ? start1 : start2)]
                = { m.getChannel(), m.isController() ? m.getControllerNumber() : m.getProgramChangeNumber(),
                    m.isController() ? m.getControllerValue() : 0, m.isProgramChange() };
            controlFifo.finishedWrite (1);
        }
    }

    const bool isPlaying = playing.load();
    const bool isRecording = recording.load() && isPlaying;

    // ---- capture recordings
    if (isRecording)
    {
        if (midiRecordTrackId.isNotEmpty())
        {
            for (const auto meta : liveMidiBuffer)
            {
                const auto m = meta.getMessage();
                if (! (m.isNoteOnOrOff() || m.isSustainPedalOn() || m.isSustainPedalOff()))
                    continue;
                int start1, size1, start2, size2;
                midiFifo.prepareToWrite (1, start1, size1, start2, size2);
                if (size1 + size2 < 1)
                    break;
                auto& slot = midiFifoData[(size_t) (size1 > 0 ? start1 : start2)];
                slot.time = positionSamples + meta.samplePosition;
                slot.size = juce::jmin (3, m.getRawDataSize());
                std::memcpy (slot.data, m.getRawData(), (size_t) slot.size);
                midiFifo.finishedWrite (1);
            }
        }
        for (auto& take : takes)
        {
            const float* chans[2] = { nullptr, nullptr };
            bool ok = true;
            for (int c = 0; c < take->numChannels; ++c)
            {
                const int dev = take->inputChannel + c;
                const int in = dev >= 0 && dev < (int) inputIndex.size() ? inputIndex[(size_t) dev] : -1;
                if (in >= 0 && in < numInputs && inputs[in] != nullptr)
                    chans[c] = inputs[in];
                else
                    ok = false;
            }
            if (ok && take->writer->write (chans, numSamples))
                take->samplesWritten += numSamples;
        }
    }

    // ---- render
    RenderContext ctx;
    ctx.playing = isPlaying;
    ctx.recording = isRecording;
    ctx.metronome = metronome.load();
    ctx.liveInput = true;
    ctx.inputs = inputs;
    ctx.numInputs = numInputs;
    ctx.inputIndex = &inputIndex;
    ctx.liveMidi = &liveMidiBuffer;
    ctx.thruTarget = performMode.load() ? nullptr : selectedLive.load();
    ctx.perform = performMode.load();
    for (auto& ts : snap.tracks)
        if (ts->instrument && ts->live->armed.load() && ! ts->perf)
            ctx.anyArmedInstrument = true;

    if (mixBuffer.getNumSamples() < numSamples)
        mixBuffer.setSize (mixBuffer.getNumChannels(), numSamples, false, false, true);
    mixBuffer.clear();

    const int capacity = snap.capacity;
    bool notesOff = allNotesOff.exchange (false);
    int done = 0;
    while (done < numSamples)
    {
        int chunk = juce::jmin (numSamples - done, juce::jmax (1, capacity));
        const bool looping = isPlaying && snap.cycle && ! isRecording && positionSamples < snap.cycleEnd;
        if (looping)
            chunk = (int) juce::jmin<juce::int64> (chunk, snap.cycleEnd - positionSamples);

        renderChunk (snap, positionSamples, chunk, done, mixBuffer, ctx, notesOff, false, nullptr);
        notesOff = false;
        done += chunk;
        if (isPlaying)
        {
            positionSamples += chunk;
            if (looping && positionSamples >= snap.cycleEnd)
            {
                positionSamples = snap.cycleStart;
                notesOff = true;
            }
        }
    }
    if (isPlaying)
    {
        // The position of the start of the next buffer, which is heard about
        // now; stamped so pictures can move smoothly in between.
        publishedPosition.store (positionSamples);
        publishedAtMs.store (juce::Time::getMillisecondCounterHiRes());
    }

    // Stereo Out (channels 0-1 of the mix) plays on Output 1-2, as in Logic.
    const float master = masterGain.load();
    mixBuffer.applyGain (0, 0, numSamples, master);
    mixBuffer.applyGain (1, 0, numSamples, master);
    masterPeakL.store (juce::jmax (masterPeakL.load(), mixBuffer.getMagnitude (0, 0, numSamples)));
    masterPeakR.store (juce::jmax (masterPeakR.load(), mixBuffer.getMagnitude (1, 0, numSamples)));

    auto deviceOut = [&] (int deviceChannel) -> float*
    {
        if (deviceChannel < 0 || deviceChannel >= (int) outputIndex.size())
            return nullptr;
        const int idx = outputIndex[(size_t) deviceChannel];
        return idx >= 0 && idx < numOutputs ? outputs[idx] : nullptr;
    };

    if (numOutputs == 1 && outputs[0] != nullptr)
    {
        juce::FloatVectorOperations::copyWithMultiply (outputs[0], mixBuffer.getReadPointer (0), 0.5f, numSamples);
        juce::FloatVectorOperations::addWithMultiply (outputs[0], mixBuffer.getReadPointer (1), 0.5f, numSamples);
    }
    else
    {
        for (int ch = 0; ch < 2; ++ch)
            if (auto* dst = deviceOut (ch))
                juce::FloatVectorOperations::add (dst, mixBuffer.getReadPointer (ch), numSamples);
    }

    // Output channel strips: what tracks sent straight to an interface output.
    for (auto& o : snap.outputs)
    {
        const int first = mixChannelFor (o.route);
        if (first < 0 || first >= mixBuffer.getNumChannels())
            continue;
        auto& live = *o.live;
        const float gain = live.mute.load() ? 0.0f : live.gain.load();
        const float bal = live.pan.load();
        const int n = o.route.stereo && first + 1 < mixBuffer.getNumChannels() ? 2 : 1;
        for (int c = 0; c < n; ++c)
        {
            const float g = n == 1 ? gain : gain * (c == 0 ? (bal > 0.0f ? 1.0f - bal : 1.0f) : (bal < 0.0f ? 1.0f + bal : 1.0f));
            mixBuffer.applyGain (first + c, 0, numSamples, g);
            auto& peak = c == 0 ? live.peakL : live.peakR;
            const float level = mixBuffer.getMagnitude (first + c, 0, numSamples);
            peak.store (juce::jmax (peak.load(), level));
            if (n == 1)
                live.peakR.store (juce::jmax (live.peakR.load(), level));
            if (o.route.kind == OutputRoute::Kind::device)
                if (auto* dst = deviceOut (o.route.first + c))
                    juce::FloatVectorOperations::add (dst, mixBuffer.getReadPointer (first + c), numSamples);
        }
    }

    // The second device (built-in headphones, say) gets its outputs through a
    // drift-correcting buffer, plus a copy of the Stereo Out if asked for.
    const int second = 2 + numDeviceOutputs;
    if (second + DriftFifo::maxChannels <= mixBuffer.getNumChannels())
    {
        if (snap.stereoOutToSecond)
            for (int ch = 0; ch < 2; ++ch)
                mixBuffer.addFrom (second + ch, 0, mixBuffer, ch, 0, numSamples);
        const float* chans[DriftFifo::maxChannels];
        for (int ch = 0; ch < DriftFifo::maxChannels; ++ch)
            chans[ch] = mixBuffer.getReadPointer (second + ch);
        secondDevice.push (chans, DriftFifo::maxChannels, numSamples, sampleRate, blockSize);
    }
}

int AudioEngine::mixChannelFor (const OutputRoute& route) const
{
    // Mix buffer layout: 0-1 Stereo Out, then every main-interface output,
    // then the second device's outputs.
    if (route.kind == OutputRoute::Kind::device)
        return 2 + route.first;
    if (route.kind == OutputRoute::Kind::second)
        return 2 + numDeviceOutputs + route.first;
    return -1;
}

void AudioEngine::addToDestination (Snapshot& snap, juce::AudioBuffer<float>& out, const OutputRoute& route,
                                    const juce::AudioBuffer<float>& src, int srcLeft, int srcRight, int outOffset,
                                    int num, float lg, float rg, int lowestBus)
{
    switch (route.kind)
    {
        case OutputRoute::Kind::none:
            return;
        case OutputRoute::Kind::stereoOut:
            out.addFrom (0, outOffset, src, srcLeft, 0, num, lg);
            out.addFrom (1, outOffset, src, srcRight, 0, num, rg);
            return;
        case OutputRoute::Kind::bus:
        {
            // Buses are chunk-local; an aux only feeds buses above its own input.
            if (route.first < lowestBus || route.first >= (int) snap.busSlot.size())
                return;
            const int slot = snap.busSlot[(size_t) route.first];
            if (slot < 0)
                return;
            auto& bus = snap.busBuffers[(size_t) slot];
            bus.addFrom (0, 0, src, srcLeft, 0, num, lg);
            bus.addFrom (1, 0, src, srcRight, 0, num, rg);
            return;
        }
        case OutputRoute::Kind::device:
        case OutputRoute::Kind::second:
            break;
    }
    const int first = mixChannelFor (route);
    if (first < 0 || first >= out.getNumChannels())
        return;   // offline bounce: only the Stereo Out is rendered, as in Logic
    if (route.stereo && first + 1 < out.getNumChannels())
    {
        out.addFrom (first, outOffset, src, srcLeft, 0, num, lg);
        out.addFrom (first + 1, outOffset, src, srcRight, 0, num, rg);
    }
    else
    {
        out.addFrom (first, outOffset, src, srcLeft, 0, num, lg * 0.5f);
        out.addFrom (first, outOffset, src, srcRight, 0, num, rg * 0.5f);
    }
}

void AudioEngine::renderChunk (Snapshot& snap, juce::int64 pos, int num, int outOffset, juce::AudioBuffer<float>& out,
                               const RenderContext& ctx, bool sendAllNotesOff, bool respectAll,
                               const std::function<bool (const juce::String&)>& includeTrack)
{
    // respectAll == true means "offline stem render": ignore mute, solo, sends
    // and routing, so every track comes out dry on its own.
    bool anySolo = false;
    if (! respectAll)
    {
        for (auto& ts : snap.tracks)
            anySolo = anySolo || ts->live->solo.load();
        for (auto& ts : snap.auxes)
            anySolo = anySolo || ts->live->solo.load();
    }
    auto anySoloed = [] (const std::vector<std::shared_ptr<TrackLive>>& list)
    {
        for (auto& l : list)
            if (l->solo.load())
                return true;
        return false;
    };

    for (auto& bus : snap.busBuffers)
        bus.clear (0, num);

    const juce::int64 end = pos + num;

    // Inserts, fader, pan, meter, sends and output: the same for tracks and auxes.
    auto finishChannel = [&] (Snapshot::TrackState& ts, juce::AudioBuffer<float>& buf, int chans)
    {
        auto& live = *ts.live;
        auto& procs = *ts.procs;
        for (auto& slot : procs.inserts)
        {
            if (slot.processor == nullptr || slot.bypassed)
                continue;
            snap.emptyMidi.clear();
            slot.processor->processBlock (buf, snap.emptyMidi);
        }

        const bool soloOk = ! anySolo || live.solo.load() || anySoloed (ts.aux ? ts.fedBy : ts.feeds);
        const bool audible = respectAll || (! live.mute.load() && soloOk);
        if (! audible)
            return;
        const float gain = live.gain.load();
        const float pan = live.pan.load();
        const float lg = gain * (pan > 0.0f ? 1.0f - pan : 1.0f);
        const float rg = gain * (pan < 0.0f ? 1.0f + pan : 1.0f);
        const int rightCh = juce::jmin (1, chans - 1);
        const int lowestBus = ts.aux ? ts.inputBus + 1 : 0;

        live.peakL.store (juce::jmax (live.peakL.load(), buf.getMagnitude (0, 0, num) * lg));
        live.peakR.store (juce::jmax (live.peakR.load(), buf.getMagnitude (rightCh, 0, num) * rg));

        if (respectAll)
        {
            addToDestination (snap, out, OutputRoute::stereoOut(), buf, 0, rightCh, outOffset, num, lg, rg, lowestBus);
            return;
        }
        for (int i = 0; i < Track::numSends; ++i)
        {
            const float sg = live.sendGain[i].load();
            if (ts.sendBus[i] < 0 || sg <= 0.0f)
                continue;
            const bool pre = live.sendPre[i].load();
            addToDestination (snap, out, OutputRoute::bus (ts.sendBus[i]), buf, 0, rightCh, outOffset, num,
                              pre ? sg : sg * lg, pre ? sg : sg * rg, lowestBus);
        }
        addToDestination (snap, out, ts.output, buf, 0, rightCh, outOffset, num, lg, rg, lowestBus);
    };

    for (auto& tsPtr : snap.tracks)
    {
        auto& ts = *tsPtr;
        if (includeTrack && ! includeTrack (ts.id))
            continue;

        auto& live = *ts.live;
        if (ts.perf)
        {
            // A patch strip plays while its patch is active, and for a few
            // seconds after (held notes, release and effect tails).
            if (respectAll || ! ctx.liveInput)
                continue;
            if (ctx.perform && live.perfActive.load())
                ts.idleSamples = 0;
            else
            {
                bool holding = ts.sustainDown;
                for (bool h : ts.held)
                    holding = holding || h;
                if (holding)
                    ts.idleSamples = 0;
                else
                    ts.idleSamples += num;
                if (ts.idleSamples > (juce::int64) (snap.sampleRate * 5.0) && (ctx.liveMidi == nullptr || ctx.liveMidi->isEmpty()))
                    continue;
            }
        }
        const int chans = ts.scratch.getNumChannels();
        juce::AudioBuffer<float> buf (ts.scratch.getArrayOfWritePointers(), chans, num);
        buf.clear();
        ts.midi.clear();

        if (sendAllNotesOff && ts.instrument)
            for (int c = 1; c <= 16; ++c)
            {
                ts.midi.addEvent (juce::MidiMessage::controllerEvent (c, 64, 0), 0);
                ts.midi.addEvent (juce::MidiMessage::allNotesOff (c), 0);
            }

        if (ctx.playing)
        {
            if (ts.instrument)
            {
                auto it = std::lower_bound (ts.events.begin(), ts.events.end(), pos,
                                            [] (const Snapshot::Event& e, juce::int64 t) { return e.time < t; });
                for (; it != ts.events.end() && it->time < end; ++it)
                    ts.midi.addEvent (it->message, (int) (it->time - pos));
            }
            else
            {
                for (auto& c : ts.clips)
                {
                    const auto s0 = juce::jmax (pos, c.start);
                    const auto s1 = juce::jmin (end, c.start + c.length);
                    if (s1 <= s0)
                        continue;
                    const auto& data = *c.data;
                    const int srcChans = data.getNumChannels();
                    const juce::int64 dataLen = data.getNumSamples();
                    for (int ch = 0; ch < 2; ++ch)
                    {
                        const float* src = data.getReadPointer (juce::jmin (ch, srcChans - 1));
                        float* dst = buf.getWritePointer (ch);
                        for (auto t = s0; t < s1; ++t)
                        {
                            const auto rel = t - c.start;
                            const auto idx = rel + c.offset;
                            if (idx < 0 || idx >= dataLen)
                                continue;
                            float g = c.gain;
                            if (c.fadeIn > 0 && rel < c.fadeIn)
                                g *= (float) rel / (float) c.fadeIn;
                            const auto remaining = c.length - rel;
                            if (c.fadeOut > 0 && remaining < c.fadeOut)
                                g *= (float) remaining / (float) c.fadeOut;
                            dst[t - pos] += src[idx] * g;
                        }
                    }
                }
            }
        }

        if (ctx.liveInput && ts.perf)
        {
            if (ts.instrument && ctx.liveMidi != nullptr)
                routePerformMidi (ts, outOffset, num, *ctx.liveMidi);
            else if (! ts.instrument && ctx.inputs != nullptr && ctx.perform && live.perfActive.load() && live.monitor.load())
            {
                for (int ch = 0; ch < 2; ++ch)
                {
                    const int dev = ts.inputChannel + (ts.stereoInput ? ch : 0);
                    const int in = ctx.inputIndex == nullptr ? dev
                                 : (dev >= 0 && dev < (int) ctx.inputIndex->size() ? (*ctx.inputIndex)[(size_t) dev] : -1);
                    if (in >= 0 && in < ctx.numInputs && ctx.inputs[in] != nullptr)
                        buf.addFrom (ch, 0, ctx.inputs[in] + outOffset, num);
                }
            }
        }
        else if (ctx.liveInput)
        {
            if (ts.instrument && ctx.liveMidi != nullptr
                && (live.armed.load() || (! ctx.anyArmedInstrument && &live == ctx.thruTarget)))
            {
                for (const auto meta : *ctx.liveMidi)
                    if (meta.samplePosition >= outOffset && meta.samplePosition < outOffset + num)
                        ts.midi.addEvent (meta.getMessage(), meta.samplePosition - outOffset);
            }
            else if (! ts.instrument && ctx.inputs != nullptr
                     && (live.monitor.load() || (live.armed.load() && ctx.recording)))
            {
                for (int ch = 0; ch < 2; ++ch)
                {
                    const int dev = ts.inputChannel + (ts.stereoInput ? ch : 0);
                    const int in = ctx.inputIndex == nullptr ? dev
                                 : (dev >= 0 && dev < (int) ctx.inputIndex->size() ? (*ctx.inputIndex)[(size_t) dev] : -1);
                    if (in >= 0 && in < ctx.numInputs && ctx.inputs[in] != nullptr)
                        buf.addFrom (ch, 0, ctx.inputs[in] + outOffset, num);
                }
            }
        }

        auto& procs = *ts.procs;
        if (procs.instrument.processor != nullptr && ! procs.instrument.bypassed)
            procs.instrument.processor->processBlock (buf, ts.midi);
        else if (ts.instrument)
            buf.clear();
        finishChannel (ts, buf, chans);
    }

    // Aux channel strips, in bus order. Stems leave them out (dry tracks).
    if (! respectAll)
        for (auto& auxPtr : snap.auxes)
        {
            auto& ts = *auxPtr;
            const int chans = ts.scratch.getNumChannels();
            juce::AudioBuffer<float> buf (ts.scratch.getArrayOfWritePointers(), chans, num);
            buf.clear();
            const int slot = ts.inputBus < (int) snap.busSlot.size() ? snap.busSlot[(size_t) ts.inputBus] : -1;
            if (slot >= 0)
                for (int ch = 0; ch < juce::jmin (2, chans); ++ch)
                    buf.copyFrom (ch, 0, snap.busBuffers[(size_t) slot], ch, 0, num);
            finishChannel (ts, buf, chans);
        }

    if (ctx.metronome && ctx.playing)
        renderMetronome (snap, pos, num, outOffset, out);
}

void AudioEngine::renderMetronome (const Snapshot& snap, juce::int64 pos, int num, int outOffset,
                                   juce::AudioBuffer<float>& out)
{
    const double beatLen = snap.samplesPerBeat * 4.0 / project.timeSigDenominator;
    const int beatsInBar = juce::jmax (1, project.timeSigNumerator);
    const int clickLength = (int) (0.03 * snap.sampleRate);
    // Logic's Metronome Settings > Output: the click can go to its own outputs
    // (for a drummer's in-ears, say) instead of the Stereo Out.
    int chA = 0, chB = 1;
    if (snap.clickOutput.kind == OutputRoute::Kind::none)
        chA = chB = -1;
    else if (snap.clickOutput.hasStrip())
    {
        chA = mixChannelFor (snap.clickOutput);
        chB = snap.clickOutput.stereo ? chA + 1 : -1;
    }
    if (chA >= out.getNumChannels()) chA = -1;
    if (chB >= out.getNumChannels()) chB = -1;
    for (int i = 0; i < num; ++i)
    {
        const auto t = pos + i;
        const auto beatIndex = (juce::int64) std::floor ((double) t / beatLen);
        if ((juce::int64) std::llround (beatIndex * beatLen) == t)
        {
            clickFreq = (beatIndex % beatsInBar) == 0 ? 1760.0 : 1100.0;
            clickPhase = 0.0;
            clickSamplesLeft = clickLength;
        }
        if (clickSamplesLeft > 0)
        {
            const float env = (float) clickSamplesLeft / (float) clickLength;
            const float s = std::sin ((float) (juce::MathConstants<double>::twoPi * clickPhase)) * env * env * 0.4f;
            clickPhase += clickFreq / snap.sampleRate;
            if (chA >= 0) out.addSample (chA, outOffset + i, s);
            if (chB >= 0) out.addSample (chB, outOffset + i, s);
            --clickSamplesLeft;
        }
    }
}

//==============================================================================
void AudioEngine::startRecording()
{
    if (! deviceRunning)
        return;

    auto folder = project.getAudioFilesFolder();
    folder.createDirectory();

    std::vector<std::unique_ptr<RecordTake>> newTakes;
    juce::String midiTrack;
    juce::WavAudioFormat wav;

    for (auto& t : project.tracks)
    {
        if (t->type == Track::Type::instrument)
        {
            if (t->armed && midiTrack.isEmpty())
                midiTrack = t->id;
            continue;
        }
        if (! t->armed || t->type != Track::Type::audio)
            continue;

        auto take = std::make_unique<RecordTake>();
        take->trackId = t->id;
        take->inputChannel = t->inputChannel;
        take->numChannels = t->stereoInput ? 2 : 1;
        const auto base = juce::File::createLegalFileName (t->name);
        for (int n = 1; n < 1000; ++n)
        {
            take->file = folder.getChildFile (base + "#" + juce::String (n).paddedLeft ('0', 2) + ".wav");
            if (! take->file.exists())
                break;
        }
        auto stream = take->file.createOutputStream();
        if (stream == nullptr)
            continue;
        auto metadata = juce::WavAudioFormat::createBWAVMetadata ("Recorded in thinkin", "thinkin", {},
                                                                 juce::Time::getCurrentTime(),
                                                                 publishedPosition.load(), {});
        std::unique_ptr<juce::AudioFormatWriter> writer (wav.createWriterFor (stream.get(), sampleRate,
                                                                              (unsigned int) take->numChannels,
                                                                              24, metadata, 0));
        if (writer == nullptr)
            continue;
        stream.release();
        take->writer = std::make_unique<juce::AudioFormatWriter::ThreadedWriter> (writer.release(), writerThread,
                                                                                  (int) sampleRate * 2);
        newTakes.push_back (std::move (take));
    }

    if (midiTrack.isEmpty())
        if (auto* sel = selectedLive.load())
            for (auto& t : project.tracks)
                if (t->live.get() == sel && t->type == Track::Type::instrument)
                    midiTrack = t->id;

    recordedMidi.clear();
    {
        const juce::ScopedLock sl (callbackLock);
        const auto seek = seekRequest.exchange (-1);
        if (seek >= 0)
            positionSamples = seek;
        recordStartSample = positionSamples;
        takes = std::move (newTakes);
        midiRecordTrackId = midiTrack;
        midiFifo.reset();
        recording.store (true);
        playing.store (true);
    }
}

void AudioEngine::drainRecordedMidi()
{
    const auto ready = midiFifo.getNumReady();
    if (ready <= 0)
        return;
    int start1, size1, start2, size2;
    midiFifo.prepareToRead (ready, start1, size1, start2, size2);
    for (int i = 0; i < size1; ++i)
        recordedMidi.push_back (midiFifoData[(size_t) (start1 + i)]);
    for (int i = 0; i < size2; ++i)
        recordedMidi.push_back (midiFifoData[(size_t) (start2 + i)]);
    midiFifo.finishedRead (size1 + size2);
}

void AudioEngine::timerCallback()
{
    if (recording.load())
        drainRecordedMidi();
}

void AudioEngine::finishRecording()
{
    std::vector<std::unique_ptr<RecordTake>> finished;
    juce::String midiTrack;
    {
        const juce::ScopedLock sl (callbackLock);
        recording.store (false);
        playing.store (false);
        allNotesOff.store (true);
        finished = std::move (takes);
        takes.clear();
        midiTrack = midiRecordTrackId;
        midiRecordTrackId.clear();
    }
    drainRecordedMidi();
    for (auto& take : finished)
        take->writer.reset();   // flushes and closes the file

    const double spb = sampleRate * 60.0 / project.bpm;
    const double startBeat = (double) recordStartSample / spb;
    juce::StringArray messages;
    bool anything = false;

    for (auto& take : finished)
        if (take->samplesWritten > recordLatency)
            anything = true;
    if (! recordedMidi.empty())
        anything = true;

    if (anything)
        project.beginEdit ("Record");

    for (auto& take : finished)
    {
        auto* track = project.findTrack (take->trackId);
        if (track == nullptr || take->samplesWritten <= recordLatency)
        {
            take->file.deleteFile();
            continue;
        }
        Region r;
        r.id = Project::newId();
        r.kind = Region::Kind::audio;
        r.name = take->file.getFileNameWithoutExtension();
        r.audioFile = take->file;
        r.startBeat = startBeat;
        r.sourceOffsetSeconds = (double) recordLatency / sampleRate;
        r.lengthBeats = (double) (take->samplesWritten - recordLatency) / spb;
        track->regions.push_back (r);
        messages.add ("Recorded " + r.name);
    }

    if (auto* track = project.findTrack (midiTrack); track != nullptr && ! recordedMidi.empty())
    {
        Region r;
        r.id = Project::newId();
        r.kind = Region::Kind::midi;
        r.name = track->name;
        const double bar = project.beatsPerBar();
        r.startBeat = std::floor (startBeat / bar) * bar;
        double lastBeat = startBeat;
        std::map<int, std::pair<double, float>> held;   // key: channel*128+note
        for (auto& e : recordedMidi)
        {
            juce::MidiMessage m (e.data, e.size);
            const double beat = (double) e.time / spb;
            lastBeat = juce::jmax (lastBeat, beat);
            const int key = m.getChannel() * 128 + m.getNoteNumber();
            if (m.isNoteOn())
                held[key] = { beat, m.getFloatVelocity() };
            else if (m.isNoteOff())
            {
                if (auto it = held.find (key); it != held.end())
                {
                    MidiNote n;
                    n.startBeat = it->second.first - r.startBeat;
                    n.lengthBeats = juce::jmax (0.01, beat - it->second.first);
                    n.note = m.getNoteNumber();
                    n.velocity = it->second.second;
                    n.channel = m.getChannel();
                    r.notes.push_back (n);
                    held.erase (it);
                }
            }
        }
        const double stopBeat = (double) publishedPosition.load() / spb;
        for (auto& [key, startInfo] : held)   // notes still held when recording stopped
        {
            MidiNote n;
            n.startBeat = startInfo.first - r.startBeat;
            n.lengthBeats = juce::jmax (0.01, stopBeat - startInfo.first);
            n.note = key % 128;
            n.velocity = startInfo.second;
            n.channel = juce::jmax (1, key / 128);
            r.notes.push_back (n);
        }
        lastBeat = juce::jmax (lastBeat, stopBeat);
        r.lengthBeats = juce::jmax (bar, std::ceil ((lastBeat - r.startBeat) / bar) * bar);
        if (! r.notes.empty())
        {
            track->regions.push_back (r);
            messages.add ("Recorded MIDI on " + track->name);
        }
    }
    recordedMidi.clear();

    if (anything)
        project.changed (true);
    if (onRecordingFinished)
        onRecordingFinished (messages);
}

//==============================================================================
void AudioEngine::routePerformMidi (Snapshot::TrackState& ts, int outOffset, int num, const juce::MidiBuffer& in)
{
    auto& live = *ts.live;
    const bool active = performMode.load() && live.perfActive.load();
    const int low = live.lowKey.load(), high = live.highKey.load(), shift = live.transpose.load();
    for (const auto meta : in)
    {
        if (meta.samplePosition < outOffset || meta.samplePosition >= outOffset + num)
            continue;
        auto m = meta.getMessage();
        const int t = meta.samplePosition - outOffset;
        if (m.isNoteOn())
        {
            const int key = m.getNoteNumber();
            if (! active || key < low || key > high || ts.held[(size_t) key])
                continue;
            const int played = key + shift;
            if (played < 0 || played > 127)
                continue;
            ts.held[(size_t) key] = true;
            m.setNoteNumber (played);
            ts.midi.addEvent (m, t);
        }
        else if (m.isNoteOff())
        {
            const int key = m.getNoteNumber();
            if (! ts.held[(size_t) key])
                continue;
            ts.held[(size_t) key] = false;
            m.setNoteNumber (juce::jlimit (0, 127, key + shift));
            ts.midi.addEvent (m, t);
        }
        else if (m.isSustainPedalOn() || m.isSustainPedalOff())
        {
            // The pedal goes on to the active patch; letting it go also
            // reaches the patch that was held by it.
            if (blockedCC[64].load())
                continue;
            if (m.isSustainPedalOn() && active)
            {
                ts.sustainDown = true;
                ts.midi.addEvent (m, t);
            }
            else if (m.isSustainPedalOff() && (active || ts.sustainDown))
            {
                ts.sustainDown = false;
                ts.midi.addEvent (m, t);
            }
        }
        else if (m.isController())
        {
            if (active && ! blockedCC[(size_t) m.getControllerNumber()].load())
                ts.midi.addEvent (m, t);
        }
        else if (m.isProgramChange())
            continue;   // selects a patch instead
        else if (active)
            ts.midi.addEvent (m, t);   // pitch bend, aftertouch
    }
}

void AudioEngine::setPerformMode (bool on)
{
    performMode.store (on);
    if (! on)
        for (auto& p : project.patchStrips)
            p->live->perfActive.store (false);
    else
    {
        auto* patch = project.concert.findPatch (project.concert.activePatchId);
        setActivePatch (patch);
    }
}

void AudioEngine::setActivePatch (const Patch* patch)
{
    for (auto& p : project.patchStrips)
    {
        bool in = false;
        if (patch != nullptr && performMode.load())
            for (auto& id : patch->strips)
                in = in || id == p->id;
        p->live->perfActive.store (in);
    }
}

std::vector<AudioEngine::ControlMessage> AudioEngine::takeControlMessages()
{
    std::vector<ControlMessage> result;
    int start1, size1, start2, size2;
    controlFifo.prepareToRead (controlFifo.getNumReady(), start1, size1, start2, size2);
    for (int i = 0; i < size1; ++i) result.push_back (controlFifoData[(size_t) (start1 + i)]);
    for (int i = 0; i < size2; ++i) result.push_back (controlFifoData[(size_t) (start2 + i)]);
    controlFifo.finishedRead (size1 + size2);
    return result;
}

std::vector<AudioEngine::NoteMessage> AudioEngine::takeDmxNotes()
{
    std::vector<NoteMessage> result;
    int start1, size1, start2, size2;
    dmxNoteFifo.prepareToRead (dmxNoteFifo.getNumReady(), start1, size1, start2, size2);
    for (int i = 0; i < size1; ++i) result.push_back (dmxNoteData[(size_t) (start1 + i)]);
    for (int i = 0; i < size2; ++i) result.push_back (dmxNoteData[(size_t) (start2 + i)]);
    dmxNoteFifo.finishedRead (size1 + size2);
    return result;
}

void AudioEngine::injectMidi (const juce::MidiMessage& m)
{
    auto copy = m;
    copy.setTimeStamp (juce::Time::getMillisecondCounterHiRes() * 0.001);
    midiCollector.addMessageToQueue (copy);
}

//==============================================================================
bool AudioEngine::render (const RenderOptions& options, juce::AudioFormatWriter& writer,
                          std::function<bool (double)> progress)
{
    // Off the message thread (export with a progress window) the caller has
    // already rebuilt the snapshot; the model must not be read from here.
    if (juce::MessageManager::existsAndIsCurrentThread())
        rebuildSnapshot();

    std::set<juce::String> ids;
    for (auto& t : project.tracks)
        if (! options.includeTrack || options.includeTrack (*t))
            ids.insert (t->id);
    const bool filtered = (bool) options.includeTrack;
    std::function<bool (const juce::String&)> include = [&ids] (const juce::String& id) { return ids.count (id) > 0; };

    const juce::ScopedLock sl (callbackLock);   // holds the live audio thread off while rendering
    auto& snap = *snapshot;

    auto resetAll = [&snap]
    {
        for (auto* group : { &snap.tracks, &snap.auxes })
        for (auto& ts : *group)
        {
            if (ts->procs->instrument.processor != nullptr)
                ts->procs->instrument.processor->reset();
            for (auto& s : ts->procs->inserts)
                if (s.processor != nullptr)
                    s.processor->reset();
        }
    };
    resetAll();

    const auto start = (juce::int64) std::llround (options.startBeat * snap.samplesPerBeat);
    const auto end = (juce::int64) std::llround (options.endBeat * snap.samplesPerBeat)
                   + (juce::int64) (options.tailSeconds * snap.sampleRate);
    const int capacity = snap.capacity;

    RenderContext ctx;
    ctx.playing = true;
    juce::AudioBuffer<float> out (2, capacity);
    bool first = true, ok = true;
    const float master = options.applyMasterVolume ? masterGain.load() : 1.0f;

    for (auto pos = start; pos < end;)
    {
        const int n = (int) juce::jmin<juce::int64> (capacity, end - pos);
        out.clear();
        renderChunk (snap, pos, n, 0, out, ctx, first, filtered, include);
        first = false;
        out.applyGain (0, n, master);
        if (! writer.writeFromAudioSampleBuffer (out, 0, n))
        {
            ok = false;
            break;
        }
        pos += n;
        if (progress && ! progress ((double) (pos - start) / (double) juce::jmax<juce::int64> (1, end - start)))
        {
            ok = false;
            break;
        }
    }

    resetAll();
    allNotesOff.store (true);
    return ok;
}

} // namespace thinkin
