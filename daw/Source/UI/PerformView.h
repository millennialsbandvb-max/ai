#pragma once

#include "ChannelStrip.h"

namespace thinkin
{

// MainStage mode: a concert of sets and patches played live. As in MainStage
// it has three modes: Layout (arrange the screen controls and assign hardware),
// Edit (build patches: channel strips, splits and layers, mappings) and
// Perform (full-screen, for the stage).
class PerformView : public juce::Component, private Project::Listener, private juce::Timer,
                    private juce::MidiKeyboardState::Listener
{
public:
    explicit PerformView (EditorContext&);
    ~PerformView() override;

    enum class Mode { layout, edit, perform };
    void setMode (Mode);
    Mode getMode() const { return mode; }

    // Called when the view is shown or hidden (turns the engine's Perform routing on and off).
    void setActive (bool);

    void selectPatch (const juce::String& patchId, bool runActions = true);
    void stepPatch (int delta);
    void addPatch();
    void addSet();
    void ensureConcert();      // makes a first set and patch, and the default screen controls

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;

    std::function<void()> onExit;     // leave MainStage mode (back to the tracks)

    class Workspace;
    class PatchList;
    class StripsArea;
    class LayerEditor;

    // Applies a screen control's value to what it is mapped to.
    void applyControl (ScreenControl&, bool fromHardware);
    ControlTarget targetFor (const ScreenControl&);
    Track* stripAt (int index);
    void showControlInspector (const juce::String& controlId);
    void handleControlMenu (const juce::String& controlId, int item);
    void setTarget (const juce::String& controlId, const ControlTarget&);
    void showMappingMenu (const juce::String& controlId);
    juce::String selectedControlId;
    juce::String learningControlId;

private:
    void projectChanged (bool) override;
    void timerCallback() override;
    void handleNoteOn (juce::MidiKeyboardState*, int, int, float) override;
    void handleNoteOff (juce::MidiKeyboardState*, int, int, float) override;
    void refresh();
    void refreshInspector();
    void updateBlockedControllers();
    void syncControlsToPatch();

    EditorContext& ctx;
    Mode mode = Mode::edit;
    bool active = false;

    juce::TextButton layoutButton { "Layout" }, editButton { "Edit" }, performButton { "Perform" }, exitButton { "Tracks" };
    juce::MidiKeyboardState keyboardState;
    std::unique_ptr<Workspace> workspace;
    std::unique_ptr<PatchList> patchList;
    std::unique_ptr<StripsArea> strips;

    // Patch and control inspector (Edit and Layout modes).
    juce::Label inspTitle, patchNameLabel { {}, "Name" }, tempoLabel { {}, "Tempo" }, markerLabel { {}, "Go to Marker" },
                programLabel { {}, "Program Change" };
    juce::TextEditor patchName;
    juce::Slider tempo;
    juce::ToggleButton changeTempo { "Change Tempo" }, startPlay { "Start Playback" }, stopPlay { "Stop Playback" };
    juce::ComboBox marker, program;
    juce::Label controlTitle, controlLabelLabel { {}, "Label" }, hardwareLabel { {}, "Hardware" }, mappingLabel { {}, "Mapping" },
                hardwareInfo;
    juce::TextEditor controlLabel;
    juce::TextButton learnButton { "Learn" }, clearHardware { "Clear" }, mapButton { "Choose..." };
    juce::ToggleButton patchOnly { "This patch only" };
    juce::Label mappingInfo;
    juce::TextButton addKnob { "+ Knob" }, addFader { "+ Fader" }, addButton { "+ Button" }, deleteControl { "Delete" },
                     resetLayout { "Default Layout" };
    bool updating = false;
    juce::String shownPatchId;
    double releaseClearAt = 0.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PerformView)
};

} // namespace thinkin
