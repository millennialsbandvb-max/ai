#pragma once

#include "ChannelStrip.h"

namespace thinkin
{

// The mixer: one channel strip per track, the Aux strips, then the output channel strips the
// tracks are routed to ("Output 3-4"...), Stereo Out on the right.
class Mixer : public juce::Component, private Project::Listener
{
public:
    explicit Mixer (EditorContext&);
    ~Mixer() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void projectChanged (bool) override;
    void rebuild();

    EditorContext& ctx;
    juce::Viewport viewport;
    juce::Component strips;
    juce::OwnedArray<ChannelStrip> channelStrips;
    juce::OwnedArray<ChannelStrip> auxStrips;
    juce::OwnedArray<ChannelStrip> outputStrips;
    std::unique_ptr<ChannelStrip> master;
};

} // namespace thinkin
