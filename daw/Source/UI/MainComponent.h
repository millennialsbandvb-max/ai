#pragma once

#include "ControlBar.h"
#include "Inspector.h"
#include "Mixer.h"
#include "PianoRoll.h"
#include "TracksArea.h"

namespace thinkin
{

class MainComponent : public juce::Component,
                      public juce::ApplicationCommandTarget,
                      public juce::MenuBarModel,
                      private juce::ChangeListener,
                      private juce::Timer
{
public:
    explicit MainComponent (juce::ApplicationCommandManager&);
    ~MainComponent() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    // ---- commands
    juce::ApplicationCommandTarget* getNextCommandTarget() override { return nullptr; }
    void getAllCommands (juce::Array<juce::CommandID>&) override;
    void getCommandInfo (juce::CommandID, juce::ApplicationCommandInfo&) override;
    bool perform (const InvocationInfo&) override;

    // ---- menus
    juce::StringArray getMenuBarNames() override;
    juce::PopupMenu getMenuForIndex (int, const juce::String&) override;
    void menuItemSelected (int, int) override {}

    // ---- documents
    bool confirmDiscardChanges();     // false = user cancelled
    bool loadProject (const juce::File&);
    void importFiles (const juce::StringArray& files, double atBeat, Track* target);
    juce::String getWindowTitle() const;
    std::function<void()> onTitleChanged;

    // ---- testing aids
    void buildDemoProject();
    enum class BottomPane { none, mixer, pianoRoll };
    void showBottomPane (BottomPane);
    void showInspector (bool);
    void selectFirstMidiRegion();
    void routeDemoToOutputs();   // sends demo tracks to interface outputs (screenshots)

private:
    class Divider;

    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void timerCallback() override;

    bool saveDocument (bool saveAs);
    void createNewProject();
    void chooseAndOpen();
    void chooseAndImport (int command);
    void doExportStems();
    void doExportMidi();
    void doBounceMix();
    void showAudioSettings();
    void showPluginManager();
    void showMessage (const juce::String& title, const juce::String& text);
    void showTransferHelp();
    void showKeyCommands();
    void afterProjectLoaded();

    void deleteSelectedRegions();
    void splitRegionsAtPlayhead();
    void repeatSelection();
    void addTrack (Track::Type);
    void moveBars (int bars);

    juce::ApplicationCommandManager& commands;
    Project project;
    PluginHost pluginHost;
    AudioEngine engine { project, pluginHost };
    EditorContext ctx { project, engine };

    std::unique_ptr<ControlBar> controlBar;
    std::unique_ptr<Inspector> inspector;
    std::unique_ptr<TracksArea> tracksArea;
    std::unique_ptr<Mixer> mixer;
    std::unique_ptr<PianoRoll> pianoRoll;
    std::unique_ptr<Divider> divider;
    juce::TooltipWindow tooltips { this, 600 };

    bool inspectorVisible = true;
    BottomPane bottom = BottomPane::none;
    int bottomHeight = 420;
    bool lastDirty = false;
    juce::String lastTitle;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainComponent)
};

} // namespace thinkin
