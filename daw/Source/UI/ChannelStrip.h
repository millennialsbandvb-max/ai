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
    // lowestBus: an Aux may only feed buses above its own input bus.
    static void showOutputMenu (EditorContext&, juce::Rectangle<int> screenArea, const OutputRoute& current,
                                std::function<void (const OutputRoute&)> onChosen, int lowestBus = 0);
    // The Bus submenu shared by outputs, sends and aux inputs: "Bus 3 → Aux 2".
    static juce::PopupMenu busMenu (EditorContext&, int firstItemId, int current, int lowestBus);

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;

    static constexpr int preferredWidth = 92;

private:
    class SlotButton;
    class SendSlot;
    class Meter;

    void timerCallback() override;
    Track* track() { return ctx.project.findTrack (trackId); }
    void showSlotMenu (int slotIndex, juce::Component& target);
    void loadIntoSlot (int slotIndex, const juce::String& builtinId, const juce::PluginDescription& desc);
    void updateInputBox();
    void showSendMenu (int sendIndex, juce::Component& target);
    void showAuxInputMenu();
    void showMasterOutputMenu();
    int visibleSendCount();
    void init();
    OutputStrip* outStrip() { return outputStripMode ? &ctx.project.outputStrip (route) : nullptr; }

    EditorContext& ctx;
    juce::String trackId;
    bool outputStripMode = false;
    OutputRoute route;
    juce::Rectangle<int> outputBox;

    std::unique_ptr<SlotButton> instrumentSlot;
    juce::OwnedArray<SlotButton> insertSlots;
    juce::OwnedArray<SendSlot> sendSlots;
    juce::ComboBox inputBox;
    juce::Slider pan, fader;
    juce::Label dbLabel, nameLabel;
    juce::TextButton muteB { "M" }, soloB { "S" }, recB { "R" }, inB { "I" };
    std::unique_ptr<Meter> meter;
    int outputY = 0, fxLabelY = 0, sendsLabelY = -100;
    juce::Rectangle<int> inputArea;   // aux: the Bus input slot

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ChannelStrip)
};

} // namespace thinkin
