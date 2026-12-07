#pragma once

#include "EditorContext.h"

namespace thinkin
{

// One mixer channel: instrument or input, audio effect slots, pan, fader,
// meter, mute/solo/record/monitor and the name. With an empty track id it is
// the Stereo Out master channel; given an OutputRoute it is that output's
// channel strip ("Output 3-4"), as in Logic.
class ChannelStrip : public juce::Component, private juce::Timer
{
public:
    ChannelStrip (EditorContext&, const juce::String& trackId);
    ChannelStrip (EditorContext&, const OutputRoute& outputStrip);
    ~ChannelStrip() override;

    void refresh();
    const juce::String& getTrackId() const { return trackId; }
    bool isMaster() const { return trackId.isEmpty() && ! outputStripMode; }
    bool isOutputStrip() const { return outputStripMode; }
    const OutputRoute& getOutputRoute() const { return route; }

    // Logic's Output menu: No Output, Stereo Out, and every interface output
    // as mono channels and stereo pairs.
    static void showOutputMenu (EditorContext&, juce::Rectangle<int> screenArea, const OutputRoute& current,
                                std::function<void (const OutputRoute&)> onChosen);

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;

    static constexpr int preferredWidth = 92;

private:
    class SlotButton;
    class Meter;

    void timerCallback() override;
    Track* track() { return ctx.project.findTrack (trackId); }
    void showSlotMenu (int slotIndex, juce::Component& target);
    void loadIntoSlot (int slotIndex, const juce::String& builtinId, const juce::PluginDescription& desc);
    void updateInputBox();
    void init();
    OutputStrip* outStrip() { return outputStripMode ? &ctx.project.outputStrip (route) : nullptr; }

    EditorContext& ctx;
    juce::String trackId;
    bool outputStripMode = false;
    OutputRoute route;
    juce::Rectangle<int> outputBox;

    std::unique_ptr<SlotButton> instrumentSlot;
    juce::OwnedArray<SlotButton> insertSlots;
    juce::ComboBox inputBox;
    juce::Slider pan, fader;
    juce::Label dbLabel, nameLabel;
    juce::TextButton muteB { "M" }, soloB { "S" }, recB { "R" }, inB { "I" };
    std::unique_ptr<Meter> meter;
    int outputY = 0, fxLabelY = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ChannelStrip)
};

} // namespace thinkin
