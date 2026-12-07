#pragma once

#include "ChannelStrip.h"

namespace cadence
{

// Left-hand panel: region parameters on top, then the selected track's
// channel strip next to the Stereo Out strip, as in Logic's inspector.
class Inspector : public juce::Component, private Project::Listener, private juce::ChangeListener
{
public:
    explicit Inspector (EditorContext&);
    ~Inspector() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    static constexpr int preferredWidth = ChannelStrip::preferredWidth * 2 + 12;

private:
    void projectChanged (bool) override { refresh(); }
    void changeListenerCallback (juce::ChangeBroadcaster*) override { refresh(); }
    void refresh();
    void applyToRegion (const juce::String& what, std::function<void (Region&)> change);

    EditorContext& ctx;
    juce::String shownTrackId, shownRegionId;
    std::unique_ptr<ChannelStrip> trackStrip, masterStrip;

    juce::Label regionTitle, trackTitle;
    juce::ToggleButton muteToggle { "Mute" };
    juce::Label gainLabel { {}, "Gain" }, fadeInLabel { {}, "Fade In" }, fadeOutLabel { {}, "Fade Out" };
    juce::Slider gain, fadeIn, fadeOut;
    juce::ComboBox quantize;
    juce::Label quantizeLabel { {}, "Quantize" };
    bool updating = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Inspector)
};

} // namespace cadence
