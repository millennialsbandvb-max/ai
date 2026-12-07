#pragma once

#include "EditorContext.h"

namespace thinkin
{

// The strip across the top: view buttons, transport, the LCD and master volume.
class ControlBar : public juce::Component, private juce::Timer, private Project::Listener
{
public:
    ControlBar (EditorContext&, juce::ApplicationCommandManager&);
    ~ControlBar() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    void setViewStates (bool inspector, bool mixer, bool pianoRoll);

private:
    class Lcd;

    void timerCallback() override;
    void projectChanged (bool) override { updateFromProject(); }
    void updateFromProject();

    EditorContext& ctx;
    juce::ApplicationCommandManager& commands;

    IconButton inspectorButton { "Inspector (I)", IconButton::Icon::inspector, juce::Colour (0xff7fb2ec) };
    IconButton mixerButton     { "Mixer (X)", IconButton::Icon::mixer, juce::Colour (0xff7fb2ec) };
    IconButton pianoButton     { "Piano Roll (P)", IconButton::Icon::pianoRoll, juce::Colour (0xff7fb2ec) };

    IconButton startButton  { "Go to Beginning (Return)", IconButton::Icon::goToStart };
    IconButton rewindButton { "Rewind (,)", IconButton::Icon::rewind };
    IconButton ffButton     { "Forward (.)", IconButton::Icon::forward };
    IconButton stopButton   { "Stop", IconButton::Icon::stop };
    IconButton playButton   { "Play (Space)", IconButton::Icon::play, theme::play };
    IconButton recordButton { "Record (R)", IconButton::Icon::record, theme::record };
    IconButton cycleButton  { "Cycle (C)", IconButton::Icon::cycle, theme::cycleOn };
    IconButton metroButton  { "Metronome (K)", IconButton::Icon::metronome, juce::Colour (0xff7fb2ec) };

    std::unique_ptr<Lcd> lcd;
    juce::Slider masterVolume;
    juce::Label cpuLabel;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ControlBar)
};

} // namespace thinkin
