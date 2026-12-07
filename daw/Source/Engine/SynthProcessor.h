#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

namespace thinkin
{

// The built-in software instrument: a small polyphonic subtractive synth, so
// instrument tracks make sound before any VST3 plugin is installed.
class SynthProcessor : public juce::AudioProcessor
{
public:
    SynthProcessor();

    static constexpr const char* builtinId = "synth";

    const juce::String getName() const override { return "thinkin Synth"; }
    void prepareToPlay (double sampleRate, int blockSize) override;
    void releaseResources() override {}
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    bool hasEditor() const override { return true; }
    juce::AudioProcessorEditor* createEditor() override;

    double getTailLengthSeconds() const override { return 2.0; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    juce::AudioProcessorValueTreeState params;

private:
    juce::Synthesiser synth;
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SynthProcessor)
};

} // namespace thinkin
