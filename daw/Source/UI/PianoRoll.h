#pragma once

#include "EditorContext.h"

namespace thinkin
{

// Note editor for one MIDI region (the one double-clicked in the tracks area).
class PianoRoll : public juce::Component, private Project::Listener, private juce::ChangeListener, private juce::Timer
{
public:
    explicit PianoRoll (EditorContext&);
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

private:
    void projectChanged (bool) override { repaint(); updateToolbar(); }
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void timerCallback() override { repaint (grid()); }

    Region* region();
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
    static constexpr int noteHeight = 12, keyWidth = 56, toolbarHeight = 30, rulerHeight = 20;

    enum class Drag { none, move, resize, create };
    Drag drag = Drag::none;
    bool editStarted = false;
    int dragNote = -1, previewing = -1;
    std::vector<MidiNote> dragOriginal;
    double grabBeatOffset = 0.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PianoRoll)
};

} // namespace thinkin
