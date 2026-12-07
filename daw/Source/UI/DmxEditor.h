#pragma once

#include "EditorContext.h"
#include "PianoRoll.h"

namespace thinkin
{

// Editor for one DMX region. Two views: a piano roll, where each key is a
// group of faders (a look) and notes switch it on, and lanes, one per DMX
// channel with breakpoints. A bank of 16 live faders sets looks by hand, to
// store in a key's group or at the playhead.
class DmxEditor : public juce::Component, private Project::Listener, private juce::ChangeListener, private juce::Timer
{
public:
    explicit DmxEditor (EditorContext&);
    ~DmxEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    void showRegion (const juce::String& regionId);
    enum class View { pianoRoll, lanes };
    void setView (View);

private:
    class Lanes;
    class Fader;
    class GroupPanel;

    void projectChanged (bool) override;
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void timerCallback() override;

    Region* region();
    void addChannels();
    void snapshot();
    void setPage (int page);
    void updateToolbar();

    EditorContext& ctx;
    juce::String regionId;
    juce::Label title;
    juce::TextButton addButton { "Add Channels..." }, snapshotButton { "Store Faders at Playhead" },
                     releaseButton { "Release Faders" }, settingsButton { "DMX Output..." },
                     pageDown { "<" }, pageUp { ">" };
    juce::Label pageLabel, status;
    std::unique_ptr<Lanes> lanes;
    std::unique_ptr<PianoRoll> roll;
    std::unique_ptr<GroupPanel> groups;
    juce::TextButton rollTab { "Piano Roll" }, lanesTab { "Lanes" };
    View view = View::pianoRoll;
    juce::Viewport viewport;
    juce::OwnedArray<Fader> faders;
    juce::Colour laneColour { 0xffd9a23f };
    int page = 0;   // faders show channels page*16+1 ... page*16+16

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DmxEditor)
};

} // namespace thinkin
