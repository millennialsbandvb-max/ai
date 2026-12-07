#pragma once

#include "EditorContext.h"

namespace thinkin
{

// Note editor for one MIDI region (the one double-clicked in the tracks area).
// For a DMX region (forDmx) each key is a group of faders: the keyboard shows
// the groups' names, and holding a key shows its group on the lights.
class PianoRoll : public juce::Component, private Project::Listener, private juce::ChangeListener, private juce::Timer
{
public:
    explicit PianoRoll (EditorContext&, bool forDmx = false);
    ~PianoRoll() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    bool keyPressed (const juce::KeyPress&) override;

    void showRegion (const juce::String& regionId);

    // DMX: the key (group) chosen on the keyboard, and when it changes.
    int getSelectedKey() const { return selectedKey; }
    void setSelectedKey (int note);
    std::function<void (int note)> onKeySelected, onKeyDoubleClicked;
    juce::String getRegionId() const { return regionId; }

private:
    void projectChanged (bool) override { repaint(); updateToolbar(); }
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void timerCallback() override { repaint (grid()); }

    Region* region();
    Track* owner();
    juce::Rectangle<int> grid() const;
    juce::Rectangle<int> keyboard() const;
    int noteToY (int note) const;
    int yToNote (int y) const;
    int beatToX (double absoluteBeat) const;
    double xToBeat (int x) const;
    int hitNote (juce::Point<int>) const;
    juce::Rectangle<int> noteBounds (const Region&, const MidiNote&) const;
    void previewNote (int note, bool on);
    void updateToolbar();
    void deleteSelected();
    double snapLength() const;

    EditorContext& ctx;
    juce::String regionId;
    std::set<int> selected;

    juce::Label title;
    juce::ComboBox gridBox;
    juce::TextButton quantizeButton { "Q" };
    juce::Slider velocity;
    juce::Label velocityLabel { {}, "Velocity" };

    double pixelsPerBeat = 80.0, scrollBeats = 0.0;
    int scrollNote = 84;           // note at the top edge
    static constexpr int noteHeight = 12, toolbarHeight = 30, rulerHeight = 20;
    const bool dmxMode;
    int keyWidth = 56;
    int selectedKey = -1;
    int lastWidth = 0;

    enum class Drag { none, move, resize, create };
    Drag drag = Drag::none;
    bool editStarted = false;
    int dragNote = -1, previewing = -1;
    std::vector<MidiNote> dragOriginal;
    double grabBeatOffset = 0.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PianoRoll)
};

} // namespace thinkin
