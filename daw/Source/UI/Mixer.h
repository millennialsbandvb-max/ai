#pragma once

#include "ChannelStrip.h"

namespace thinkin
{

// The mixer: one channel strip per track, Stereo Out on the right.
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
    std::unique_ptr<ChannelStrip> master;
};

} // namespace thinkin
