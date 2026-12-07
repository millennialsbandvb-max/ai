#include "MainComponent.h"
#include "CommandIDs.h"
#include "../IO/AafImport.h"
#include "../IO/LogicPackageImport.h"
#include "../IO/MidiIO.h"
#include "../IO/ProjectFile.h"
#include "../IO/StemsIO.h"
#include "../Dmx/DmxOutput.h"
#include "../Video/VideoDecoder.h"

namespace thinkin
{

// The bar between the arrangement and the mixer / piano roll; drag to resize.
class MainComponent::Divider : public juce::Component
{
public:
    explicit Divider (MainComponent& o) : owner (o) { setMouseCursor (juce::MouseCursor::UpDownResizeCursor); }
    void paint (juce::Graphics& g) override
    {
        g.fillAll (theme::outline);
        g.setColour (theme::panelLight);
        g.fillRect (getWidth() / 2 - 15, 2, 30, 2);
    }
    void mouseDown (const juce::MouseEvent&) override { start = owner.bottomHeight; }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        owner.bottomHeight = juce::jlimit (150, owner.getHeight() - 220, start - e.getDistanceFromDragStartY());
        owner.resized();
    }
private:
    MainComponent& owner;
    int start = 0;
};

// Runs a long job (rendering) on a background thread with a progress bar.
class ProgressJob : public juce::ThreadWithProgressWindow
{
public:
    ProgressJob (const juce::String& title, std::function<bool (ProgressJob&)> job)
        : ThreadWithProgressWindow (title, true, true), work (std::move (job)) {}
    void run() override { ok = work (*this); }
    bool ok = false;
private:
    std::function<bool (ProgressJob&)> work;
};

//==============================================================================
MainComponent::MainComponent (juce::ApplicationCommandManager& cm) : commands (cm)
{
    setOpaque (true);
    engine.openAudioDevice();
    engine.getDeviceManager().addChangeListener (this);
    engine.getSecondDevice().getManager().addChangeListener (this);
    pluginHost.getKnownPlugins().addChangeListener (this);

    dmx = std::make_unique<DmxOutput> (project, engine);
    ctx.dmx = dmx.get();
    video = std::make_unique<VideoEngine> (project, engine);
    videoOutputs = std::make_unique<VideoOutputs> (*video);
    ctx.video = video.get();
    video->onThumbnailsChanged = [this] { tracksArea->repaint(); };
    ctx.openPianoRoll = [this] { showBottomPane (BottomPane::pianoRoll); };
    ctx.openDmxEditor = [this] { showBottomPane (BottomPane::dmxEditor); };
    ctx.showMovieWindowForTrack = [this] (const juce::String& id) { videoOutputs->showTrackWindow (id); };
    // Playing the keyboard with a DMX track selected lights its note groups.
    ctx.onSelectedTrackChanged = [this] (Track* t)
    {
        dmx->setThruTrack (t != nullptr && t->type == Track::Type::dmx ? t->id : juce::String());
    };
    ctx.showDmxSettings = [this] { showAudioSettings (2); };
    ctx.showMessage = [this] (const juce::String& m) { showMessage ("thinkin", m); };
    ctx.scanPlugins = [this] { showPluginManager(); };
    ctx.showAudioSettings = [this] { showAudioSettings(); };
    ctx.importFiles = [this] (const juce::StringArray& f, double beat, Track* t) { importFiles (f, beat, t); };

    controlBar = std::make_unique<ControlBar> (ctx, commands);
    inspector = std::make_unique<Inspector> (ctx);
    tracksArea = std::make_unique<TracksArea> (ctx, commands);
    divider = std::make_unique<Divider> (*this);
    addAndMakeVisible (*controlBar);
    addAndMakeVisible (*inspector);
    addAndMakeVisible (*tracksArea);
    addChildComponent (*divider);

    commands.registerAllCommandsForTarget (this);
    loadKeyMappings();
    addKeyListener (commands.getKeyMappings());
    setWantsKeyboardFocus (true);

    setSize (1500, 920);
    startTimerHz (4);
}

MainComponent::~MainComponent()
{
    toolPalette.reset();
    performView.reset();
    commands.getKeyMappings()->removeChangeListener (this);
    ctx.closePluginWindows (nullptr);
    pluginHost.getKnownPlugins().removeChangeListener (this);
    engine.getDeviceManager().removeChangeListener (this);
    engine.getSecondDevice().getManager().removeChangeListener (this);
    engine.saveDeviceSetup();
    dmxEditor.reset();
    videoOutputs.reset();
    video.reset();
    pianoRoll.reset();
    mixer.reset();
    tracksArea.reset();
    inspector.reset();
    controlBar.reset();
}

//==============================================================================
void MainComponent::paint (juce::Graphics& g)
{
    g.fillAll (theme::window);
}

void MainComponent::resized()
{
    auto r = getLocalBounds();
    const bool fullPerform = mainStageMode && performView->getMode() == PerformView::Mode::perform;
    controlBar->setVisible (! fullPerform);
    if (! fullPerform)
        controlBar->setBounds (r.removeFromTop (54));
    if (performView != nullptr)
        performView->setVisible (mainStageMode);
    if (mainStageMode)
    {
        for (juce::Component* c : { (juce::Component*) inspector.get(), (juce::Component*) tracksArea.get(),
                                    (juce::Component*) mixer.get(), (juce::Component*) pianoRoll.get(),
                                    (juce::Component*) dmxEditor.get(), (juce::Component*) divider.get() })
            if (c != nullptr)
                c->setVisible (false);
        performView->setBounds (r);
        return;
    }
    tracksArea->setVisible (true);
    if (mixer) mixer->setVisible (bottom == BottomPane::mixer);
    if (pianoRoll) pianoRoll->setVisible (bottom == BottomPane::pianoRoll);
    if (dmxEditor) dmxEditor->setVisible (bottom == BottomPane::dmxEditor);
    inspector->setVisible (inspectorVisible);
    if (inspectorVisible)
        inspector->setBounds (r.removeFromLeft (Inspector::preferredWidth));

    juce::Component* bottomComp = bottom == BottomPane::mixer ? (juce::Component*) mixer.get()
                                : bottom == BottomPane::pianoRoll ? (juce::Component*) pianoRoll.get()
                                : bottom == BottomPane::dmxEditor ? (juce::Component*) dmxEditor.get() : nullptr;
    divider->setVisible (bottomComp != nullptr);
    if (bottomComp != nullptr)
    {
        const int h = juce::jlimit (150, juce::jmax (150, r.getHeight() - 220), bottomHeight);
        bottomComp->setBounds (r.removeFromBottom (h));
        divider->setBounds (r.removeFromBottom (6));
    }
    tracksArea->setBounds (r);
    controlBar->setViewStates (inspectorVisible, bottom == BottomPane::mixer, bottom == BottomPane::pianoRoll);
}

void MainComponent::showBottomPane (BottomPane pane)
{
    bottom = pane;
    if (pane == BottomPane::mixer && mixer == nullptr)
    {
        mixer = std::make_unique<Mixer> (ctx);
        addChildComponent (*mixer);
    }
    if (pane == BottomPane::pianoRoll && pianoRoll == nullptr)
    {
        pianoRoll = std::make_unique<PianoRoll> (ctx);
        addChildComponent (*pianoRoll);
    }
    if (pane == BottomPane::dmxEditor && dmxEditor == nullptr)
    {
        dmxEditor = std::make_unique<DmxEditor> (ctx);
        addChildComponent (*dmxEditor);
    }
    if (dmxEditor)
    {
        dmxEditor->setVisible (pane == BottomPane::dmxEditor);
        if (pane == BottomPane::dmxEditor)
            dmxEditor->showRegion (ctx.dmxRegionId);
    }
    if (mixer) mixer->setVisible (pane == BottomPane::mixer);
    if (pianoRoll)
    {
        pianoRoll->setVisible (pane == BottomPane::pianoRoll);
        if (pane == BottomPane::pianoRoll)
            pianoRoll->showRegion (ctx.pianoRollRegionId);
    }
    resized();
}

void MainComponent::buildDemoConcert()
{
    // A small concert: splits, layers and a song with a backing track.
    auto& c = project.concert;
    c = {};
    project.patchStrips.clear();
    c.addDefaultControls();
    auto makeSet = [&c] (const juce::String& name) -> PatchSet&
    {
        PatchSet s;
        s.id = Project::newId();
        s.name = name;
        c.sets.push_back (s);
        return c.sets.back();
    };
    makeSet ("Opener");
    project.addPatch (c.sets[0], "Grand Piano").strips.size();
    {
        auto& p = project.addPatch (c.sets[0], "Bass + Pad Split");
        auto& bass = *project.findTrack (p.strips[0]);
        bass.name = "Bass";
        bass.highKey = 59;
        bass.transpose = -12;
        auto& pad = project.addPatchStrip (p, Track::Type::instrument);
        pad.name = "Pad";
        pad.lowKey = 60;
        pad.volumeDb = -4.0f;
    }
    {
        auto& p = project.addPatch (c.sets[0], "Layered Strings");
        project.findTrack (p.strips[0])->name = "Strings";
        auto& oct = project.addPatchStrip (p, Track::Type::instrument);
        oct.name = "Strings 8va";
        oct.transpose = 12;
        oct.volumeDb = -8.0f;
        auto& vox = project.addPatchStrip (p, Track::Type::audio);
        vox.name = "Vocal Mic";
    }
    makeSet ("Song 2");
    {
        auto& p = project.addPatch (c.sets[1], "Backing Track + Keys");
        p.startPlayback = true;
        p.playbackMarker = project.markers.empty() ? -1 : 0;
        p.tempo = project.bpm;
        project.findTrack (p.strips[0])->name = "Keys";
    }
    c.activePatchId = c.sets[0].patches[1].id;
    for (auto& s : project.patchStrips)
        s->pushToLive();
    project.changed (true);
}

void MainComponent::setMainStageMode (bool on, PerformView::Mode mode)
{
    if (on && performView == nullptr)
    {
        performView = std::make_unique<PerformView> (ctx);
        performView->onExit = [this] { setMainStageMode (false); };
        addChildComponent (*performView);
    }
    if (performView != nullptr)
    {
        if (on)
            performView->setMode (mode);
        if (on != mainStageMode)
            performView->setActive (on);
    }
    mainStageMode = on;
    resized();
    if (on)
        performView->grabKeyboardFocus();
    commands.commandStatusChanged();
}

void MainComponent::showInspector (bool show)
{
    inspectorVisible = show;
    resized();
}

void MainComponent::changeListenerCallback (juce::ChangeBroadcaster* source)
{
    if (source == &engine.getDeviceManager() || source == &engine.getSecondDevice().getManager())
    {
        engine.saveDeviceSetup();
        project.changed (false);   // refresh input lists
    }
    else if (source == &pluginHost.getKnownPlugins())
        pluginHost.saveKnownPlugins();
    else if (source == commands.getKeyMappings())
        saveKeyMappings();
}

void MainComponent::timerCallback()
{
    const auto title = getWindowTitle();
    if (title != lastTitle)
    {
        lastTitle = title;
        if (onTitleChanged)
            onTitleChanged();
    }
}

juce::String MainComponent::getWindowTitle() const
{
    return project.name + (project.isDirty() ? " (edited)" : "") + " - thinkin";
}

void MainComponent::showMessage (const juce::String& title, const juce::String& text)
{
    juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, title, text);
}

//==============================================================================
// Commands

void MainComponent::getAllCommands (juce::Array<juce::CommandID>& c)
{
    for (int id = CommandIDs::newProject; id < CommandIDs::lastCommand; ++id)
        c.add (id);
}

void MainComponent::getCommandInfo (juce::CommandID id, juce::ApplicationCommandInfo& info)
{
    // Logic's default key commands, with Ctrl for Command and Alt for Option.
    // Logic's Control key becomes Ctrl+Alt where Logic uses Command with the same key.
    using namespace CommandIDs;
    using KP = juce::KeyPress;
    const auto cmd = juce::ModifierKeys::commandModifier;
    const auto shift = juce::ModifierKeys::shiftModifier;
    const auto alt = juce::ModifierKeys::altModifier;
    const bool hasRegions = ! ctx.selectedRegions.empty();
    const bool hasTrack = ctx.selectedTrack() != nullptr;
    const bool hasMarkers = ! project.markers.empty();
    const int needRegions = hasRegions ? 0 : juce::ApplicationCommandInfo::isDisabled;
    const int needTrack = hasTrack ? 0 : juce::ApplicationCommandInfo::isDisabled;
    const int needMarkers = hasMarkers ? 0 : juce::ApplicationCommandInfo::isDisabled;
    auto key = [&info] (int code, int mods = 0) { info.addDefaultKeypress (code, juce::ModifierKeys (mods)); };
    // Punctuation with Shift can arrive as the shifted character, so register both.
    auto shifted = [&info] (int plain, int shiftedChar, int mods)
    {
        info.addDefaultKeypress (plain, juce::ModifierKeys (mods | juce::ModifierKeys::shiftModifier));
        info.addDefaultKeypress (shiftedChar, juce::ModifierKeys (mods | juce::ModifierKeys::shiftModifier));
    };
    auto set = [&info] (const char* name, const char* cat, int flags = 0) { info.setInfo (name, "", cat, flags); };
    auto ticked = [] (bool b) { return b ? juce::ApplicationCommandInfo::isTicked : 0; };

    switch (id)
    {
        // ---- File
        case newProject:      set ("New...", "File"); key ('n', cmd); key ('n', cmd | shift); break;
        case openProject:     set ("Open...", "File"); key ('o', cmd); break;
        case saveProject:     set ("Save", "File"); key ('s', cmd); break;
        case saveProjectAs:   set ("Save As...", "File"); key ('s', cmd | shift); break;
        case importAny:       set ("Import...", "File"); key ('i', cmd); break;
        case importAudio:     set ("Audio File...", "File"); key ('i', cmd | shift); break;
        case importMidi:      set ("MIDI File...", "File"); break;
        case importAaf:       set ("AAF File...", "File", AafImport::isAvailable() ? 0 : juce::ApplicationCommandInfo::isDisabled); break;
        case importLogicFolder: set ("Logic Export Folder (stems + MIDI)...", "File"); break;
        case importLogicPackage: set ("Logic Project Package (.logicx, experimental)...", "File"); break;
        case exportTrack:     set ("Track as Audio File...", "File", needTrack); key ('e', cmd); break;
        case exportStems:     set ("All Tracks as Audio Files...", "File"); key ('e', cmd | shift); break;
        case exportMidi:      set ("Selection as MIDI File...", "File"); key ('e', cmd | alt); break;
        case bounceMix:       set ("Bounce Project or Section...", "File"); key ('b', cmd); break;
        case audioSettings:   set ("Audio and MIDI...", "Settings"); key (',', cmd); break;
        case pluginManager:   set ("Plug-in Manager (scan VST3)...", "Settings"); break;
        case keyCommandsWindow: set ("Key Commands > Edit Assignments...", "Settings"); key ('k', alt); break;

        // ---- Edit
        case undo:            set ("Undo", "Edit", project.canUndo() ? 0 : juce::ApplicationCommandInfo::isDisabled); key ('z', cmd); break;
        case redo:            set ("Redo", "Edit", project.canRedo() ? 0 : juce::ApplicationCommandInfo::isDisabled); key ('z', cmd | shift); break;
        case cutRegions:      set ("Cut", "Edit", needRegions); key ('x', cmd); break;
        case copyRegions:     set ("Copy", "Edit", needRegions); key ('c', cmd); break;
        case pasteRegions:    set ("Paste", "Edit", clipboard.empty() ? juce::ApplicationCommandInfo::isDisabled : 0); key ('v', cmd); break;
        case deleteSelection: set ("Delete", "Edit", needRegions); key (KP::backspaceKey); key (KP::deleteKey); break;
        case selectAll:       set ("Select All", "Edit"); key ('a', cmd); break;
        case deselectAll:     set ("Deselect All", "Edit"); key ('d', shift); break;
        case invertSelection: set ("Invert Selection", "Edit"); key ('i', shift); break;
        case selectInsideLocators: set ("Select All Inside Locators", "Edit"); key ('l', shift); break;
        case selectPreviousRegion: set ("Select Previous Region", "Edit"); key (KP::leftKey); break;
        case selectNextRegion:     set ("Select Next Region", "Edit"); key (KP::rightKey); break;
        case togglePreviousRegion: set ("Toggle Previous Region", "Edit"); key (KP::leftKey, shift); break;
        case toggleNextRegion:     set ("Toggle Next Region", "Edit"); key (KP::rightKey, shift); break;
        case splitAtPlayhead: set ("Split Regions at Playhead", "Edit"); key ('t', cmd); break;
        case splitAtLocators: set ("Split Regions at Locators", "Edit"); key ('t', cmd | alt); break;
        case joinRegions:     set ("Join Regions", "Edit", needRegions); key ('j', cmd); break;
        case repeatRegion:    set ("Repeat Regions...", "Edit", needRegions); key ('r', cmd); break;
        case muteRegion:      set ("Mute/Unmute Regions", "Edit", needRegions); key ('m', cmd); break;
        case quantizeRegions: set ("Quantize Selected Regions", "Edit", needRegions); key ('q'); break;
        case nudgeLeft:       set ("Nudge Region Position Left", "Edit", needRegions); key (KP::leftKey, alt); break;
        case nudgeRight:      set ("Nudge Region Position Right", "Edit", needRegions); key (KP::rightKey, alt); break;
        case transposeUp:     set ("Transpose Region +1 Semitone", "Edit", needRegions); key (KP::upKey, alt); break;
        case transposeDown:   set ("Transpose Region -1 Semitone", "Edit", needRegions); key (KP::downKey, alt); break;
        case transposeOctaveUp:   set ("Transpose Region +12 Semitones", "Edit", needRegions); key (KP::upKey, alt | shift); break;
        case transposeOctaveDown: set ("Transpose Region -12 Semitones", "Edit", needRegions); key (KP::downKey, alt | shift); break;
        case moveRegionToPlayhead: set ("Move Region to Playhead Position (Pickup Clock)", "Edit", needRegions); key (';'); break;
        case toggleSnap:      set ("Snap to Grid", "Edit", ticked (ctx.snapBeats > 0.0)); key ('g', cmd); break;
        case showToolMenu:    set ("Show Tool Menu", "Tools"); key ('t'); key (KP::escapeKey); break;
        case toolPointer:     set ("Pointer Tool", "Tools", ticked (ctx.tool == EditorContext::Tool::pointer)); break;
        case toolPencil:      set ("Pencil Tool", "Tools", ticked (ctx.tool == EditorContext::Tool::pencil)); break;
        case toolScissors:    set ("Scissors Tool", "Tools", ticked (ctx.tool == EditorContext::Tool::scissors)); break;
        case toolEraser:      set ("Eraser Tool", "Tools", ticked (ctx.tool == EditorContext::Tool::eraser)); break;

        // ---- Track
        case newAudioTrack:      set ("New Audio Track", "Track"); key ('a', cmd | alt); break;
        case newInstrumentTrack: set ("New Software Instrument Track", "Track"); key ('s', cmd | alt); break;
        case newDmxTrack:        set ("New DMX Lighting Track", "Track"); break;
        case newVideoTrack:      set ("New Video Track", "Track"); break;
        case toggleDmxEditor:    set ("Show DMX Editor", "View", ticked (bottom == BottomPane::dmxEditor)); break;
        case toggleMainStage:    set ("MainStage Mode", "View", ticked (mainStageMode));
                                 info.addDefaultKeypress ('m', juce::ModifierKeys::ctrlModifier | juce::ModifierKeys::altModifier); break;
        case mainStageLayout:    set ("MainStage: Layout", "View", ticked (mainStageMode && performView->getMode() == PerformView::Mode::layout)); break;
        case mainStageEdit:      set ("MainStage: Edit", "View", ticked (mainStageMode && performView->getMode() == PerformView::Mode::edit)); break;
        case mainStagePerform:   set ("MainStage: Perform", "View", ticked (mainStageMode && performView->getMode() == PerformView::Mode::perform)); break;
        case newPatch:           set ("New Patch", "MainStage", 0); info.setActive (mainStageMode); break;
        case newPatchSet:        set ("New Set", "MainStage", 0); info.setActive (mainStageMode); break;
        case dmxSettings:        set ("DMX Output...", "Settings"); break;
        case openMovie:          set ("Open Movie...", "File"); key ('o', cmd | alt); break;
        case toggleMovieWindow:  set ("Show Movie Windows", "View", ticked (videoOutputs->isMovieWindowShowing())); break;
        case videoOnMainDisplay: set ("Video Full Screen on This Display", "View", ticked (videoOutputs->isMainDisplayAllowed())); break;
        case duplicateTrack:     set ("New Track With Duplicate Settings", "Track", needTrack); key ('d', cmd); break;
        case duplicateTrackWithContent: set ("New Track With Duplicate Settings and Content", "Track", needTrack); key ('d', cmd | alt | shift); break;
        case deleteTrack:        set ("Delete Track", "Track", needTrack); key (KP::backspaceKey, cmd); key (KP::deleteKey, cmd); break;
        case renameTrack:        set ("Rename Track", "Track", needTrack); key (KP::returnKey, shift); break;
        case selectPreviousTrack: set ("Select Previous Track", "Track"); key (KP::upKey); break;
        case selectNextTrack:     set ("Select Next Track", "Track"); key (KP::downKey); break;
        case muteTrack:          set ("Toggle Track Mute", "Track"); key ('m'); break;
        case soloTrack:          set ("Toggle Track Solo", "Track"); key ('s'); break;
        case armTrack:           set ("Toggle Track Record Enable", "Track"); key ('r', cmd | alt); break;
        case monitorTrack:       set ("Toggle Input Monitoring", "Track"); key ('i', cmd | alt); break;
        case clearSolo:          set ("Clear Solo", "Track"); key ('s', alt); break;
        case muteOffAll:         set ("Mute Off for All", "Track"); key ('m', cmd | shift); break;

        // ---- Navigate (transport)
        case play:            set ("Play or Stop", "Navigate"); key (KP::spaceKey); break;
        case playFromSelection: set ("Play from Selection", "Navigate"); key (KP::spaceKey, shift); break;
        case stop:            set ("Stop", "Navigate"); key (KP::numberPad0); break;
        case pause:           set ("Pause", "Navigate"); key (KP::numberPadDecimalPoint); break;
        case previousBar:     set ("Rewind", "Navigate"); key (','); break;
        case nextBar:         set ("Forward", "Navigate"); key ('.'); break;
        case fastRewind:      set ("Fast Rewind", "Navigate"); shifted (',', '<', 0); break;
        case fastForward:     set ("Fast Forward", "Navigate"); shifted ('.', '>', 0); break;
        case goToStart:       set ("Go to Beginning", "Navigate"); key (KP::returnKey); break;
        case goToEndOfLastRegion: set ("Go to End of Last Region", "Navigate"); key (KP::returnKey, alt); break;
        case goToPosition:    set ("Go to Position...", "Navigate"); key ('/'); break;
        case goToLeftLocator: set ("Go to Left Locator", "Navigate"); break;
        case goToRightLocator: set ("Go to Right Locator", "Navigate"); break;
        case goToSelectionStart: set ("Go to Selection Start", "Navigate", needRegions); key (KP::homeKey, cmd); break;
        case goToSelectionEnd:   set ("Go to Selection End", "Navigate", needRegions); key (KP::endKey, cmd); break;
        case toggleCycle:     set ("Cycle", "Navigate", ticked (project.cycleEnabled)); key ('c'); break;
        case cycleToSelection: set ("Set Locators by Regions and Enable Cycle", "Navigate", needRegions); key ('u', cmd); break;
        case roundedCycleToSelection: set ("Set Rounded Locators by Regions and Enable Cycle", "Navigate", needRegions); key ('u'); break;
        case moveLocatorsForward:  set ("Move Locators Forward by Cycle Length", "Navigate"); shifted ('.', '>', cmd); break;
        case moveLocatorsBackward: set ("Move Locators Backwards by Cycle Length", "Navigate"); shifted (',', '<', cmd); break;
        case doubleCycle:     set ("Double Cycle Length", "Navigate"); shifted ('.', '>', cmd | alt); break;
        case halveCycle:      set ("Halve Cycle Length", "Navigate"); shifted (',', '<', cmd | alt); break;

        // ---- Markers
        case createMarker:    set ("Create Marker", "Navigate"); key ('\'', alt); break;
        case deleteMarker:    set ("Delete Marker", "Navigate", needMarkers); key (KP::backspaceKey, alt); key (KP::deleteKey, alt); break;
        case renameMarker:    set ("Rename Marker", "Navigate", needMarkers); shifted ('\'', '"', 0); break;
        case previousMarker:  set ("Go to Previous Marker and Set Locators", "Navigate", needMarkers); key (',', alt); break;
        case nextMarker:      set ("Go to Next Marker and Set Locators", "Navigate", needMarkers); key ('.', alt); break;
        case setLocatorsByMarker: set ("Set Locators by Marker and Enable Cycle", "Navigate", needMarkers); key ('c', cmd | alt); break;
        case setLocatorsByPreviousMarker: set ("Set Locators by Previous Marker and Enable Cycle", "Navigate", needMarkers); key (',', cmd | alt); break;
        case setLocatorsByNextMarker:     set ("Set Locators by Next Marker and Enable Cycle", "Navigate", needMarkers); key ('.', cmd | alt); break;
        case goToMarkerNumber: set ("Go to Marker Number...", "Navigate", needMarkers); key ('/', alt); break;
        case goToMarker1: case goToMarker2: case goToMarker3: case goToMarker4: case goToMarker5:
        case goToMarker6: case goToMarker7: case goToMarker8: case goToMarker9:
        {
            const int n = id - goToMarker1 + 1;
            info.setInfo ("Go to Marker Number " + juce::String (n), "", "Navigate", 0);
            key (KP::numberPad0 + n);
            break;
        }

        // ---- Record
        case record:          set ("Record", "Record"); key ('r'); break;
        case recordToggle:    set ("Record/Record Toggle", "Record"); key (KP::numberPadMultiply); break;
        case toggleMetronome: set ("Metronome Click", "Record", ticked (engine.isMetronomeOn())); key ('k'); break;

        // ---- View
        case toggleInspector: set ("Show Inspector", "View", ticked (inspectorVisible)); key ('i'); break;
        case toggleMixer:     set ("Show Mixer", "View", ticked (bottom == BottomPane::mixer)); key ('x'); break;
        case togglePianoRoll: set ("Show Piano Roll", "View", ticked (bottom == BottomPane::pianoRoll)); key ('p'); break;
        case openMainWindow:  set ("Open Main Window", "Window"); key ('1', cmd); break;
        case openMixer:       set ("Open Mixer", "Window"); key ('2', cmd); break;
        case openPianoRoll:   set ("Open Piano Roll", "Window"); key ('4', cmd); break;
        case zoomIn:          set ("Zoom Horizontal In", "View"); key (KP::rightKey, cmd); break;
        case zoomOut:         set ("Zoom Horizontal Out", "View"); key (KP::leftKey, cmd); break;
        case zoomVerticalIn:  set ("Zoom Vertical In", "View"); key (KP::downKey, cmd); break;
        case zoomVerticalOut: set ("Zoom Vertical Out", "View"); key (KP::upKey, cmd); break;
        case trackZoomIn:     set ("Individual Track Zoom In", "View", needTrack); key (KP::downKey, cmd | alt); break;
        case trackZoomOut:    set ("Individual Track Zoom Out", "View", needTrack); key (KP::upKey, cmd | alt); break;
        // Ctrl+Alt+Delete belongs to Windows, so only Backspace (the Mac's Delete key).
        case trackZoomReset:  set ("Reset Individual Track Zoom", "View", needTrack); key (KP::backspaceKey, cmd | alt); break;
        case trackZoomResetAll: set ("Individual Track Zoom Reset for All Tracks", "View"); key (KP::backspaceKey, cmd | alt | shift); break;
        case zoomToFit:       set ("Toggle Zoom to Fit Selection or All Contents", "View"); key ('z'); break;
        case zoomToFitLocators: set ("Zoom to Fit Locators", "View"); key ('z', cmd | alt | shift); break;
        case waveformZoomIn:  set ("Waveform Vertical Zoom In", "View"); key ('=', cmd); key ('+', cmd); key (KP::numberPadAdd, cmd); break;
        case waveformZoomOut: set ("Waveform Vertical Zoom Out", "View"); key ('-', cmd); key (KP::numberPadSubtract, cmd); break;
        case pageLeft:        set ("Page Left", "View"); key (KP::homeKey); break;
        case pageRight:       set ("Page Right", "View"); key (KP::endKey); break;
        case pageUp:          set ("Page Up", "View"); key (KP::pageUpKey); break;
        case pageDown:        set ("Page Down", "View"); key (KP::pageDownKey); break;
        case catchPlayhead:   set ("Catch Playhead Position", "View", ticked (ctx.catchPlayhead)); key ('`'); break;
        default: break;
    }
}

bool MainComponent::perform (const InvocationInfo& info)
{
    using namespace CommandIDs;
    const double bpb = project.beatsPerBar();
    switch (info.commandID)
    {
        case newProject:     createNewProject(); break;
        case openProject:    chooseAndOpen(); break;
        case saveProject:    saveDocument (false); break;
        case saveProjectAs:  saveDocument (true); break;
        case importAny: case importAudio: case importMidi: case importAaf: case importLogicFolder: case importLogicPackage:
            chooseAndImport (info.commandID);
            break;
        case exportTrack:    doExportTrack(); break;
        case exportStems:    doExportStems(); break;
        case exportMidi:     doExportMidi(); break;
        case bounceMix:      doBounceMix(); break;
        case audioSettings:  showAudioSettings(); break;
        case pluginManager:  showPluginManager(); break;
        case keyCommandsWindow: showKeyCommandEditor(); break;

        case undo: if (project.undo()) ctx.clearRegionSelection(); break;
        case redo: if (project.redo()) ctx.clearRegionSelection(); break;
        case cutRegions:   copySelectedRegions(); deleteSelectedRegions(); break;
        case copyRegions:  copySelectedRegions(); break;
        case pasteRegions: pasteRegionsAtPlayhead(); break;
        case deleteSelection: deleteSelectedRegions(); break;
        case selectAll: case deselectAll: case invertSelection: case selectInsideLocators:
        {
            std::set<juce::String> next;
            for (auto& t : project.tracks)
                for (auto& r : t->regions)
                {
                    const bool on = ctx.selectedRegions.count (r.id) > 0;
                    const bool inside = r.startBeat < project.cycleEndBeat && r.endBeat() > project.cycleStartBeat;
                    if (info.commandID == selectAll || (info.commandID == invertSelection && ! on)
                        || (info.commandID == selectInsideLocators && inside))
                        next.insert (r.id);
                }
            ctx.selectedRegions = next;
            ctx.sendChangeMessage();
            break;
        }
        case selectPreviousRegion: stepRegionSelection (-1, false); break;
        case selectNextRegion:     stepRegionSelection (1, false); break;
        case togglePreviousRegion: stepRegionSelection (-1, true); break;
        case toggleNextRegion:     stepRegionSelection (1, true); break;
        case splitAtPlayhead: splitRegionsAt ({ engine.getPositionBeats() }); break;
        case splitAtLocators: splitRegionsAt ({ project.cycleStartBeat, project.cycleEndBeat }); break;
        case joinRegions:     joinSelectedRegions(); break;
        case repeatRegion:    repeatSelection(); break;
        case muteRegion:
            editSelectedRegions ("Mute Regions", [] (Track&, Region& r) { r.muted = ! r.muted; });
            break;
        case quantizeRegions:
        {
            const double grid = ctx.snapBeats > 0.0 ? juce::jmin (ctx.snapBeats, 1.0) : 0.25;
            editSelectedRegions ("Quantize", [grid] (Track&, Region& r)
            {
                for (auto& n : r.notes)   // to the grid in project time, as Logic does
                    n.startBeat = juce::jmax (0.0, std::round ((r.startBeat + n.startBeat) / grid) * grid - r.startBeat);
            });
            break;
        }
        case nudgeLeft: case nudgeRight:
        {
            const double nudge = (info.commandID == nudgeLeft ? -1.0 : 1.0) * 0.25;   // Logic's default: one division
            editSelectedRegions ("Nudge", [nudge] (Track&, Region& r) { r.startBeat = juce::jmax (0.0, r.startBeat + nudge); });
            break;
        }
        case transposeUp: case transposeDown: case transposeOctaveUp: case transposeOctaveDown:
        {
            const int step = info.commandID == transposeUp ? 1 : info.commandID == transposeDown ? -1
                           : info.commandID == transposeOctaveUp ? 12 : -12;
            editSelectedRegions ("Transpose", [step] (Track&, Region& r)
            {
                for (auto& n : r.notes)
                    n.note = juce::jlimit (0, 127, n.note + step);
            });
            break;
        }
        case moveRegionToPlayhead:
        {
            const double now = engine.getPositionBeats();
            double first = 1e12;
            for (auto& id : ctx.selectedRegions)
                if (auto* r = project.findRegion (id))
                    first = juce::jmin (first, r->startBeat);
            editSelectedRegions ("Pickup Clock", [now, first] (Track&, Region& r) { r.startBeat += now - first; });
            break;
        }
        case toggleSnap:
            if (ctx.snapBeats > 0.0) { ctx.snapBeforeOff = ctx.snapBeats; ctx.snapBeats = 0.0; }
            else ctx.snapBeats = ctx.snapBeforeOff > 0.0 ? ctx.snapBeforeOff : 1.0;
            ctx.sendChangeMessage();
            break;
        case showToolMenu: showToolPalette(); break;
        case toolPointer:  ctx.tool = EditorContext::Tool::pointer; ctx.sendChangeMessage(); break;
        case toolPencil:   ctx.tool = EditorContext::Tool::pencil; ctx.sendChangeMessage(); break;
        case toolScissors: ctx.tool = EditorContext::Tool::scissors; ctx.sendChangeMessage(); break;
        case toolEraser:   ctx.tool = EditorContext::Tool::eraser; ctx.sendChangeMessage(); break;

        case newAudioTrack:      addTrack (Track::Type::audio); break;
        case newInstrumentTrack: addTrack (Track::Type::instrument); break;
        case newDmxTrack:        addTrack (Track::Type::dmx); break;
        case newVideoTrack:      addTrack (Track::Type::video); break;
        case toggleDmxEditor:    showBottomPane (bottom == BottomPane::dmxEditor ? BottomPane::none : BottomPane::dmxEditor); break;
        case toggleMainStage:    setMainStageMode (! mainStageMode); break;
        case mainStageLayout:    setMainStageMode (true, PerformView::Mode::layout); break;
        case mainStageEdit:      setMainStageMode (true, PerformView::Mode::edit); break;
        case mainStagePerform:   setMainStageMode (true, PerformView::Mode::perform); break;
        case newPatch:           if (performView) performView->addPatch(); break;
        case newPatchSet:        if (performView) performView->addSet(); break;
        case dmxSettings:        showAudioSettings (2); break;
        case openMovie:
        {
            juce::FileChooser chooser ("Open Movie", juce::File::getSpecialLocation (juce::File::userMoviesDirectory),
                                       VideoDecoder::fileWildcard());
            if (chooser.browseForMultipleFilesToOpen())
            {
                juce::StringArray paths;
                for (auto& f : chooser.getResults())
                    paths.add (f.getFullPathName());
                auto* t = ctx.selectedTrack();
                importFiles (paths, t != nullptr && t->type == Track::Type::video ? juce::jmax (0.0, engine.getPositionBeats()) : 0.0,
                             t != nullptr && t->type == Track::Type::video ? t : nullptr);
            }
            break;
        }
        case toggleMovieWindow:  videoOutputs->showMovieWindow (! videoOutputs->isMovieWindowShowing()); break;
        case videoOnMainDisplay: videoOutputs->setMainDisplayAllowed (! videoOutputs->isMainDisplayAllowed()); break;
        case duplicateTrack:            duplicateSelectedTrack (false); break;
        case duplicateTrackWithContent: duplicateSelectedTrack (true); break;
        case deleteTrack:
            if (auto* t = ctx.selectedTrack(); t != nullptr && t->type != Track::Type::aux)
            {
                const int index = project.indexOf (t);
                project.beginEdit ("Delete Track");
                ctx.closeWindowsForTrack (*t);
                project.removeTrack (t->id);
                ctx.selectTrack (project.tracks.empty() ? nullptr
                                 : project.tracks[(size_t) juce::jlimit (0, (int) project.tracks.size() - 1, index)].get());
                project.changed (true);
            }
            break;
        case renameTrack:
            if (auto* t = ctx.selectedTrack())
            {
                const auto trackId = t->id;
                askForText ("Rename Track", "Name", t->name, [this, trackId] (const juce::String& name)
                {
                    if (auto* tr = project.findTrack (trackId); tr != nullptr && name.isNotEmpty())
                    {
                        project.beginEdit ("Rename Track");
                        tr->name = name;
                        project.changed (true);
                    }
                });
            }
            break;
        case selectPreviousTrack: case selectNextTrack:
        {
            const int n = (int) project.tracks.size();
            if (n == 0) break;
            int i = project.indexOf (ctx.selectedTrack());
            i = i < 0 ? 0 : juce::jlimit (0, n - 1, i + (info.commandID == selectNextTrack ? 1 : -1));
            ctx.selectedRegions.clear();
            ctx.selectTrack (project.tracks[(size_t) i].get());
            tracksArea->ensureTrackVisible (i);
            break;
        }
        case muteTrack: case soloTrack: case armTrack: case monitorTrack:
            if (auto* t = ctx.selectedTrack())
            {
                auto& v = info.commandID == muteTrack ? t->mute : info.commandID == soloTrack ? t->solo
                        : info.commandID == armTrack ? t->armed : t->monitor;
                v = ! v;
                project.changed (false);
            }
            break;
        case clearSolo:
        {
            // Logic's Clear/Recall Solo: clears every solo, and brings them back when pressed again.
            bool any = false;
            for (auto* list : { &project.tracks, &project.auxes })
                for (auto& t : *list)
                    any = any || t->solo;
            if (any)
            {
                recalledSolo.clear();
                for (auto* list : { &project.tracks, &project.auxes })
                    for (auto& t : *list)
                        if (std::exchange (t->solo, false))
                            recalledSolo.push_back (t->id);
            }
            else
            {
                for (auto& trackId : recalledSolo)
                    if (auto* t = project.findTrack (trackId))
                        t->solo = true;
                recalledSolo.clear();
            }
            project.changed (false);
            break;
        }
        case muteOffAll:
            for (auto* list : { &project.tracks, &project.auxes })
                for (auto& t : *list)
                    t->mute = false;
            project.changed (false);
            break;

        case play:   engine.togglePlay(); break;
        case playFromSelection:
        {
            double s = 0.0, e = 0.0;
            if (selectionRange (s, e))
                engine.setPositionBeats (s);
            engine.play();
            break;
        }
        case stop:   engine.stop(); break;
        case pause:
            if (engine.isPlaying()) engine.pause(); else engine.play();
            break;
        case record: case recordToggle:
            if (! engine.isRecording() && engine.getDeviceManager().getCurrentAudioDevice() == nullptr)
                showMessage ("Record", "No audio device is open. Choose one in thinkin > Settings > Audio and MIDI.");
            engine.toggleRecord();
            break;
        case toggleCycle:     project.cycleEnabled = ! project.cycleEnabled; project.changed (true); break;
        case toggleMetronome: engine.setMetronome (! engine.isMetronomeOn()); break;
        case goToStart:       moveTo (0.0); break;
        case goToEndOfLastRegion: moveTo (project.endBeat()); break;
        case previousBar:     moveBars (-1); break;
        case nextBar:         moveBars (1); break;
        case fastRewind:      moveBars (-8); break;
        case fastForward:     moveBars (8); break;
        case goToLeftLocator:  moveTo (project.cycleStartBeat); break;
        case goToRightLocator: moveTo (project.cycleEndBeat); break;
        case goToSelectionStart: case goToSelectionEnd:
        {
            double s = 0.0, e = 0.0;
            if (selectionRange (s, e))
                moveTo (info.commandID == goToSelectionStart ? s : e);
            break;
        }
        case goToPosition:
            askForText ("Go to Position", "Bar Beat Division Tick", project.formatPosition (engine.getPositionBeats()),
                        [this] (const juce::String& text)
            {
                auto parts = juce::StringArray::fromTokens (text.replaceCharacters (".:", "  "), " ", "");
                parts.removeEmptyStrings();
                if (parts.isEmpty())
                    return;
                const double beatLen = 4.0 / project.timeSigDenominator;
                double beat = (juce::jmax (1, parts[0].getIntValue()) - 1) * project.beatsPerBar();
                if (parts.size() > 1) beat += (juce::jmax (1, parts[1].getIntValue()) - 1) * beatLen;
                if (parts.size() > 2) beat += (juce::jmax (1, parts[2].getIntValue()) - 1) * 0.25;
                if (parts.size() > 3) beat += (juce::jmax (1, parts[3].getIntValue()) - 1) * 0.25 / 240.0;
                moveTo (beat);
            });
            break;
        case cycleToSelection: case roundedCycleToSelection:
        {
            double s = 0.0, e = 0.0;
            if (selectionRange (s, e))
            {
                if (info.commandID == roundedCycleToSelection)
                {
                    s = std::floor (s / bpb + 1e-6) * bpb;
                    e = juce::jmax (s + bpb, std::ceil (e / bpb - 1e-6) * bpb);
                }
                setLocators (s, e);
            }
            break;
        }
        case moveLocatorsForward: case moveLocatorsBackward:
        {
            const double len = project.cycleEndBeat - project.cycleStartBeat;
            const double d = info.commandID == moveLocatorsForward ? len : -juce::jmin (len, project.cycleStartBeat);
            setLocators (project.cycleStartBeat + d, project.cycleEndBeat + d, false);
            break;
        }
        case doubleCycle: setLocators (project.cycleStartBeat, project.cycleStartBeat + 2.0 * (project.cycleEndBeat - project.cycleStartBeat), false); break;
        case halveCycle:  setLocators (project.cycleStartBeat, project.cycleStartBeat + 0.5 * (project.cycleEndBeat - project.cycleStartBeat), false); break;

        case createMarker:
        {
            const double beat = std::round (engine.getPositionBeats() / bpb) * bpb;   // Logic rounds to the bar
            for (auto& m : project.markers)
                if (std::abs (m.beat - beat) < 1e-6)
                    return true;
            project.markers.push_back ({ beat, "Marker " + juce::String ((int) project.markers.size() + 1) });
            std::sort (project.markers.begin(), project.markers.end(), [] (auto& a, auto& b) { return a.beat < b.beat; });
            project.changed (false);
            repaint();
            break;
        }
        case deleteMarker:
            if (const int i = markerAt (engine.getPositionBeats()); i >= 0)
            {
                project.markers.erase (project.markers.begin() + i);
                project.changed (false);
                repaint();
            }
            break;
        case renameMarker:
            if (const int i = markerAt (engine.getPositionBeats()); i >= 0)
                askForText ("Rename Marker", "Name", project.markers[(size_t) i].name, [this, i] (const juce::String& name)
                {
                    if (i < (int) project.markers.size())
                    {
                        project.markers[(size_t) i].name = name;
                        project.changed (false);
                        repaint();
                    }
                });
            break;
        case previousMarker: case nextMarker:
        case setLocatorsByPreviousMarker: case setLocatorsByNextMarker:
        {
            const bool forward = info.commandID == nextMarker || info.commandID == setLocatorsByNextMarker;
            const double now = engine.getPositionBeats();
            int target = -1;   // markers are kept in time order
            for (int i = 0; i < (int) project.markers.size(); ++i)
            {
                const double b = project.markers[(size_t) i].beat;
                if (forward && b > now + 1e-6) { target = i; break; }
                if (! forward && b < now - 1e-6) target = i;
            }
            if (target >= 0)
                goToMarker (target, true, info.commandID == setLocatorsByPreviousMarker || info.commandID == setLocatorsByNextMarker);
            break;
        }
        case setLocatorsByMarker:
            if (const int i = markerAt (engine.getPositionBeats()); i >= 0)
                goToMarker (i, true, true);
            break;
        case goToMarkerNumber:
            askForText ("Go to Marker Number", "Marker number", "1", [this] (const juce::String& text)
            {
                const int n = text.getIntValue();
                if (n >= 1 && n <= (int) project.markers.size())
                    goToMarker (n - 1, false, false);
            });
            break;
        case goToMarker1: case goToMarker2: case goToMarker3: case goToMarker4: case goToMarker5:
        case goToMarker6: case goToMarker7: case goToMarker8: case goToMarker9:
            if (const int i = info.commandID - goToMarker1; i < (int) project.markers.size())
                goToMarker (i, false, false);
            break;

        case toggleInspector: showInspector (! inspectorVisible); break;
        case toggleMixer:     showBottomPane (bottom == BottomPane::mixer ? BottomPane::none : BottomPane::mixer); break;
        case togglePianoRoll: showBottomPane (bottom == BottomPane::pianoRoll ? BottomPane::none : BottomPane::pianoRoll); break;
        case openMainWindow:  setMainStageMode (false); toFront (true); break;
        case openMixer:       setMainStageMode (false); showBottomPane (BottomPane::mixer); break;
        case openPianoRoll:   setMainStageMode (false); showBottomPane (BottomPane::pianoRoll); break;
        case zoomIn:  tracksArea->zoom (1.4); break;
        case zoomOut: tracksArea->zoom (1.0 / 1.4); break;
        case zoomVerticalIn:  tracksArea->zoomVertical (1.25); break;
        case zoomVerticalOut: tracksArea->zoomVertical (1.0 / 1.25); break;
        case trackZoomIn:  if (auto* t = ctx.selectedTrack()) tracksArea->zoomTrack (*t, 1.25); break;
        case trackZoomOut: if (auto* t = ctx.selectedTrack()) tracksArea->zoomTrack (*t, 1.0 / 1.25); break;
        case trackZoomReset: if (auto* t = ctx.selectedTrack()) tracksArea->resetTrackZoom (t); break;
        case trackZoomResetAll: tracksArea->resetTrackZoom (nullptr); break;
        case zoomToFit:          tracksArea->toggleZoomToFit(); break;
        case zoomToFitLocators:  tracksArea->zoomToFitLocators(); break;
        case waveformZoomIn:  tracksArea->zoomWaveform (1.41421356); break;
        case waveformZoomOut: tracksArea->zoomWaveform (1.0 / 1.41421356); break;
        case pageLeft:  tracksArea->page (-1, 0); break;
        case pageRight: tracksArea->page (1, 0); break;
        case pageUp:    tracksArea->page (0, -1); break;
        case pageDown:  tracksArea->page (0, 1); break;
        case catchPlayhead:
            ctx.catchPlayhead = ! ctx.catchPlayhead;
            if (ctx.catchPlayhead)
                tracksArea->scrollToShowPlayhead();
            break;
        default: return false;
    }
    commands.commandStatusChanged();
    return true;
}

//==============================================================================
// Menus

juce::StringArray MainComponent::getMenuBarNames()
{
    // Logic's menu bar. The first menu stands in for the "Logic Pro" app menu.
    return { "thinkin", "File", "Edit", "Track", "Navigate", "Record", "Mix", "View", "Window", "Help" };
}

juce::PopupMenu MainComponent::getMenuForIndex (int index, const juce::String&)
{
    using namespace CommandIDs;
    juce::PopupMenu m;
    auto add = [&m, this] (std::initializer_list<int> ids) { for (int id : ids) m.addCommandItem (&commands, id); };
    auto sub = [this] (std::initializer_list<int> ids)
    {
        juce::PopupMenu s;
        for (int id : ids)
            s.addCommandItem (&commands, id);
        return s;
    };
    switch (index)
    {
        case 0:
        {
            m.addItem ("About thinkin", [this]
            {
                showMessage ("About thinkin", "thinkin " + juce::JUCEApplication::getInstance()->getApplicationVersion()
                                              + "\nA Logic-style DAW for Windows, with MainStage mode, DMX and video tracks.");
            });
            m.addSeparator();
            m.addSubMenu ("Settings", sub ({ audioSettings, dmxSettings, pluginManager }));
            auto keys = sub ({ keyCommandsWindow });
            keys.addItem ("Show Key Commands (quick list)", [this] { showKeyCommands(); });
            m.addSubMenu ("Key Commands", keys);
            m.addSeparator();
            m.addCommandItem (&commands, juce::StandardApplicationCommandIDs::quit);
            break;
        }
        case 1:
            add ({ newProject, openProject });
            m.addSeparator();
            add ({ saveProject, saveProjectAs });
            m.addSeparator();
            m.addSubMenu ("Movie", sub ({ openMovie, toggleMovieWindow, videoOnMainDisplay }));
            m.addSubMenu ("Import", sub ({ importAny, importAudio, importMidi, importAaf, importLogicFolder, importLogicPackage }));
            m.addSubMenu ("Export", sub ({ exportMidi, exportTrack, exportStems }));
            m.addSubMenu ("Bounce", sub ({ bounceMix }));
            break;
        case 2:
            add ({ undo, redo });
            m.addSeparator();
            add ({ cutRegions, copyRegions, pasteRegions, deleteSelection });
            m.addSeparator();
            add ({ selectAll });
            m.addSubMenu ("Select", sub ({ deselectAll, invertSelection, selectInsideLocators,
                                           selectPreviousRegion, selectNextRegion, togglePreviousRegion, toggleNextRegion }));
            m.addSeparator();
            add ({ repeatRegion });
            m.addSubMenu ("Move", sub ({ nudgeLeft, nudgeRight, moveRegionToPlayhead }));
            m.addSubMenu ("Snap", sub ({ toggleSnap }));
            m.addSubMenu ("Split", sub ({ splitAtPlayhead, splitAtLocators }));
            m.addSubMenu ("Join", sub ({ joinRegions }));
            m.addSeparator();
            add ({ muteRegion });
            m.addSubMenu ("Transpose", sub ({ transposeUp, transposeDown, transposeOctaveUp, transposeOctaveDown }));
            add ({ quantizeRegions });
            break;
        case 3:
            add ({ newAudioTrack, newInstrumentTrack, newDmxTrack, newVideoTrack, duplicateTrack });
            m.addSubMenu ("Other", sub ({ duplicateTrackWithContent }));
            m.addSeparator();
            add ({ deleteTrack });
            m.addSeparator();
            add ({ renameTrack });
            m.addSeparator();
            add ({ selectPreviousTrack, selectNextTrack });
            break;
        case 4:
            m.addSubMenu ("Go To", sub ({ goToPosition, goToLeftLocator, goToRightLocator, goToSelectionStart, goToSelectionEnd,
                                          goToStart, goToEndOfLastRegion }));
            add ({ play, playFromSelection, stop, pause });
            m.addSeparator();
            add ({ previousBar, nextBar, fastRewind, fastForward });
            m.addSeparator();
            add ({ cycleToSelection, roundedCycleToSelection, toggleCycle });
            m.addSubMenu ("Other", sub ({ moveLocatorsForward, moveLocatorsBackward, doubleCycle, halveCycle }));
            m.addSeparator();
            m.addSubMenu ("Marker", sub ({ createMarker, deleteMarker, renameMarker, previousMarker, nextMarker,
                                           setLocatorsByMarker, setLocatorsByPreviousMarker, setLocatorsByNextMarker,
                                           goToMarkerNumber }));
            break;
        case 5: add ({ record, recordToggle }); m.addSeparator(); add ({ toggleMetronome }); break;
        case 6:
            add ({ muteTrack, soloTrack, armTrack, monitorTrack });
            m.addSeparator();
            add ({ clearSolo, muteOffAll });
            break;
        case 7:
            add ({ toggleInspector, toggleMixer, togglePianoRoll, toggleDmxEditor });
            m.addSeparator();
            add ({ zoomIn, zoomOut, zoomVerticalIn, zoomVerticalOut });
            m.addSubMenu ("Individual Track Zoom", sub ({ trackZoomIn, trackZoomOut, trackZoomReset, trackZoomResetAll }));
            add ({ zoomToFit, zoomToFitLocators, waveformZoomIn, waveformZoomOut });
            m.addSeparator();
            add ({ pageLeft, pageRight, pageUp, pageDown });
            m.addSeparator();
            add ({ catchPlayhead, showToolMenu });
            m.addSubMenu ("Tools", sub ({ toolPointer, toolPencil, toolScissors, toolEraser }));
            break;
        case 8:
            add ({ openMainWindow, openMixer, openPianoRoll, toggleMovieWindow });
            m.addSeparator();
            add ({ toggleMainStage });
            m.addSubMenu ("MainStage", sub ({ mainStageLayout, mainStageEdit, mainStagePerform, newPatch, newPatchSet }));
            break;
        case 9:
            m.addItem ("Moving Projects Between Logic and thinkin", [this] { showTransferHelp(); });
            m.addItem ("Key Commands (quick list)", [this] { showKeyCommands(); });
            break;
        default: break;
    }
    return m;
}

//==============================================================================
// Documents

bool MainComponent::confirmDiscardChanges()
{
    if (! project.isDirty())
        return true;
    const int r = juce::AlertWindow::showYesNoCancelBox (juce::MessageBoxIconType::QuestionIcon, "Save changes?",
                                                         "Do you want to save the changes to \"" + project.name + "\"?",
                                                         "Save", "Don't Save", "Cancel", this, nullptr);
    if (r == 0)
        return false;
    if (r == 1)
        return saveDocument (false);
    return true;
}

void MainComponent::createNewProject()
{
    if (! confirmDiscardChanges())
        return;
    engine.stop();
    ctx.closePluginWindows (nullptr);
    ctx.selectedRegions.clear();
    ctx.pianoRollRegionId.clear();
    project.clear();
    ctx.selectTrack (nullptr);
    project.changed (true);
    project.setClean();
}

void MainComponent::chooseAndOpen()
{
    if (! confirmDiscardChanges())
        return;
    juce::FileChooser chooser ("Open Project", juce::File::getSpecialLocation (juce::File::userDocumentsDirectory),
                               juce::String ("*") + ProjectFile::extension);
    if (chooser.browseForFileToOpen())
        loadProject (chooser.getResult());
}

bool MainComponent::loadProject (const juce::File& file)
{
    if (engine.isPlaying())
        engine.stop();
    ctx.closePluginWindows (nullptr);
    ctx.selectedRegions.clear();
    ctx.pianoRollRegionId.clear();
    juce::String error;
    if (! ProjectFile::load (project, file, error))
    {
        showMessage ("Open", error);
        return false;
    }
    afterProjectLoaded();
    return true;
}

void MainComponent::afterProjectLoaded()
{
    juce::StringArray errors;
    engine.restoreAllPlugins (errors);
    engine.setMasterVolumeDb (project.masterVolumeDb);
    engine.setPositionBeats (0.0);
    ctx.selectTrack (project.tracks.empty() ? nullptr : project.tracks.front().get());
    project.changed (true);
    project.setClean();
    if (! errors.isEmpty())
        showMessage ("Some plug-ins could not be loaded", errors.joinIntoString ("\n"));
}

bool MainComponent::saveDocument (bool saveAs)
{
    auto file = project.projectFile;
    if (saveAs || file == juce::File())
    {
        juce::FileChooser chooser ("Save Project", juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
                                                       .getChildFile (project.name + ProjectFile::extension),
                                   juce::String ("*") + ProjectFile::extension);
        if (! chooser.browseForFileToSave (true))
            return false;
        file = chooser.getResult().withFileExtension (ProjectFile::extension);
        // Like Logic, a project lives in its own folder with an "Audio Files" folder.
        const auto name = file.getFileNameWithoutExtension();
        if (file.getParentDirectory().getFileName() != name)
            file = file.getParentDirectory().getChildFile (name).getChildFile (name + ProjectFile::extension);
    }
    juce::String error;
    if (! ProjectFile::save (project, file, true, error))
    {
        showMessage ("Save", error);
        return false;
    }
    project.changed (true);
    project.setClean();
    return true;
}

void MainComponent::chooseAndImport (int command)
{
    using namespace CommandIDs;
    const auto docs = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory);
    const double beat = command == importAudio || command == importMidi || command == importAny ? juce::jmax (0.0, engine.getPositionBeats()) : 0.0;

    if (command == importLogicFolder || command == importLogicPackage)
    {
        juce::FileChooser chooser (command == importLogicFolder ? "Choose the folder Logic exported to"
                                                                : "Choose a .logicx project (copied from the Mac)", docs);
        if (chooser.browseForDirectory())
            importFiles ({ chooser.getResult().getFullPathName() }, 0.0, nullptr);
        return;
    }
    const auto pattern = command == importAny ? "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.caf;*.mid;*.midi;*.aaf;" + VideoDecoder::fileWildcard()
                       : command == importAudio ? "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.caf"
                       : command == importMidi ? "*.mid;*.midi" : "*.aaf";
    juce::FileChooser chooser ("Import", docs, pattern);
    if (chooser.browseForMultipleFilesToOpen())
    {
        juce::StringArray paths;
        for (auto& f : chooser.getResults())
            paths.add (f.getFullPathName());
        importFiles (paths, beat, nullptr);
    }
}

void MainComponent::importFiles (const juce::StringArray& paths, double atBeat, Track* target)
{
    juce::StringArray log;
    juce::Array<juce::File> audio;
    bool showLog = false;
    const auto tracksBefore = project.tracks.size();
    juce::String targetId = target != nullptr ? target->id : juce::String();

    project.beginEdit ("Import");
    for (auto& path : paths)
    {
        const juce::File f (path);
        if (f.isDirectory())
        {
            showLog = true;
            if (LogicPackageImport::looksLikeLogicPackage (f))
            {
                auto result = LogicPackageImport::import (project, engine.getFileCache(), f);
                log.addArray (result.log);
            }
            else
                StemsIO::importFolder (project, engine.getFileCache(), f, log);
        }
        else if (f.hasFileExtension ("aaf"))
        {
            showLog = true;
            juce::String error;
            if (AafImport::import (project, engine.getFileCache(), f, log, error) == 0 && error.isNotEmpty())
                log.add (error);
        }
        else if (StemsIO::isMidiFile (f))
        {
            const bool applyTempo = project.endBeat() <= 0.0;
            MidiIO::import (project, f, atBeat, applyTempo, log);
        }
        else if (VideoDecoder::isVideoFile (f))
        {
            // A movie: onto the video track it was dropped on, or a new one.
            juce::String error;
            auto decoder = VideoDecoder::open (f, error);
            if (decoder == nullptr)
            {
                showLog = true;
                log.add (error);
                continue;
            }
            auto* t = project.findTrack (targetId);
            if (t == nullptr || t->type != Track::Type::video)
                t = &project.addTrack (Track::Type::video, f.getFileNameWithoutExtension());
            Region r;
            r.id = Project::newId();
            r.kind = Region::Kind::video;
            r.name = f.getFileNameWithoutExtension();
            r.videoFile = f;
            r.startBeat = atBeat;
            r.lengthBeats = project.secondsToBeats (juce::jmax (0.1, decoder->getDuration()));
            t->regions.push_back (r);
            ctx.selectRegion (r.id, false);
        }
        else if (StemsIO::isAudioFile (f))
            audio.add (f);
        else
            log.add ("Skipped " + f.getFileName());
    }

    auto* targetTrack = project.findTrack (targetId);
    if (audio.size() == 1 && targetTrack != nullptr && targetTrack->type == Track::Type::audio)
    {
        const auto info = engine.getFileCache().getInfo (audio.getFirst());
        if (info.ok)
        {
            Region r;
            r.id = Project::newId();
            r.kind = Region::Kind::audio;
            r.name = audio.getFirst().getFileNameWithoutExtension();
            r.audioFile = audio.getFirst();
            r.startBeat = atBeat;
            r.lengthBeats = project.secondsToBeats (info.lengthSeconds());
            targetTrack->regions.push_back (r);
            ctx.selectRegion (r.id, false);
        }
    }
    else if (! audio.isEmpty())
        StemsIO::importAudioFiles (project, engine.getFileCache(), audio, atBeat, log);

    project.changed (true);
    if (project.tracks.size() > tracksBefore)
        ctx.selectTrack (project.tracks[tracksBefore].get());
    if (showLog && ! log.isEmpty())
        showMessage ("Import", log.joinIntoString ("\n"));
    else if (project.tracks.size() == tracksBefore && audio.isEmpty() && ! log.isEmpty())
        showMessage ("Import", log.joinIntoString ("\n"));
}

void MainComponent::doExportStems()
{
    if (project.endBeat() <= 0.0)
    {
        showMessage ("Export", "There is nothing to export yet.");
        return;
    }
    juce::FileChooser chooser ("Choose where to put the exported tracks",
                               project.projectFile != juce::File() ? project.projectFile.getParentDirectory()
                                                                   : juce::File::getSpecialLocation (juce::File::userDocumentsDirectory));
    if (! chooser.browseForDirectory())
        return;
    const auto folder = chooser.getResult().getChildFile (juce::File::createLegalFileName (project.name) + " - Tracks for Logic");
    engine.stop();
    engine.rebuildSnapshot();
    juce::StringArray log;
    ProgressJob job ("Exporting tracks...", [this, folder, &log] (ProgressJob& j)
    {
        StemsIO::ExportOptions options;
        return StemsIO::exportStems (project, engine, folder, options, log, [&j] (double p)
        {
            j.setProgress (p);
            return ! j.threadShouldExit();
        });
    });
    job.runThread();
    showMessage (job.ok ? "Export finished" : "Export", (job.ok ? "Saved to " + folder.getFullPathName() + "\n\n" : juce::String())
                 + log.joinIntoString ("\n"));
}

void MainComponent::doExportMidi()
{
    juce::FileChooser chooser ("Export MIDI File", juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
                                                       .getChildFile (project.name + ".mid"), "*.mid");
    if (! chooser.browseForFileToSave (true))
        return;
    juce::String error;
    if (MidiIO::write (project, chooser.getResult().withFileExtension (".mid"), error))
        showMessage ("Export", "Saved " + chooser.getResult().withFileExtension (".mid").getFileName()
                               + ". In Logic, use File > Import > MIDI File.");
    else
        showMessage ("Export", error);
}

void MainComponent::doBounceMix()
{
    juce::FileChooser chooser ("Bounce Project", juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
                                                     .getChildFile (project.name + ".wav"), "*.wav");
    if (! chooser.browseForFileToSave (true))
        return;
    const auto file = chooser.getResult().withFileExtension (".wav");
    engine.stop();
    engine.rebuildSnapshot();
    juce::String error;
    ProgressJob job ("Bouncing...", [this, file, &error] (ProgressJob& j)
    {
        return StemsIO::bounceMix (project, engine, file, 24, error, [&j] (double p)
        {
            j.setProgress (p);
            return ! j.threadShouldExit();
        });
    });
    job.runThread();
    showMessage ("Bounce", job.ok ? "Saved " + file.getFullPathName() : error);
}

namespace
{
    // Second tab of Audio Settings: a device that plays alongside the main
    // interface (built-in headphones, say). ASIO drives one interface only, so
    // this device runs through Windows Audio or DirectSound and is kept in step
    // with the interface by thinkin.
    class SecondDevicePage : public juce::Component
    {
    public:
        explicit SecondDevicePage (SecondDevice& d)
            : device (d), selector (d.getManager(), 0, 0, 1, DriftFifo::maxChannels, false, false, true, false)
        {
            info.setText ("Use this for headphones or speakers that are not part of your audio interface "
                          "(for example Realtek headphones next to an X18 on ASIO). Choose Windows Audio as "
                          "the type and pick the device. Its outputs then appear as Device 2 in every Output "
                          "menu, and the Stereo Out's output slot can copy the main mix to it. Expect a little "
                          "more delay on this device than on the interface.",
                          juce::dontSendNotification);
            info.setColour (juce::Label::textColourId, theme::textDim);
            info.setFont (theme::font (12.0f));
            info.setJustificationType (juce::Justification::topLeft);
            addAndMakeVisible (info);
            addAndMakeVisible (selector);
            off.onClick = [this] { device.close(); };
            addAndMakeVisible (off);
        }

        void resized() override
        {
            auto r = getLocalBounds().reduced (12);
            info.setBounds (r.removeFromTop (78));
            off.setBounds (r.removeFromBottom (28).removeFromRight (160));
            selector.setBounds (r);
        }

    private:
        SecondDevice& device;
        juce::Label info;
        juce::AudioDeviceSelectorComponent selector;
        juce::TextButton off { "Turn Off Device 2" };
    };

    // Settings > DMX Output: the Enttec DMX USB Pro's COM port.
    class DmxPage : public juce::Component, private juce::Timer
    {
    public:
        explicit DmxPage (DmxOutput& d) : dmx (d)
        {
            info.setText ("thinkin sends DMX tracks to an Enttec DMX USB Pro (or a compatible \"Pro\" interface "
                          "such as DMXking ultraDMX Pro). Plug it in, then choose its COM port. If it is not in "
                          "the list, install the FTDI VCP driver from ftdichip.com and click Refresh.",
                          juce::dontSendNotification);
            info.setColour (juce::Label::textColourId, theme::textDim);
            info.setFont (theme::font (12.0f));
            info.setJustificationType (juce::Justification::topLeft);
            addAndMakeVisible (info);
            addAndMakeVisible (ports);
            for (auto* b : { &refresh, &connect, &off, &test })
                addAndMakeVisible (*b);
            refresh.onClick = [this] { fillPorts(); };
            connect.onClick = [this]
            {
                const int i = ports.getSelectedItemIndex();
                if (i < 0 || i >= (int) found.size())
                    return;
                juce::String error;
                dmx.openPort (found[(size_t) i].name, error);
            };
            off.onClick = [this] { dmx.closePort(); };
            test.setClickingTogglesState (true);
            test.onClick = [this]
            {
                for (int ch = 1; ch <= DmxOutput::numChannels; ++ch)
                    dmx.setLive (ch, test.getToggleState() ? 255 : -1);
            };
            status.setFont (theme::font (13.0f, true));
            addAndMakeVisible (status);
            fillPorts();
            startTimerHz (4);
            timerCallback();
        }

        ~DmxPage() override
        {
            if (test.getToggleState())
                dmx.releaseAll();
        }

        void resized() override
        {
            auto r = getLocalBounds().reduced (12);
            info.setBounds (r.removeFromTop (64));
            auto row = r.removeFromTop (28);
            refresh.setBounds (row.removeFromRight (90));
            row.removeFromRight (6);
            ports.setBounds (row);
            r.removeFromTop (8);
            auto buttons = r.removeFromTop (28);
            connect.setBounds (buttons.removeFromLeft (120));
            buttons.removeFromLeft (6);
            off.setBounds (buttons.removeFromLeft (120));
            buttons.removeFromLeft (6);
            test.setBounds (buttons.removeFromLeft (190));
            r.removeFromTop (12);
            status.setBounds (r.removeFromTop (24));
        }

    private:
        void fillPorts()
        {
            found = SerialPort::list();
            ports.clear (juce::dontSendNotification);
            int id = 1, selected = 0;
            for (auto& p : found)
            {
                ports.addItem (p.description, id);
                if (p.name == dmx.getPortName() || (selected == 0 && p.description.containsIgnoreCase ("FTDI")))
                    selected = id;
                ++id;
            }
            ports.setTextWhenNoChoicesAvailable ("No COM ports found: is the interface plugged in?");
            ports.setSelectedId (selected != 0 ? selected : 1, juce::dontSendNotification);
        }

        void timerCallback() override { status.setText ("Status: " + dmx.getStatus(), juce::dontSendNotification); }

        DmxOutput& dmx;
        std::vector<SerialPort::Info> found;
        juce::Label info, status;
        juce::ComboBox ports;
        juce::TextButton refresh { "Refresh" }, connect { "Connect" }, off { "Turn Off" }, test { "Test: All Channels Full" };
    };
}

void MainComponent::showAudioSettings (int tab)
{
    auto* tabs = new juce::TabbedComponent (juce::TabbedButtonBar::TabsAtTop);
    tabs->addTab ("Audio Interface", theme::panel,
                  new juce::AudioDeviceSelectorComponent (engine.getDeviceManager(), 0, 64, 1, 64, true, false, true, false), true);
    tabs->addTab ("Device 2 (Headphones)", theme::panel, new SecondDevicePage (engine.getSecondDevice()), true);
    tabs->addTab ("DMX Output", theme::panel, new DmxPage (*dmx), true);
    tabs->setCurrentTabIndex (tab);
    tabs->setSize (600, 560);
    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned (tabs);
    o.dialogTitle = "Audio and MIDI Settings";
    o.dialogBackgroundColour = theme::panel;
    o.useNativeTitleBar = true;
    o.resizable = true;
    o.launchAsync();
}

void MainComponent::showPluginManager()
{
    auto* list = new juce::PluginListComponent (pluginHost.getFormatManager(), pluginHost.getKnownPlugins(),
                                                pluginHost.getDeadMansPedalFile(), pluginHost.getSettings(), true);
    list->setSize (720, 520);
    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned (list);
    o.dialogTitle = "Plug-in Manager: use Options > Scan for new or updated VST3 plug-ins";
    o.dialogBackgroundColour = theme::panel;
    o.useNativeTitleBar = true;
    o.resizable = true;
    o.launchAsync();
}

void MainComponent::showTransferHelp()
{
    showMessage ("Moving projects between Logic and thinkin",
        "LOGIC (Mac) -> THINKIN (PC)\n"
        "1. In Logic: File > Export > All Tracks as Audio Files. Choose WAV, 24-bit, and tick\n"
        "   \"Include Volume/Pan Automation\" if you want the mix printed.\n"
        "2. In Logic: select the MIDI regions, File > Export > Selection as MIDI File, into the same folder.\n"
        "3. Copy the folder to the PC. In thinkin: File > Import > Logic Export Folder.\n"
        "   Tempo, signature and key come from the MIDI file; every audio track starts at bar 1.\n\n"
        "For audio edits with region positions and fades, export AAF from Logic\n"
        "(File > Export > Project as AAF File) and use File > Import > AAF File.\n\n"
        "A .logicx package copied to the PC can be opened with File > Import > Logic Project Package.\n"
        "This is experimental: it reads tempo, key and the recorded audio only.\n\n"
        "THINKIN (PC) -> LOGIC (Mac)\n"
        "1. File > Export > All Tracks as Audio Files (Shift+Ctrl+E). Every track (instruments too)\n"
        "   becomes a WAV starting at bar 1, plus one MIDI file and a Project Info.txt.\n"
        "2. In Logic: create a project at the tempo shown in Project Info.txt, drag the WAV files\n"
        "   into the Tracks area at bar 1, and File > Import > MIDI File for the instrument parts.");
}

void MainComponent::showKeyCommands()
{
    showMessage ("Key Commands (Logic defaults: Ctrl = Command, Alt = Option)",
        "Space  Play or Stop     Shift+Space  Play from selection     Num 0  Stop     Num .  Pause\n"
        "R  Record     Num *  Record toggle     C  Cycle     K  Metronome     Return  Go to beginning\n"
        ",  .  Rewind / Forward     Shift+,  Shift+.  Fast     /  Go to position     Alt+Return  End of last region\n"
        "U / Ctrl+U  Locators by regions     Ctrl+Shift+,  .  Move locators     Ctrl+Alt+Shift+,  .  Halve / double cycle\n"
        "Alt+'  Create marker     Alt+Backspace  Delete marker     Shift+'  Rename     Alt+,  .  Previous / next marker\n"
        "Ctrl+Alt+C  Locators by marker     Num 1-9  Go to marker     Alt+/  Go to marker number\n\n"
        "Up / Down  Select track     Left / Right  Select region     Shift+Left / Right  Toggle region\n"
        "M  Mute     S  Solo     Alt+S  Clear solo     Ctrl+Shift+M  Mute off for all\n"
        "Ctrl+Alt+R  Record enable     Ctrl+Alt+I  Input monitoring     Shift+Return  Rename track\n"
        "Ctrl+Alt+A  New audio track     Ctrl+Alt+S  New instrument track     Ctrl+D  Duplicate track\n\n"
        "Ctrl+X / C / V  Cut / Copy / Paste     Ctrl+A  Select all     Shift+D  Deselect     Shift+I  Invert\n"
        "Ctrl+T  Split at playhead     Ctrl+Alt+T  Split at locators     Ctrl+J  Join     Ctrl+R  Repeat\n"
        "Ctrl+M  Mute region     Q  Quantize     Alt+Left / Right  Nudge     Alt+Up / Down  Transpose\n"
        ";  Move region to playhead     Ctrl+G  Snap     T or Esc  Tool menu\n\n"
        "Ctrl+Left / Right  Zoom horizontal     Ctrl+Up / Down  Zoom vertical     Z  Zoom to fit\n"
        "Ctrl+Alt+Up / Down  Zoom one track     Ctrl+Alt+Backspace  Reset track zoom     Ctrl+= / -  Waveform zoom\n"
        "Home / End  Page left / right     Page Up / Down     `  Catch playhead     Ctrl+Wheel  Zoom\n\n"
        "I  Inspector     X  Mixer     P  Piano Roll     Alt+K  Edit key commands\n"
        "Ctrl+N / O / S  New / Open / Save     Ctrl+I  Import     Ctrl+E  Export track     Ctrl+B  Bounce");
}

void MainComponent::showKeyCommandEditor()
{
    auto* editor = new juce::KeyMappingEditorComponent (*commands.getKeyMappings(), true);
    editor->setSize (620, 640);
    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned (editor);
    o.dialogTitle = "Key Commands";
    o.dialogBackgroundColour = theme::panel;
    o.useNativeTitleBar = true;
    o.resizable = true;
    o.launchAsync();
}

static juce::File keyMappingsFile()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
               .getChildFile ("thinkin").getChildFile ("KeyCommands.xml");
}

void MainComponent::loadKeyMappings()
{
    // Only changes from the defaults are stored, so new default keys still arrive with updates.
    if (auto xml = juce::XmlDocument::parse (keyMappingsFile()))
        commands.getKeyMappings()->restoreFromXml (*xml);
    commands.getKeyMappings()->addChangeListener (this);
}

void MainComponent::saveKeyMappings()
{
    if (auto xml = commands.getKeyMappings()->createXml (true))
    {
        keyMappingsFile().getParentDirectory().createDirectory();
        xml->writeTo (keyMappingsFile());
    }
}

//==============================================================================
// Logic's tool menu: T (or Esc) opens it under the mouse, then a letter picks the tool.
class MainComponent::ToolPalette : public juce::Component
{
public:
    ToolPalette (MainComponent& o) : owner (o)
    {
        setWantsKeyboardFocus (true);
        setSize (190, 8 + 24 * (int) items.size());
    }

    void paint (juce::Graphics& g) override
    {
        g.setColour (juce::Colour (0xff2b2b2e));
        g.fillRoundedRectangle (getLocalBounds().toFloat(), 6.0f);
        g.setColour (juce::Colours::black.withAlpha (0.6f));
        g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (0.5f), 6.0f, 1.0f);
        for (int i = 0; i < (int) items.size(); ++i)
        {
            auto r = juce::Rectangle<int> (4, 4 + i * 24, getWidth() - 8, 24);
            const bool current = owner.ctx.tool == items[(size_t) i].tool;
            if (i == hover || current)
            {
                g.setColour (i == hover ? juce::Colour (0xff3d6fd9) : juce::Colours::white.withAlpha (0.1f));
                g.fillRoundedRectangle (r.toFloat(), 4.0f);
            }
            g.setColour (juce::Colours::white);
            g.setFont (theme::font (13.0f));
            g.drawText (items[(size_t) i].name, r.withTrimmedLeft (10), juce::Justification::centredLeft);
            g.setColour (juce::Colours::white.withAlpha (0.6f));
            g.drawText (juce::String::charToString (items[(size_t) i].key), r.withTrimmedRight (10), juce::Justification::centredRight);
        }
    }

    void mouseMove (const juce::MouseEvent& e) override { hover = (e.y - 4) / 24; repaint(); }
    void mouseExit (const juce::MouseEvent&) override   { hover = -1; repaint(); }
    void mouseUp (const juce::MouseEvent& e) override
    {
        const int i = (e.y - 4) / 24;
        if (i >= 0 && i < (int) items.size())
            choose (items[(size_t) i].tool);
    }

    bool keyPressed (const juce::KeyPress& k) override
    {
        if (k == juce::KeyPress::escapeKey)
        {
            // Esc in the open menu picks the Pointer tool, as in Logic.
            choose (EditorContext::Tool::pointer);
            return true;
        }
        const auto c = juce::CharacterFunctions::toUpperCase (k.getTextCharacter());
        for (auto& it : items)
            if (c == it.key)
            {
                choose (it.tool);
                return true;
            }
        close();
        return true;
    }

    void focusLost (FocusChangeType) override { close(); }

private:
    void choose (EditorContext::Tool t)
    {
        owner.ctx.tool = t;
        owner.ctx.sendChangeMessage();
        owner.commands.commandStatusChanged();
        close();
    }

    void close()
    {
        juce::Component::SafePointer<MainComponent> o (&owner);
        juce::MessageManager::callAsync ([o] { if (o != nullptr) o->toolPalette.reset(); });
        setVisible (false);
    }

    struct Item { const char* name; juce::juce_wchar key; EditorContext::Tool tool; };
    const std::vector<Item> items {
        { "Pointer Tool",  'T', EditorContext::Tool::pointer },
        { "Pencil Tool",   'P', EditorContext::Tool::pencil },
        { "Eraser Tool",   'E', EditorContext::Tool::eraser },
        { "Scissors Tool", 'I', EditorContext::Tool::scissors },
    };
    MainComponent& owner;
    int hover = -1;
};

void MainComponent::showToolPalette()
{
    toolPalette = std::make_unique<ToolPalette> (*this);
    auto pos = getMouseXYRelative();
    if (! getLocalBounds().contains (pos))
        pos = getLocalBounds().getCentre();
    toolPalette->setTopLeftPosition (juce::jlimit (0, juce::jmax (0, getWidth() - toolPalette->getWidth()), pos.x),
                                     juce::jlimit (0, juce::jmax (0, getHeight() - toolPalette->getHeight()), pos.y));
    addAndMakeVisible (*toolPalette);
    toolPalette->grabKeyboardFocus();
}

void MainComponent::doExportTrack()
{
    auto* t = ctx.selectedTrack();
    if (t == nullptr || t->type == Track::Type::aux)
        return;
    if (t->regions.empty())
    {
        showMessage ("Export", "\"" + t->name + "\" has no regions to export.");
        return;
    }
    juce::FileChooser chooser ("Export Track as Audio File",
                               project.projectFile != juce::File() ? project.projectFile.getParentDirectory()
                                                                   : juce::File::getSpecialLocation (juce::File::userDocumentsDirectory));
    if (! chooser.browseForDirectory())
        return;
    const auto folder = chooser.getResult();
    engine.stop();
    engine.rebuildSnapshot();
    juce::StringArray log;
    StemsIO::ExportOptions options;
    options.onlyTrackId = t->id;
    options.includeMidiFile = false;
    options.includeInfoFile = false;
    ProgressJob job ("Exporting track...", [this, folder, options, &log] (ProgressJob& j)
    {
        return StemsIO::exportStems (project, engine, folder, options, log, [&j] (double p)
        {
            j.setProgress (p);
            return ! j.threadShouldExit();
        });
    });
    job.runThread();
    showMessage ("Export", log.joinIntoString ("\n"));
}

//==============================================================================
// Editing

void MainComponent::deleteSelectedRegions()
{
    if (ctx.selectedRegions.empty())
        return;
    project.beginEdit ("Delete Regions");
    for (auto& t : project.tracks)
        t->regions.erase (std::remove_if (t->regions.begin(), t->regions.end(),
                                          [this] (const Region& r) { return ctx.selectedRegions.count (r.id) > 0; }),
                          t->regions.end());
    ctx.selectedRegions.clear();
    project.changed (true);
    ctx.sendChangeMessage();
}

void MainComponent::splitRegionsAt (std::vector<double> beats)
{
    std::vector<juce::String> ids (ctx.selectedRegions.begin(), ctx.selectedRegions.end());
    if (ids.empty())   // nothing selected: split what is under the playhead on the selected track
        if (auto* t = ctx.selectedTrack())
            for (auto& r : t->regions)
                ids.push_back (r.id);

    bool started = false;
    for (const double beat : beats)
    {
        for (auto& id : std::vector<juce::String> (ids))
        {
            Track* t = nullptr;
            auto* r = project.findRegion (id, &t);
            if (r == nullptr || beat <= r->startBeat + 1e-6 || beat >= r->endBeat() - 1e-6)
                continue;
            if (! started)
            {
                project.beginEdit ("Split Regions");
                started = true;
            }
            Region right = project.splitRegion (*r, beat - r->startBeat);
            ids.push_back (right.id);
            if (ctx.selectedRegions.count (id) > 0)
                ctx.selectedRegions.insert (right.id);
            t->regions.push_back (right);   // may move `r`: not used after this
        }
    }
    if (started)
        project.changed (true);
}

void MainComponent::editSelectedRegions (const juce::String& name, std::function<void (Track&, Region&)> fn)
{
    if (ctx.selectedRegions.empty())
        return;
    project.beginEdit (name);
    for (auto& id : ctx.selectedRegions)
    {
        Track* t = nullptr;
        if (auto* r = project.findRegion (id, &t))
            fn (*t, *r);
    }
    project.changed (true);
}

bool MainComponent::selectionRange (double& start, double& end)
{
    start = 1e12;
    end = 0.0;
    for (auto& id : ctx.selectedRegions)
        if (auto* r = project.findRegion (id))
        {
            start = juce::jmin (start, r->startBeat);
            end = juce::jmax (end, r->endBeat());
        }
    return end > start;
}

void MainComponent::setLocators (double start, double end, bool enableCycle)
{
    if (end <= start)
        return;
    project.cycleStartBeat = juce::jmax (0.0, start);
    project.cycleEndBeat = end;
    if (enableCycle)
        project.cycleEnabled = true;
    project.changed (true);
}

void MainComponent::moveTo (double beat)
{
    engine.setPositionBeats (juce::jmax (0.0, beat));
    tracksArea->scrollToShowPlayhead();
}

int MainComponent::markerAt (double beat) const
{
    // The marker the playhead is in: the last one at or before it.
    int found = -1;
    for (int i = 0; i < (int) project.markers.size(); ++i)
        if (project.markers[(size_t) i].beat <= beat + 1e-6)
            found = i;
    return found;
}

void MainComponent::goToMarker (int index, bool setLocatorsToMarker, bool enableCycle)
{
    if (index < 0 || index >= (int) project.markers.size())
        return;
    const double start = project.markers[(size_t) index].beat;
    const double end = index + 1 < (int) project.markers.size() ? project.markers[(size_t) index + 1].beat
                                                                : start + project.beatsPerBar();
    moveTo (start);
    if (setLocatorsToMarker)
        setLocators (start, end, enableCycle);
}

void MainComponent::stepRegionSelection (int direction, bool toggle)
{
    auto* t = ctx.selectedTrack();
    if (t == nullptr || t->regions.empty())
        return;
    std::vector<const Region*> order;
    for (auto& r : t->regions)
        order.push_back (&r);
    std::sort (order.begin(), order.end(), [] (auto* a, auto* b) { return a->startBeat < b->startBeat; });

    // Start from the last selected region on this track, or from the playhead.
    int current = -1;
    for (int i = 0; i < (int) order.size(); ++i)
        if (ctx.selectedRegions.count (order[(size_t) i]->id) > 0)
            current = direction > 0 || current < 0 ? i : current;
    int next;
    if (current < 0)
    {
        const double now = engine.getPositionBeats();
        next = direction > 0 ? 0 : (int) order.size() - 1;
        for (int i = 0; i < (int) order.size(); ++i)
            if (direction > 0 ? order[(size_t) i]->endBeat() > now : order[(size_t) i]->startBeat < now)
            {
                next = i;
                if (direction > 0)
                    break;
            }
    }
    else
        next = juce::jlimit (0, (int) order.size() - 1, current + direction);

    const auto id = order[(size_t) next]->id;
    if (toggle)
    {
        if (ctx.selectedRegions.count (id) > 0) ctx.selectedRegions.erase (id);
        else ctx.selectedRegions.insert (id);
        ctx.sendChangeMessage();
    }
    else
        ctx.selectRegion (id, false);
}

void MainComponent::copySelectedRegions()
{
    clipboard.clear();
    double start = 0.0, end = 0.0;
    if (! selectionRange (start, end))
        return;
    for (int ti = 0; ti < (int) project.tracks.size(); ++ti)
        for (auto& r : project.tracks[(size_t) ti]->regions)
            if (ctx.selectedRegions.count (r.id) > 0)
            {
                Region c = r;
                c.startBeat -= start;
                clipboard.push_back ({ project.tracks[(size_t) ti]->id, ti, c });
            }
}

void MainComponent::pasteRegionsAtPlayhead()
{
    if (clipboard.empty() || project.tracks.empty())
        return;
    // As in Logic: paste at the playhead, onto the selected track (keeping the
    // spacing between tracks of a multi-track copy).
    int firstTrack = (int) project.tracks.size();
    for (auto& c : clipboard)
        firstTrack = juce::jmin (firstTrack, c.trackIndex);
    int targetIndex = project.indexOf (ctx.selectedTrack());
    const double at = engine.getPositionBeats();
    project.beginEdit ("Paste");
    ctx.selectedRegions.clear();
    for (auto& c : clipboard)
    {
        Track* t = nullptr;
        if (targetIndex >= 0)
        {
            const int i = targetIndex + (c.trackIndex - firstTrack);
            if (i < (int) project.tracks.size())
                t = project.tracks[(size_t) i].get();
        }
        if (t == nullptr)
            t = project.findTrack (c.trackId);
        if (t == nullptr || t->type == Track::Type::aux)
            continue;
        if (! Track::regionFits (t->type, c.region.kind))
            continue;   // audio only on audio tracks, MIDI only on instrument tracks, and so on
        Region r = c.region;
        r.id = Project::newId();
        r.startBeat += at;
        t->regions.push_back (r);
        ctx.selectedRegions.insert (r.id);
    }
    project.changed (true);
    ctx.sendChangeMessage();
}

void MainComponent::joinSelectedRegions()
{
    // Join MIDI regions per track into one region (audio regions need a new file, so they are left alone).
    std::map<Track*, std::vector<Region*>> byTrack;
    for (auto& id : ctx.selectedRegions)
    {
        Track* t = nullptr;
        if (auto* r = project.findRegion (id, &t); r != nullptr && r->kind == Region::Kind::midi)
            byTrack[t].push_back (r);
    }
    bool started = false;
    for (auto& [t, regions] : byTrack)
    {
        if (regions.size() < 2)
            continue;
        if (! started)
        {
            project.beginEdit ("Join Regions");
            started = true;
        }
        double s = 1e12, e = 0.0;
        for (auto* r : regions) { s = juce::jmin (s, r->startBeat); e = juce::jmax (e, r->endBeat()); }
        Region joined = *regions.front();
        joined.id = Project::newId();
        joined.startBeat = s;
        joined.lengthBeats = e - s;
        joined.muted = false;
        joined.notes.clear();
        std::set<juce::String> remove;
        for (auto* r : regions)
        {
            for (auto n : r->notes)
            {
                n.startBeat += r->startBeat - s;
                joined.notes.push_back (n);
            }
            remove.insert (r->id);
        }
        std::sort (joined.notes.begin(), joined.notes.end(), [] (auto& a, auto& b) { return a.startBeat < b.startBeat; });
        t->regions.erase (std::remove_if (t->regions.begin(), t->regions.end(),
                                          [&remove] (const Region& r) { return remove.count (r.id) > 0; }),
                          t->regions.end());
        for (auto& id : remove)
            ctx.selectedRegions.erase (id);
        t->regions.push_back (joined);
        ctx.selectedRegions.insert (joined.id);
    }
    if (started)
        project.changed (true);
    else if (! ctx.selectedRegions.empty())
        showMessage ("Join Regions", "Select two or more MIDI regions on the same track to join them.");
}

void MainComponent::duplicateSelectedTrack (bool withContent)
{
    auto* src = ctx.selectedTrack();
    if (src == nullptr || src->type == Track::Type::aux)
        return;
    project.beginEdit (withContent ? "New Track With Duplicate Settings and Content" : "New Track With Duplicate Settings");
    const int index = project.indexOf (src);
    auto& t = project.addTrack (src->type, src->name);
    src = project.tracks[(size_t) index].get();
    t.colour = src->colour;
    t.volumeDb = src->volumeDb;
    t.pan = src->pan;
    t.inputChannel = src->inputChannel;
    t.stereoInput = src->stereoInput;
    t.output = src->output;
    t.inputBus = src->inputBus;
    t.dmxUniverse = src->dmxUniverse;
    t.videoDisplay = src->videoDisplay;
    t.videoOpacity = src->videoOpacity;
    for (int i = 0; i < Track::numSends; ++i)
        t.sends[i] = src->sends[i];
    if (withContent)
        for (auto r : src->regions)
        {
            r.id = Project::newId();
            t.regions.push_back (r);
        }
    t.pushToLive();
    // Logic puts the new track right below the original.
    auto moved = std::move (project.tracks.back());
    project.tracks.pop_back();
    project.tracks.insert (project.tracks.begin() + index + 1, std::move (moved));
    auto* created = project.tracks[(size_t) index + 1].get();
    project.changed (true);
    ctx.selectTrack (created);
}

void MainComponent::askForText (const juce::String& title, const juce::String& label, const juce::String& initial,
                                std::function<void (const juce::String&)> onOk)
{
    auto* w = new juce::AlertWindow (title, {}, juce::MessageBoxIconType::NoIcon, this);
    w->addTextEditor ("text", initial, label);
    w->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
    w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    if (auto* ed = w->getTextEditor ("text"))
        ed->selectAll();
    w->enterModalState (true, juce::ModalCallbackFunction::create ([w, onOk] (int r)
    {
        if (r == 1)
            onOk (w->getTextEditorContents ("text").trim());
    }), true);
}

void MainComponent::repeatSelection()
{
    if (ctx.selectedRegions.empty())
        return;
    project.beginEdit ("Repeat Regions");
    double s = 1e12, e = 0.0;
    for (auto& id : ctx.selectedRegions)
        if (auto* r = project.findRegion (id))
        {
            s = juce::jmin (s, r->startBeat);
            e = juce::jmax (e, r->endBeat());
        }
    const double shift = e - s;
    std::set<juce::String> copies;
    for (auto& id : std::set<juce::String> (ctx.selectedRegions))
    {
        Track* t = nullptr;
        if (auto* r = project.findRegion (id, &t))
        {
            Region c = *r;
            c.id = Project::newId();
            c.startBeat += shift;
            t->regions.push_back (c);
            copies.insert (c.id);
        }
    }
    ctx.selectedRegions = copies;
    project.changed (true);
    ctx.sendChangeMessage();
}

void MainComponent::addTrack (Track::Type type)
{
    project.beginEdit (type == Track::Type::audio ? "New Audio Track" : type == Track::Type::dmx ? "New DMX Track"
                       : type == Track::Type::video ? "New Video Track" : "New Instrument Track");
    auto& t = project.addTrack (type);
    if (type == Track::Type::audio)
        t.stereoInput = false;
    project.changed (true);
    ctx.selectTrack (&t);
}

void MainComponent::moveBars (int bars)
{
    const double bpb = project.beatsPerBar();
    const double now = engine.getPositionBeats();
    double target = bars > 0 ? (std::floor (now / bpb + 1e-6) + bars) * bpb
                             : (std::ceil (now / bpb - 1e-6) + bars) * bpb;
    engine.setPositionBeats (juce::jmax (0.0, target));
    tracksArea->scrollToShowPlayhead();
}

//==============================================================================
// Demo content used by --demo and --screenshot, so the layout can be checked
// without a real song.

void MainComponent::buildDemoProject()
{
    project.clear();
    project.name = "Demo Song";
    project.bpm = 96.0;
    project.key = "A minor";
    const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("thinkin Demo");
    folder.createDirectory();

    auto makeAudio = [&folder] (const juce::String& name, double seconds, std::function<float (double)> fn)
    {
        auto f = folder.getChildFile (name + ".wav");
        juce::WavAudioFormat wav;
        f.deleteFile();
        auto stream = f.createOutputStream();
        std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (stream.release(), 48000.0, 1, 24, {}, 0));
        juce::AudioBuffer<float> b (1, (int) (seconds * 48000));
        for (int i = 0; i < b.getNumSamples(); ++i)
            b.setSample (0, i, fn (i / 48000.0));
        w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
        return f;
    };
    const double spb = 60.0 / project.bpm;
    juce::Random rnd (7);
    auto drums = makeAudio ("Drums", spb * 32, [spb, &rnd] (double t)
    {
        const double beatPos = std::fmod (t, spb);
        const double half = std::fmod (t, spb * 0.5);
        const float kick = (float) (std::sin (2 * juce::MathConstants<double>::pi * (55 + 90 * std::exp (-beatPos * 30)) * beatPos) * std::exp (-beatPos * 9));
        const float hat = (rnd.nextFloat() * 2 - 1) * (float) std::exp (-half * 60) * 0.3f;
        return kick * 0.8f + hat;
    });
    auto bass = makeAudio ("Bass DI", spb * 16, [spb] (double t)
    {
        const double notes[] = { 55.0, 55.0, 65.41, 49.0 };
        const double f = notes[(int) (t / (spb * 4)) % 4];
        return (float) (std::sin (2 * juce::MathConstants<double>::pi * f * t) * 0.6 * (0.6 + 0.4 * std::exp (-std::fmod (t, spb) * 4)));
    });
    auto vox = makeAudio ("Lead Vox#01", spb * 14, [spb] (double t)
    {
        const double env = std::sin (juce::MathConstants<double>::pi * std::fmod (t, spb * 3.5) / (spb * 3.5));
        return (float) (std::sin (2 * juce::MathConstants<double>::pi * (330 + 6 * std::sin (t * 30)) * t) * env * env * 0.5);
    });

    auto addAudio = [this] (const juce::String& name, const juce::File& f, double start, double len, double offset = 0.0)
    {
        Track* t = project.findTrack (juce::String());
        for (auto& tr : project.tracks)
            if (tr->name == name)
                t = tr.get();
        if (t == nullptr)
            t = &project.addTrack (Track::Type::audio, name);
        Region r;
        r.id = Project::newId();
        r.kind = Region::Kind::audio;
        r.name = f.getFileNameWithoutExtension();
        r.audioFile = f;
        r.startBeat = start;
        r.lengthBeats = len;
        r.sourceOffsetSeconds = offset;
        t->regions.push_back (r);
    };
    addAudio ("Drums", drums, 0, 32);
    addAudio ("Drums", drums, 32, 32);
    addAudio ("Bass", bass, 8, 16);
    addAudio ("Bass", bass, 24, 16);
    addAudio ("Lead Vox", vox, 16, 14);
    project.tracks.back()->regions.back().fadeInSeconds = 0.3;
    project.tracks.back()->regions.back().fadeOutSeconds = 0.8;

    auto& keys = project.addTrack (Track::Type::instrument, "Electric Piano");
    auto& synth = project.addTrack (Track::Type::instrument, "Synth Pad");
    auto chordRegion = [] (double start, std::vector<std::vector<int>> chords, double chordLen, const juce::String& name)
    {
        Region r;
        r.id = Project::newId();
        r.kind = Region::Kind::midi;
        r.name = name;
        r.startBeat = start;
        r.lengthBeats = chordLen * (double) chords.size();
        for (size_t i = 0; i < chords.size(); ++i)
            for (int n : chords[i])
                r.notes.push_back ({ i * chordLen, chordLen * 0.9, n, 0.55f + 0.05f * (float) (n % 5), 1 });
        return r;
    };
    keys.regions.push_back (chordRegion (0, { { 57, 60, 64 }, { 53, 57, 60 }, { 48, 52, 55 }, { 55, 59, 62 } }, 4, "Verse Keys"));
    keys.regions.push_back (chordRegion (32, { { 57, 60, 64, 67 }, { 53, 57, 60, 64 }, { 48, 52, 55, 59 }, { 55, 59, 62, 65 } }, 4, "Chorus Keys"));
    {
        Region arp;
        arp.id = Project::newId();
        arp.kind = Region::Kind::midi;
        arp.name = "Arp";
        arp.startBeat = 16;
        arp.lengthBeats = 16;
        const int pattern[] = { 69, 72, 76, 81, 76, 72 };
        for (int i = 0; i < 64; ++i)
            arp.notes.push_back ({ i * 0.25, 0.2, pattern[i % 6] - (i / 16 == 1 ? 4 : 0), 0.4f + 0.5f * (float) ((i % 4) == 0), 1 });
        synth.regions.push_back (arp);
    }
    {
        // Lights: a wash that fades up over the intro, then a strobe-like chase in the verse.
        auto& lights = project.addTrack (Track::Type::dmx, "Stage Lights");
        Region wash;
        wash.id = Project::newId();
        wash.kind = Region::Kind::dmx;
        wash.name = "Intro Wash";
        wash.startBeat = 0;
        wash.lengthBeats = 16;
        wash.dmxLanes = { { 1, { { 0, 0 }, { 12, 255 }, { 16, 255 } } },
                          { 2, { { 0, 180 } } },
                          { 3, { { 0, 0 }, { 8, 0 }, { 16, 120 } } } };
        lights.regions.push_back (wash);
        Region chase;
        chase.id = Project::newId();
        chase.kind = Region::Kind::dmx;
        chase.name = "Verse Chase";
        chase.startBeat = 16;
        chase.lengthBeats = 16;
        for (int ch = 1; ch <= 4; ++ch)
        {
            DmxLane lane { ch, {} };
            for (int beat = 0; beat < 16; ++beat)
            {
                const bool on = beat % 4 == ch - 1;
                lane.points.push_back ({ (double) beat, on ? 255 : 0 });
                lane.points.push_back ({ beat + 0.9, on ? 255 : 0 });
            }
            chase.dmxLanes.push_back (lane);
        }
        lights.regions.push_back (chase);

        // The DMX piano roll: each key is a look.
        lights.dmxGroups[60] = { "Blue Wash", { { 1, 0 }, { 2, 0 }, { 3, 255 }, { 4, 200 } } };
        lights.dmxGroups[62] = { "Red Wash", { { 1, 255 }, { 2, 40 }, { 4, 200 } } };
        lights.dmxGroups[64] = { "Spot Centre", { { 5, 255 }, { 6, 128 } } };
        lights.dmxGroups[65] = { "Strobe", { { 7, 255 }, { 8, 220 } } };
        lights.dmxGroups[67] = { "Blackout Haze", { { 9, 90 } } };
        Region cues;
        cues.id = Project::newId();
        cues.kind = Region::Kind::dmx;
        cues.name = "Chorus Looks";
        cues.startBeat = 32;
        cues.lengthBeats = 16;
        for (int bar = 0; bar < 4; ++bar)
        {
            cues.notes.push_back ({ bar * 4.0, 4.0, bar % 2 == 0 ? 60 : 62, 1.0f, 1 });
            cues.notes.push_back ({ bar * 4.0 + 2.0, 1.0, 64, 0.7f, 1 });
        }
        cues.notes.push_back ({ 14.0, 0.5, 65, 1.0f, 1 });
        cues.notes.push_back ({ 14.5, 1.5, 67, 0.6f, 1 });
        lights.regions.push_back (cues);
        ctx.dmxRegionId = cues.id;
    }
    project.tracks[1]->volumeDb = -3.5f;
    project.tracks[1]->pan = -0.2f;
    project.tracks[2]->pan = 0.15f;
    keys.volumeDb = -6.0f;
    synth.mute = false;
    project.markers = { { 0, "Intro" }, { 16, "Verse" }, { 32, "Chorus" } };
    project.cycleStartBeat = 16;
    project.cycleEndBeat = 32;
    project.cycleEnabled = true;
    project.changed (true);
    project.clearUndoHistory();
    project.setClean();
    ctx.selectRegion (synth.regions.front().id, false);
    ctx.pianoRollRegionId = synth.regions.front().id;
    engine.setPositionBeats (21.0);
}

void MainComponent::selectFirstMidiRegion()
{
    for (auto& t : project.tracks)
        for (auto& r : t->regions)
            if (r.kind == Region::Kind::midi)
            {
                ctx.selectRegion (r.id, false);
                ctx.pianoRollRegionId = r.id;
                return;
            }
}

void MainComponent::routeDemoToOutputs()
{
    if (project.tracks.size() >= 3)
    {
        project.tracks[1]->output = OutputRoute::device (2, true);    // Output 3-4
        project.tracks[2]->output = OutputRoute::device (4, false);   // Output 5
        project.clickOutput = OutputRoute::device (6, false);         // Output 7
        project.outputStrip (OutputRoute::device (2, true)).volumeDb = -4.5f;
        // Sends: vocal and keys to a reverb bus, drums pre-fader to a monitor bus.
        project.tracks[2]->sends[0] = { 0, -8.0f, false, false };
        project.tracks[0]->sends[0] = { 1, -3.0f, true, false };
        if (project.tracks.size() >= 4)
            project.tracks[3]->sends[0] = { 0, -12.0f, false, false };
        project.ensureAuxForBus (0);
        project.ensureAuxForBus (1);
        project.auxes[0]->name = "Reverb";
        project.auxes[1]->name = "Drum Mon";
        if (auto* t = project.tracks[1].get())
            ctx.selectTrack (t);
        project.changed (true);
    }
}

} // namespace thinkin
