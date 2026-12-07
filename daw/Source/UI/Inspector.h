#pragma once

#include "ChannelStrip.h"

namespace thinkin
{

// Left-hand panel: region parameters on top, then the selected track's
// channel strip next to the strip it plays into (Stereo Out, or an output
// strip such as "Output 3-4"), as in Logic's inspector.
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
    juce::String shownDestination;   // label of the right-hand strip: the track's output, as in Logic

    juce::Label regionTitle, trackTitle;
    juce::ToggleButton muteToggle { "Mute" };
    juce::Label gainLabel { {}, "Gain" }, fadeInLabel { {}, "Fade In" }, fadeOutLabel { {}, "Fade Out" };
    juce::Slider gain, fadeIn, fadeOut;
    juce::ComboBox quantize;
    juce::Label quantizeLabel { {}, "Quantize" };

    // DMX and video tracks have no channel strip; these take its place.
    juce::Label outLabel { {}, "Output" }, opacityLabel { {}, "Opacity" }, outInfo;
    juce::ComboBox videoOutput;
    juce::Slider opacity;
    juce::TextButton dmxButton { "DMX Output..." }, editorButton { "Open DMX Editor" }, movieButton { "Show Movie Window" };
    bool updating = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Inspector)
};

} // namespace thinkin
