#pragma once

#include <optional>

#include "EditorContext.h"

namespace thinkin
{

// The main window's arrangement: tracks area menu bar, track headers, ruler
// with cycle range and markers, and the lanes with regions.
class TracksArea : public juce::Component,
                   public juce::FileDragAndDropTarget,
                   private Project::Listener,
                   private juce::ChangeListener,
                   private juce::ScrollBar::Listener,
                   private juce::Timer
{
public:
    TracksArea (EditorContext&, juce::ApplicationCommandManager&);
    ~TracksArea() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseMagnify (const juce::MouseEvent&, float scaleFactor) override;

    bool isInterestedInFileDrag (const juce::StringArray&) override { return true; }
    void filesDropped (const juce::StringArray& files, int x, int y) override;

    void zoom (double factor, int anchorX = -1);
    void scrollToShowPlayhead();

    // Geometry shared with the child components.
    int beatToX (double beat) const;            // relative to the lanes
    double xToBeat (int x) const;
    int trackY (int index) const;                // top of a track (index == count: bottom of the last)
    int trackHeightAt (int index) const;
    int trackIndexAtY (int y) const;
    int contentHeight() const;

    // ---- zoom, as in Logic
    void zoomVertical (double factor);                    // all tracks (Ctrl+Up/Down)
    void zoomTrack (Track&, double factor);               // individual track zoom
    void resetTrackZoom (Track*);                         // null = every track
    void zoomWaveform (double factor);                    // waveform height (Ctrl+= / Ctrl+-)
    void toggleZoomToFit();                               // Z: fit selection, or all contents; again to go back
    void zoomToFitLocators();
    void page (int horizontal, int vertical);             // Home/End, Page Up/Down
    void ensureTrackVisible (int index);
    double maxPixelsPerBeat() const;

    static constexpr int headerWidth = 236;
    static constexpr int rulerHeight = 36;
    static constexpr int toolbarHeight = 30;

    class Ruler;
    class Lanes;
    class Header;

private:
    void projectChanged (bool structure) override;
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void scrollBarMoved (juce::ScrollBar*, double) override;
    void timerCallback() override;
    void rebuildHeaders();
    void layoutHeaders();
    void updateScrollBars();
    void updateToolButtons();
    void showMenu (int which, juce::Component& target);

    EditorContext& ctx;
    juce::ApplicationCommandManager& commands;

    juce::TextButton editMenu { "Edit" }, functionsMenu { "Functions" }, viewMenu { "View" };
    IconButton addTrackButton { "New Tracks", IconButton::Icon::plus };
    IconButton pointerTool { "Pointer Tool", IconButton::Icon::pointer, juce::Colour (0xff7fb2ec) };
    IconButton pencilTool { "Pencil Tool", IconButton::Icon::pencil, juce::Colour (0xff7fb2ec) };
    IconButton scissorsTool { "Scissors Tool", IconButton::Icon::scissors, juce::Colour (0xff7fb2ec) };
    IconButton eraserTool { "Eraser Tool", IconButton::Icon::eraser, juce::Colour (0xff7fb2ec) };
    juce::ComboBox snapBox;
    juce::Slider zoomSlider;

    std::unique_ptr<Ruler> ruler;
    std::unique_ptr<Lanes> lanes;
    juce::Component headerHolder;
    juce::OwnedArray<Header> headers;
    juce::ScrollBar vScroll { true }, hScroll { false };

    struct ZoomState { double pixelsPerBeat, scrollBeats; int trackHeight, scrollY; };
    std::optional<ZoomState> beforeFit;   // set while "zoom to fit" is on (Z toggles back)
    juce::Slider vZoomSlider;
    juce::TextButton waveZoomButton { "W" };
    double scrollBeats = 0.0;
    int scrollY = 0;
    int lastPlayheadX = -1;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TracksArea)
};

} // namespace thinkin
