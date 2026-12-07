#include "SynthProcessor.h"

namespace cadence
{

namespace
{
struct SynthSound : juce::SynthesiserSound
{
    bool appliesToNote (int) override    { return true; }
    bool appliesToChannel (int) override { return true; }
};

struct SynthVoice : juce::SynthesiserVoice
{
    explicit SynthVoice (juce::AudioProcessorValueTreeState& p) : params (p) {}

    bool canPlaySound (juce::SynthesiserSound* s) override { return dynamic_cast<SynthSound*> (s) != nullptr; }

    void startNote (int midiNote, float velocity, juce::SynthesiserSound*, int) override
    {
        frequency = juce::MidiMessage::getMidiNoteInHertz (midiNote);
        level = velocity;
        phase = 0.0;
        filterState = 0.0f;
        adsr.setSampleRate (getSampleRate());
        adsr.setParameters ({ param ("attack"), param ("decay"), param ("sustain"), param ("release") });
        adsr.noteOn();
    }

    void stopNote (float, bool allowTailOff) override
    {
        if (allowTailOff)
            adsr.noteOff();
        else
        {
            adsr.reset();
            clearCurrentNote();
        }
    }

    void pitchWheelMoved (int) override {}
    void controllerMoved (int, int) override {}

    void renderNextBlock (juce::AudioBuffer<float>& out, int start, int num) override
    {
        if (! isVoiceActive())
            return;

        const double sr = getSampleRate();
        const double inc = frequency / sr;
        const float shape = param ("shape");          // 0 = sine, 0.5 = saw, 1 = square
        const float cutoff = param ("cutoff");
        const float coeff = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * cutoff / (float) sr);
        const float gain = level * 0.25f;

        for (int i = 0; i < num; ++i)
        {
            const float p = (float) phase;
            const float sine = std::sin (juce::MathConstants<float>::twoPi * p);
            const float saw = 2.0f * p - 1.0f;
            const float square = p < 0.5f ? 1.0f : -1.0f;
            float s = shape < 0.5f ? juce::jmap (shape * 2.0f, sine, saw)
                                   : juce::jmap ((shape - 0.5f) * 2.0f, saw, square);
            filterState += coeff * (s - filterState);
            const float v = filterState * adsr.getNextSample() * gain;
            for (int ch = 0; ch < out.getNumChannels(); ++ch)
                out.addSample (ch, start + i, v);
            phase += inc;
            if (phase >= 1.0)
                phase -= 1.0;
        }

        if (! adsr.isActive())
            clearCurrentNote();
    }

    float param (const char* id) const { return params.getRawParameterValue (id)->load(); }

    juce::AudioProcessorValueTreeState& params;
    juce::ADSR adsr;
    double frequency = 440.0, phase = 0.0;
    float level = 0.0f, filterState = 0.0f;
};
} // namespace

juce::AudioProcessorValueTreeState::ParameterLayout SynthProcessor::createLayout()
{
    using P = juce::AudioParameterFloat;
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    layout.add (std::make_unique<P> (juce::ParameterID { "shape", 1 }, "Waveform", 0.0f, 1.0f, 0.5f));
    layout.add (std::make_unique<P> (juce::ParameterID { "cutoff", 1 }, "Cutoff",
                                     juce::NormalisableRange<float> (80.0f, 18000.0f, 0.0f, 0.3f), 4000.0f));
    layout.add (std::make_unique<P> (juce::ParameterID { "attack", 1 }, "Attack",
                                     juce::NormalisableRange<float> (0.001f, 2.0f, 0.0f, 0.4f), 0.005f));
    layout.add (std::make_unique<P> (juce::ParameterID { "decay", 1 }, "Decay",
                                     juce::NormalisableRange<float> (0.01f, 3.0f, 0.0f, 0.4f), 0.3f));
    layout.add (std::make_unique<P> (juce::ParameterID { "sustain", 1 }, "Sustain", 0.0f, 1.0f, 0.7f));
    layout.add (std::make_unique<P> (juce::ParameterID { "release", 1 }, "Release",
                                     juce::NormalisableRange<float> (0.01f, 5.0f, 0.0f, 0.4f), 0.25f));
    return layout;
}

SynthProcessor::SynthProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      params (*this, nullptr, "CadenceSynth", createLayout())
{
    for (int i = 0; i < 16; ++i)
        synth.addVoice (new SynthVoice (params));
    synth.addSound (new SynthSound());
}

void SynthProcessor::prepareToPlay (double sampleRate, int)
{
    synth.setCurrentPlaybackSampleRate (sampleRate);
}

void SynthProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    buffer.clear();
    synth.renderNextBlock (buffer, midi, 0, buffer.getNumSamples());
}

juce::AudioProcessorEditor* SynthProcessor::createEditor()
{
    return new juce::GenericAudioProcessorEditor (*this);
}

void SynthProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    if (auto xml = params.copyState().createXml())
        copyXmlToBinary (*xml, dest);
}

void SynthProcessor::setStateInformation (const void* data, int size)
{
    if (auto xml = getXmlFromBinary (data, size))
        params.replaceState (juce::ValueTree::fromXml (*xml));
}

} // namespace cadence
