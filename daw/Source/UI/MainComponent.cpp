#include "MainComponent.h"
#include "CommandIDs.h"
#include "../IO/AafImport.h"
#include "../IO/LogicPackageImport.h"
#include "../IO/MidiIO.h"
#include "../IO/ProjectFile.h"
#include "../IO/StemsIO.h"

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

    ctx.openPianoRoll = [this] { showBottomPane (BottomPane::pianoRoll); };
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
    addKeyListener (commands.getKeyMappings());
    setWantsKeyboardFocus (true);

    setSize (1500, 920);
    startTimerHz (4);
}

MainComponent::~MainComponent()
{
    ctx.closePluginWindows (nullptr);
    pluginHost.getKnownPlugins().removeChangeListener (this);
    engine.getDeviceManager().removeChangeListener (this);
    engine.getSecondDevice().getManager().removeChangeListener (this);
    engine.saveDeviceSetup();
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
    controlBar->setBounds (r.removeFromTop (54));
    inspector->setVisible (inspectorVisible);
    if (inspectorVisible)
        inspector->setBounds (r.removeFromLeft (Inspector::preferredWidth));

    juce::Component* bottomComp = bottom == BottomPane::mixer ? (juce::Component*) mixer.get()
                                : bottom == BottomPane::pianoRoll ? (juce::Component*) pianoRoll.get() : nullptr;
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
    if (mixer) mixer->setVisible (pane == BottomPane::mixer);
    if (pianoRoll)
    {
        pianoRoll->setVisible (pane == BottomPane::pianoRoll);
        if (pane == BottomPane::pianoRoll)
            pianoRoll->showRegion (ctx.pianoRollRegionId);
    }
    resized();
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
    using namespace CommandIDs;
    c.addArray ({ newProject, openProject, saveProject, saveProjectAs, importAudio, importMidi, importAaf,
                  importLogicFolder, importLogicPackage, exportStems, exportMidi, bounceMix, audioSettings,
                  pluginManager, undo, redo, deleteSelection, splitAtPlayhead, selectAll, repeatRegion, muteRegion,
                  newAudioTrack, newInstrumentTrack, deleteTrack, muteTrack, soloTrack, armTrack, play, stop, record,
                  toggleCycle, toggleMetronome, goToStart, previousBar, nextBar, cycleToSelection, toggleInspector,
                  toggleMixer, togglePianoRoll, zoomIn, zoomOut, toolPointer, toolPencil, toolScissors, toolEraser });
}

void MainComponent::getCommandInfo (juce::CommandID id, juce::ApplicationCommandInfo& info)
{
    using namespace CommandIDs;
    const auto cmd = juce::ModifierKeys::commandModifier;
    const auto shift = juce::ModifierKeys::shiftModifier;
    const auto alt = juce::ModifierKeys::altModifier;
    const bool hasRegions = ! ctx.selectedRegions.empty();

    switch (id)
    {
        case newProject:      info.setInfo ("New Project", "", "File", 0); info.addDefaultKeypress ('n', cmd); break;
        case openProject:     info.setInfo ("Open...", "", "File", 0); info.addDefaultKeypress ('o', cmd); break;
        case saveProject:     info.setInfo ("Save", "", "File", 0); info.addDefaultKeypress ('s', cmd); break;
        case saveProjectAs:   info.setInfo ("Save As...", "", "File", 0); info.addDefaultKeypress ('s', cmd | shift); break;
        case importAudio:     info.setInfo ("Audio Files (Stems)...", "", "File", 0); info.addDefaultKeypress ('i', cmd | shift); break;
        case importMidi:      info.setInfo ("MIDI File...", "", "File", 0); break;
        case importAaf:       info.setInfo ("AAF File...", "", "File", AafImport::isAvailable() ? 0 : juce::ApplicationCommandInfo::isDisabled); break;
        case importLogicFolder: info.setInfo ("Logic Export Folder (stems + MIDI)...", "", "File", 0); break;
        case importLogicPackage: info.setInfo ("Logic Project Package (.logicx, experimental)...", "", "File", 0); break;
        case exportStems:     info.setInfo ("All Tracks as Audio Files (for Logic)...", "", "File", 0); info.addDefaultKeypress ('e', cmd | shift); break;
        case exportMidi:      info.setInfo ("MIDI File...", "", "File", 0); break;
        case bounceMix:       info.setInfo ("Bounce Project...", "", "File", 0); info.addDefaultKeypress ('b', cmd); break;
        case audioSettings:   info.setInfo ("Audio and MIDI Settings...", "", "Settings", 0); info.addDefaultKeypress (',', cmd); break;
        case pluginManager:   info.setInfo ("Plug-in Manager (scan VST3)...", "", "Settings", 0); break;

        case undo:
            info.setInfo (project.canUndo() ? "Undo " + project.undoDescription() : juce::String ("Undo"), "", "Edit",
                          project.canUndo() ? 0 : juce::ApplicationCommandInfo::isDisabled);
            info.addDefaultKeypress ('z', cmd);
            break;
        case redo:
            info.setInfo ("Redo", "", "Edit", project.canRedo() ? 0 : juce::ApplicationCommandInfo::isDisabled);
            info.addDefaultKeypress ('z', cmd | shift);
            info.addDefaultKeypress ('y', cmd);
            break;
        case deleteSelection:
            info.setInfo ("Delete", "", "Edit", hasRegions ? 0 : juce::ApplicationCommandInfo::isDisabled);
            info.addDefaultKeypress (juce::KeyPress::deleteKey, 0);
            info.addDefaultKeypress (juce::KeyPress::backspaceKey, 0);
            break;
        case splitAtPlayhead: info.setInfo ("Split Regions at Playhead", "", "Edit", 0); info.addDefaultKeypress ('t', cmd); break;
        case selectAll:       info.setInfo ("Select All", "", "Edit", 0); info.addDefaultKeypress ('a', cmd); break;
        case repeatRegion:    info.setInfo ("Repeat Regions", "", "Edit", hasRegions ? 0 : juce::ApplicationCommandInfo::isDisabled); info.addDefaultKeypress ('r', cmd); break;
        case muteRegion:      info.setInfo ("Mute/Unmute Regions", "", "Edit", hasRegions ? 0 : juce::ApplicationCommandInfo::isDisabled); info.addDefaultKeypress ('m', cmd); break;

        case newAudioTrack:      info.setInfo ("New Audio Track", "", "Track", 0); info.addDefaultKeypress ('a', cmd | alt); break;
        case newInstrumentTrack: info.setInfo ("New Software Instrument Track", "", "Track", 0); info.addDefaultKeypress ('s', cmd | alt); break;
        case deleteTrack:        info.setInfo ("Delete Track", "", "Track", ctx.selectedTrack() != nullptr ? 0 : juce::ApplicationCommandInfo::isDisabled); info.addDefaultKeypress (juce::KeyPress::deleteKey, cmd); break;
        case muteTrack:          info.setInfo ("Mute Track", "", "Track", 0); info.addDefaultKeypress ('m', 0); break;
        case soloTrack:          info.setInfo ("Solo Track", "", "Track", 0); info.addDefaultKeypress ('s', 0); break;
        case armTrack:           info.setInfo ("Record Enable Track", "", "Track", 0); info.addDefaultKeypress ('r', alt); break;

        case play:   info.setInfo ("Play/Stop", "", "Transport", 0); info.addDefaultKeypress (juce::KeyPress::spaceKey, 0); break;
        case stop:   info.setInfo ("Stop", "", "Transport", 0); info.addDefaultKeypress (juce::KeyPress::numberPad0, 0); break;
        case record: info.setInfo ("Record", "", "Transport", 0); info.addDefaultKeypress ('r', 0); break;
        case toggleCycle:     info.setInfo ("Cycle", "", "Transport", project.cycleEnabled ? juce::ApplicationCommandInfo::isTicked : 0); info.addDefaultKeypress ('c', 0); break;
        case toggleMetronome: info.setInfo ("Metronome", "", "Transport", engine.isMetronomeOn() ? juce::ApplicationCommandInfo::isTicked : 0); info.addDefaultKeypress ('k', 0); break;
        case goToStart:       info.setInfo ("Go to Beginning", "", "Transport", 0); info.addDefaultKeypress (juce::KeyPress::returnKey, 0); info.addDefaultKeypress (juce::KeyPress::homeKey, 0); break;
        case previousBar:     info.setInfo ("Rewind One Bar", "", "Transport", 0); info.addDefaultKeypress (',', 0); break;
        case nextBar:         info.setInfo ("Forward One Bar", "", "Transport", 0); info.addDefaultKeypress ('.', 0); break;
        case cycleToSelection: info.setInfo ("Set Cycle to Selected Regions", "", "Transport", hasRegions ? 0 : juce::ApplicationCommandInfo::isDisabled); info.addDefaultKeypress ('u', cmd); break;

        case toggleInspector: info.setInfo ("Inspector", "", "View", inspectorVisible ? juce::ApplicationCommandInfo::isTicked : 0); info.addDefaultKeypress ('i', 0); break;
        case toggleMixer:     info.setInfo ("Mixer", "", "View", bottom == BottomPane::mixer ? juce::ApplicationCommandInfo::isTicked : 0); info.addDefaultKeypress ('x', 0); break;
        case togglePianoRoll: info.setInfo ("Piano Roll", "", "View", bottom == BottomPane::pianoRoll ? juce::ApplicationCommandInfo::isTicked : 0); info.addDefaultKeypress ('p', 0); break;
        case zoomIn:  info.setInfo ("Zoom In", "", "View", 0); info.addDefaultKeypress (juce::KeyPress::rightKey, cmd); break;
        case zoomOut: info.setInfo ("Zoom Out", "", "View", 0); info.addDefaultKeypress (juce::KeyPress::leftKey, cmd); break;

        case toolPointer:  info.setInfo ("Pointer Tool", "", "Tools", ctx.tool == EditorContext::Tool::pointer ? juce::ApplicationCommandInfo::isTicked : 0); info.addDefaultKeypress (juce::KeyPress::escapeKey, 0); break;
        case toolPencil:   info.setInfo ("Pencil Tool", "", "Tools", ctx.tool == EditorContext::Tool::pencil ? juce::ApplicationCommandInfo::isTicked : 0); break;
        case toolScissors: info.setInfo ("Scissors Tool", "", "Tools", ctx.tool == EditorContext::Tool::scissors ? juce::ApplicationCommandInfo::isTicked : 0); break;
        case toolEraser:   info.setInfo ("Eraser Tool", "", "Tools", ctx.tool == EditorContext::Tool::eraser ? juce::ApplicationCommandInfo::isTicked : 0); break;
        default: break;
    }
}

bool MainComponent::perform (const InvocationInfo& info)
{
    using namespace CommandIDs;
    switch (info.commandID)
    {
        case newProject:     createNewProject(); break;
        case openProject:    chooseAndOpen(); break;
        case saveProject:    saveDocument (false); break;
        case saveProjectAs:  saveDocument (true); break;
        case importAudio: case importMidi: case importAaf: case importLogicFolder: case importLogicPackage:
            chooseAndImport (info.commandID);
            break;
        case exportStems:    doExportStems(); break;
        case exportMidi:     doExportMidi(); break;
        case bounceMix:      doBounceMix(); break;
        case audioSettings:  showAudioSettings(); break;
        case pluginManager:  showPluginManager(); break;

        case undo: if (project.undo()) ctx.clearRegionSelection(); break;
        case redo: if (project.redo()) ctx.clearRegionSelection(); break;
        case deleteSelection: deleteSelectedRegions(); break;
        case splitAtPlayhead: splitRegionsAtPlayhead(); break;
        case selectAll:
            ctx.selectedRegions.clear();
            for (auto& t : project.tracks)
                for (auto& r : t->regions)
                    ctx.selectedRegions.insert (r.id);
            ctx.sendChangeMessage();
            break;
        case repeatRegion: repeatSelection(); break;
        case muteRegion:
        {
            project.beginEdit ("Mute Regions");
            for (auto& id : ctx.selectedRegions)
                if (auto* r = project.findRegion (id))
                    r->muted = ! r->muted;
            project.changed (true);
            break;
        }

        case newAudioTrack:      addTrack (Track::Type::audio); break;
        case newInstrumentTrack: addTrack (Track::Type::instrument); break;
        case deleteTrack:
            if (auto* t = ctx.selectedTrack())
            {
                project.beginEdit ("Delete Track");
                ctx.closeWindowsForTrack (*t);
                project.removeTrack (t->id);
                ctx.selectTrack (nullptr);
                project.changed (true);
            }
            break;
        case muteTrack: case soloTrack: case armTrack:
            if (auto* t = ctx.selectedTrack())
            {
                auto& v = info.commandID == muteTrack ? t->mute : (info.commandID == soloTrack ? t->solo : t->armed);
                v = ! v;
                project.changed (false);
            }
            break;

        case play:   engine.togglePlay(); break;
        case stop:   engine.stop(); break;
        case record:
            if (! engine.isRecording() && engine.getDeviceManager().getCurrentAudioDevice() == nullptr)
                showMessage ("Record", "No audio device is open. Choose one in Settings > Audio and MIDI Settings.");
            engine.toggleRecord();
            break;
        case toggleCycle:     project.cycleEnabled = ! project.cycleEnabled; project.changed (true); break;
        case toggleMetronome: engine.setMetronome (! engine.isMetronomeOn()); break;
        case goToStart:       engine.setPositionBeats (0.0); tracksArea->scrollToShowPlayhead(); break;
        case previousBar:     moveBars (-1); break;
        case nextBar:         moveBars (1); break;
        case cycleToSelection:
        {
            double s = 1e12, e = 0.0;
            for (auto& id : ctx.selectedRegions)
                if (auto* r = project.findRegion (id))
                {
                    s = juce::jmin (s, r->startBeat);
                    e = juce::jmax (e, r->endBeat());
                }
            if (e > s)
            {
                project.cycleStartBeat = s;
                project.cycleEndBeat = e;
                project.cycleEnabled = true;
                project.changed (true);
            }
            break;
        }

        case toggleInspector: showInspector (! inspectorVisible); break;
        case toggleMixer:     showBottomPane (bottom == BottomPane::mixer ? BottomPane::none : BottomPane::mixer); break;
        case togglePianoRoll: showBottomPane (bottom == BottomPane::pianoRoll ? BottomPane::none : BottomPane::pianoRoll); break;
        case zoomIn:  tracksArea->zoom (1.4); break;
        case zoomOut: tracksArea->zoom (1.0 / 1.4); break;

        case toolPointer:  ctx.tool = EditorContext::Tool::pointer; ctx.sendChangeMessage(); break;
        case toolPencil:   ctx.tool = EditorContext::Tool::pencil; ctx.sendChangeMessage(); break;
        case toolScissors: ctx.tool = EditorContext::Tool::scissors; ctx.sendChangeMessage(); break;
        case toolEraser:   ctx.tool = EditorContext::Tool::eraser; ctx.sendChangeMessage(); break;
        default: return false;
    }
    commands.commandStatusChanged();
    return true;
}

//==============================================================================
// Menus

juce::StringArray MainComponent::getMenuBarNames()
{
    return { "File", "Edit", "Track", "Navigate", "Record", "View", "Settings", "Help" };
}

juce::PopupMenu MainComponent::getMenuForIndex (int index, const juce::String&)
{
    using namespace CommandIDs;
    juce::PopupMenu m;
    auto add = [&m, this] (std::initializer_list<int> ids) { for (int id : ids) m.addCommandItem (&commands, id); };
    switch (index)
    {
        case 0:
        {
            add ({ newProject, openProject });
            m.addSeparator();
            add ({ saveProject, saveProjectAs });
            m.addSeparator();
            juce::PopupMenu import, exportMenu;
            for (int id : { importAudio, importMidi, importAaf, importLogicFolder, importLogicPackage })
                import.addCommandItem (&commands, id);
            for (int id : { exportStems, exportMidi })
                exportMenu.addCommandItem (&commands, id);
            m.addSubMenu ("Import", import);
            m.addSubMenu ("Export", exportMenu);
            add ({ bounceMix });
            m.addSeparator();
            m.addCommandItem (&commands, juce::StandardApplicationCommandIDs::quit);
            break;
        }
        case 1:
            add ({ undo, redo });
            m.addSeparator();
            add ({ selectAll, deleteSelection });
            m.addSeparator();
            add ({ splitAtPlayhead, repeatRegion, muteRegion });
            m.addSeparator();
            add ({ toolPointer, toolPencil, toolScissors, toolEraser });
            break;
        case 2: add ({ newAudioTrack, newInstrumentTrack, deleteTrack }); m.addSeparator(); add ({ muteTrack, soloTrack, armTrack }); break;
        case 3: add ({ play, stop, goToStart, previousBar, nextBar }); m.addSeparator(); add ({ toggleCycle, cycleToSelection }); break;
        case 4: add ({ record, toggleMetronome }); break;
        case 5: add ({ toggleInspector, toggleMixer, togglePianoRoll }); m.addSeparator(); add ({ zoomIn, zoomOut }); break;
        case 6: add ({ audioSettings, pluginManager }); break;
        case 7:
            m.addItem ("Moving Projects Between Logic and thinkin", [this] { showTransferHelp(); });
            m.addItem ("Key Commands", [this] { showKeyCommands(); });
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
    const double beat = command == importAudio || command == importMidi ? juce::jmax (0.0, engine.getPositionBeats()) : 0.0;

    if (command == importLogicFolder || command == importLogicPackage)
    {
        juce::FileChooser chooser (command == importLogicFolder ? "Choose the folder Logic exported to"
                                                                : "Choose a .logicx project (copied from the Mac)", docs);
        if (chooser.browseForDirectory())
            importFiles ({ chooser.getResult().getFullPathName() }, 0.0, nullptr);
        return;
    }
    const auto pattern = command == importAudio ? "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.caf"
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
}

void MainComponent::showAudioSettings()
{
    auto* tabs = new juce::TabbedComponent (juce::TabbedButtonBar::TabsAtTop);
    tabs->addTab ("Audio Interface", theme::panel,
                  new juce::AudioDeviceSelectorComponent (engine.getDeviceManager(), 0, 64, 1, 64, true, false, true, false), true);
    tabs->addTab ("Device 2 (Headphones)", theme::panel, new SecondDevicePage (engine.getSecondDevice()), true);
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
    showMessage ("Key Commands (Logic style, Ctrl instead of Cmd)",
        "Space  Play / Stop            R  Record            C  Cycle            K  Metronome\n"
        "Return  Go to beginning     ,  /  .  Back / forward one bar\n"
        "I  Inspector     X  Mixer     P  Piano Roll     Esc  Pointer tool\n"
        "M  Mute track     S  Solo track     Alt+R  Record enable track\n"
        "Ctrl+T  Split at playhead     Ctrl+R  Repeat     Ctrl+M  Mute region     Delete  Delete\n"
        "Ctrl+U  Cycle to selection     Ctrl+Left/Right  Zoom     Ctrl+Wheel  Zoom\n"
        "Ctrl+Alt+A  New audio track     Ctrl+Alt+S  New instrument track     Ctrl+Delete  Delete track\n"
        "Ctrl+Z / Ctrl+Shift+Z  Undo / Redo     Ctrl+S  Save     Ctrl+B  Bounce\n"
        "Shift+Ctrl+E  Export all tracks     Shift+Ctrl+I  Import audio\n\n"
        "Tracks area: drag regions to move (Alt to copy), drag edges to trim, double-click a MIDI\n"
        "region to edit it, double-click an empty instrument lane to create a region.\n"
        "Ruler: click to move the playhead, drag the top strip to set the cycle, double-click to add a marker.");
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

void MainComponent::splitRegionsAtPlayhead()
{
    const double beat = engine.getPositionBeats();
    std::vector<juce::String> ids (ctx.selectedRegions.begin(), ctx.selectedRegions.end());
    if (ids.empty())   // nothing selected: split what is under the playhead on the selected track
        if (auto* t = ctx.selectedTrack())
            for (auto& r : t->regions)
                ids.push_back (r.id);

    bool started = false;
    for (auto& id : ids)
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
        Region right = *r;
        right.id = Project::newId();
        const double cut = beat - r->startBeat;
        right.startBeat = beat;
        right.lengthBeats = r->lengthBeats - cut;
        if (r->kind == Region::Kind::audio)
        {
            right.sourceOffsetSeconds += project.beatsToSeconds (cut);
            right.fadeInSeconds = 0;
            r->fadeOutSeconds = 0;
        }
        else
        {
            std::vector<MidiNote> left, rightNotes;
            for (auto& n : r->notes)
            {
                if (n.startBeat < cut) left.push_back (n);
                else { auto m = n; m.startBeat -= cut; rightNotes.push_back (m); }
            }
            r->notes = left;
            right.notes = rightNotes;
        }
        r->lengthBeats = cut;
        t->regions.push_back (right);
    }
    if (started)
        project.changed (true);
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
    project.beginEdit (type == Track::Type::audio ? "New Audio Track" : "New Instrument Track");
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
