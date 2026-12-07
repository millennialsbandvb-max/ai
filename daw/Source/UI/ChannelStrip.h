#pragma once

#include "EditorContext.h"

namespace cadence
{

// One mixer channel: instrument or input, audio effect slots, pan, fader,
// meter, mute/solo/record/monitor and the name. With an empty track id it is
// the Stereo Out master channel.
class ChannelStrip : public juce::Component, private juce::Timer
{
public:
    ChannelStrip (EditorContext&, const juce::String& trackId);
    ~ChannelStrip() override;

    void refresh();
    const juce::String& getTrackId() const { return trackId; }
    bool isMaster() const { return trackId.isEmpty(); }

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

    EditorContext& ctx;
    juce::String trackId;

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

} // namespace cadence
