#pragma once

#include "ControlBar.h"
#include "Inspector.h"
#include "Mixer.h"
#include "PianoRoll.h"
#include "DmxEditor.h"
#include "../Dmx/DmxOutput.h"
#include "VideoWindows.h"
#include "TracksArea.h"
#include "PerformView.h"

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
    enum class BottomPane { none, mixer, pianoRoll, dmxEditor };
    void showBottomPane (BottomPane);
    void showInspector (bool);
    void selectFirstMidiRegion();
    void routeDemoToOutputs();
    void setMainStageMode (bool on, PerformView::Mode mode = PerformView::Mode::edit);
    void buildDemoConcert();   // sends demo tracks to interface outputs (screenshots)

private:
    class Divider;
    class ToolPalette;

    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void timerCallback() override;

    bool saveDocument (bool saveAs);
    void createNewProject();
    void chooseAndOpen();
    void chooseAndImport (int command);
    void doExportStems();
    void doExportMidi();
    void doBounceMix();
    void showAudioSettings (int tab = 0);
    void showPluginManager();
    void showMessage (const juce::String& title, const juce::String& text);
    void showTransferHelp();
    void showKeyCommands();
    void afterProjectLoaded();

    void deleteSelectedRegions();
    void splitRegionsAt (std::vector<double> beats);
    void repeatSelection();
    void addTrack (Track::Type);
    void moveBars (int bars);
    void moveTo (double beat);
    void editSelectedRegions (const juce::String& undoName, std::function<void (Track&, Region&)>);
    bool selectionRange (double& start, double& end);    // false when no regions are selected
    void setLocators (double start, double end, bool enableCycle = true);
    int markerAt (double beat) const;                    // -1 = before the first marker
    void goToMarker (int index, bool setLocatorsToMarker, bool enableCycle);
    void stepRegionSelection (int direction, bool toggle);
    void copySelectedRegions();
    void pasteRegionsAtPlayhead();
    void joinSelectedRegions();
    void duplicateSelectedTrack (bool withContent);
    void doExportTrack();
    void askForText (const juce::String& title, const juce::String& label, const juce::String& initial,
                     std::function<void (const juce::String&)> onOk);
    void showToolPalette();
    void showKeyCommandEditor();
    void loadKeyMappings();
    void saveKeyMappings();

    struct ClipboardItem { juce::String trackId; int trackIndex = 0; Region region; };
    std::vector<ClipboardItem> clipboard;
    std::vector<juce::String> recalledSolo;   // Alt+S brings these solos back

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
    std::unique_ptr<DmxEditor> dmxEditor;
    std::unique_ptr<DmxOutput> dmx;
    std::unique_ptr<VideoEngine> video;
    std::unique_ptr<VideoOutputs> videoOutputs;
    std::unique_ptr<Divider> divider;
    std::unique_ptr<ToolPalette> toolPalette;
    std::unique_ptr<PerformView> performView;
    bool mainStageMode = false;
    juce::TooltipWindow tooltips { this, 600 };

    bool inspectorVisible = true;
    BottomPane bottom = BottomPane::none;
    int bottomHeight = 420;
    bool lastDirty = false;
    juce::String lastTitle;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainComponent)
};

} // namespace thinkin
