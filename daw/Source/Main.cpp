#include "UI/CommandIDs.h"
#include "UI/LookAndFeel.h"
#include "UI/MainComponent.h"
#include "IO/ProjectFile.h"
#include <iostream>

namespace thinkin
{

class MainWindow : public juce::DocumentWindow
{
public:
    MainWindow (juce::ApplicationCommandManager& commands)
        : DocumentWindow ("thinkin", theme::window, DocumentWindow::allButtons)
    {
        setUsingNativeTitleBar (true);
        main = new MainComponent (commands);
        setContentOwned (main, true);
        setResizable (true, false);
        setResizeLimits (1000, 640, 10000, 10000);
       #if JUCE_MAC
        juce::MenuBarModel::setMacMainMenu (main);
       #else
        setMenuBar (main, 24);
       #endif
        main->onTitleChanged = [this] { setName (main->getWindowTitle()); };
        setName (main->getWindowTitle());
        centreWithSize (getWidth(), getHeight());
        setVisible (true);
    }

    ~MainWindow() override
    {
       #if JUCE_MAC
        juce::MenuBarModel::setMacMainMenu (nullptr);
       #else
        setMenuBar (nullptr);
       #endif
    }

    void closeButtonPressed() override { juce::JUCEApplication::getInstance()->systemRequestedQuit(); }

    MainComponent* main = nullptr;
};

// If thinkin crashes, write what it was doing to Documents/thinkin/Crash Log.txt.
static juce::File& crashLogFile()
{
    static juce::File f = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
                              .getChildFile ("thinkin").getChildFile ("Crash Log.txt");
    return f;
}

static void writeCrashLog (void*)
{
    auto& f = crashLogFile();
    f.getParentDirectory().createDirectory();
    auto* thread = juce::Thread::getCurrentThread();
    f.appendText (juce::String ("thinkin ") + JUCE_APPLICATION_VERSION_STRING + " crashed at "
                  + juce::Time::getCurrentTime().toString (true, true)
                  + "\nThread: " + (thread != nullptr ? thread->getThreadName() : juce::String ("main"))
                  + "\n" + juce::SystemStats::getStackBacktrace() + "\n\n");
}

class ThinkinApplication : public juce::JUCEApplication, private juce::Timer
{
public:
    const juce::String getApplicationName() override    { return JUCE_APPLICATION_NAME_STRING; }
    const juce::String getApplicationVersion() override { return JUCE_APPLICATION_VERSION_STRING; }
    bool moreThanOneInstanceAllowed() override          { return false; }

    void initialise (const juce::String& commandLine) override
    {
        crashLogFile();
        juce::SystemStats::setApplicationCrashHandler (writeCrashLog);
        juce::LookAndFeel::setDefaultLookAndFeel (&lookAndFeel);
        commands.registerAllCommandsForTarget (this);
        window = std::make_unique<MainWindow> (commands);

        auto args = juce::StringArray::fromTokens (commandLine, true);
        args.trim();
        for (auto& a : args)
            a = a.unquoted();

        if (args.contains ("--check-keys") || args.contains ("--exercise"))
        {
            // Lists every default key and fails if two commands share one.
            std::map<juce::String, juce::StringArray> byKey;
            auto* km = commands.getKeyMappings();
            for (int i = 0; i < commands.getNumCommands(); ++i)
                if (auto* info = commands.getCommandForIndex (i))
                    for (auto& k : km->getKeyPressesAssignedToCommand (info->commandID))
                        byKey[k.getTextDescription()].add (info->shortName);
            int clashes = 0;
            for (auto& [key, names] : byKey)
            {
                std::cout << key << "  =  " << names.joinIntoString (" | ") << std::endl;
                if (names.size() > 1)
                    ++clashes;
            }
            std::cout << clashes << " clashes" << std::endl;
            if (clashes > 0 || ! args.contains ("--exercise"))
            {
                setApplicationReturnValue (clashes == 0 ? 0 : 1);
                quit();
                return;
            }
        }

        const int shotIndex = args.indexOf ("--screenshot");
        if (args.contains ("--demo") || shotIndex >= 0)
            window->main->buildDemoProject();

        if (shotIndex >= 0)
        {
            screenshotFile = juce::File::getCurrentWorkingDirectory().getChildFile (args[shotIndex + 1]);
            const auto view = args.indexOf ("--view") >= 0 ? args[args.indexOf ("--view") + 1] : juce::String ("arrange");
            if (view == "mixer")      window->main->showBottomPane (MainComponent::BottomPane::mixer);
            if (view == "pianoroll")  window->main->showBottomPane (MainComponent::BottomPane::pianoRoll);
            if (view == "dmx")        window->main->showBottomPane (MainComponent::BottomPane::dmxEditor);
            if (view.startsWith ("mainstage") || view == "perform" || view == "layout")
            {
                window->main->buildDemoConcert();
                window->main->setMainStageMode (true, view == "perform" ? PerformView::Mode::perform
                                                    : view == "layout" ? PerformView::Mode::layout : PerformView::Mode::edit);
            }
            window->setSize (1600, 1000);
            if (args.contains ("--exercise"))
                exerciseCommands();
            for (int i = args.indexOf ("--import"); i >= 0 && i + 1 < args.size(); i = args.indexOf ("--import", false, i + 1))
                window->main->importFiles ({ juce::File::getCurrentWorkingDirectory().getChildFile (args[i + 1]).getFullPathName() },
                                           0.0, nullptr);
            if (args.contains ("--routes"))
                window->main->routeDemoToOutputs();
            startTimer (2500);   // let waveforms load
            return;
        }

        for (auto& a : args)
            if (a.endsWithIgnoreCase (ProjectFile::extension) && juce::File (a).existsAsFile())
                window->main->loadProject (juce::File (a));
    }

    void shutdown() override
    {
        window.reset();
        juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
    }

    void systemRequestedQuit() override
    {
        if (window == nullptr || window->main->confirmDiscardChanges())
            quit();
    }

    void anotherInstanceStarted (const juce::String& commandLine) override
    {
        const juce::File f (commandLine.unquoted().trim());
        if (window != nullptr && f.hasFileExtension (ProjectFile::extension) && window->main->confirmDiscardChanges())
            window->main->loadProject (f);
    }

private:
    // Runs editing commands on the demo song so crashes show up without a person clicking.
    void exerciseCommands()
    {
        using namespace CommandIDs;
        const int sequence[] = { selectAll, splitAtPlayhead, undo, redo, repeatRegion, muteRegion, undo,
                                 cycleToSelection, newAudioTrack, newInstrumentTrack, soloTrack, muteTrack,
                                 armTrack, deleteTrack, undo, toggleMixer, togglePianoRoll, toggleInspector,
                                 toggleInspector, zoomIn, zoomOut, nextBar, previousBar, goToStart, toggleMetronome,
                                 play, stop, stop, toolPencil, toolScissors, toolEraser, toolPointer, selectAll,
                                 deleteSelection, undo, undo, redo,
                                 // Logic key commands
                                 selectNextTrack, selectNextRegion, toggleNextRegion, selectPreviousRegion, selectAll, copyRegions,
                                 nextBar, nextBar, pasteRegions, undo, selectAll, cutRegions, undo, selectInsideLocators,
                                 invertSelection, deselectAll, selectAll, splitAtLocators, joinRegions, quantizeRegions,
                                 nudgeRight, nudgeLeft, transposeUp, transposeOctaveDown, moveRegionToPlayhead, undo,
                                 selectAll, roundedCycleToSelection, moveLocatorsForward, moveLocatorsBackward, doubleCycle,
                                 halveCycle, goToSelectionStart, goToSelectionEnd, goToEndOfLastRegion,
                                 goToLeftLocator, goToRightLocator, createMarker, nextBar, nextBar, nextBar, nextBar,
                                 createMarker, previousMarker, nextMarker, setLocatorsByMarker,
                                 setLocatorsByPreviousMarker, setLocatorsByNextMarker, goToMarker1, goToMarker2,
                                 deleteMarker, soloTrack, clearSolo, clearSolo, clearSolo, muteTrack, muteOffAll,
                                 selectNextTrack, monitorTrack, monitorTrack, duplicateTrack, duplicateTrackWithContent, undo, undo,
                                 toggleSnap, toggleSnap, zoomVerticalIn, zoomVerticalOut, selectNextTrack, trackZoomIn, trackZoomIn,
                                 trackZoomOut, trackZoomReset, trackZoomIn, trackZoomResetAll, zoomToFit, zoomToFit,
                                 zoomToFitLocators, waveformZoomIn, waveformZoomOut, pageRight, pageLeft, pageDown,
                                 pageUp, catchPlayhead, catchPlayhead, pause, pause, stop, fastForward, fastRewind,
                                 openMixer, openPianoRoll, toggleMixer, selectAll, playFromSelection, stop,
                                 deselectAll, selectPreviousTrack, goToStart,
                                 toggleMainStage, newPatch, newPatchSet, mainStageLayout, mainStagePerform, mainStageEdit,
                                 undo, undo, redo, toggleMainStage };
        for (int id : sequence)
        {
            const bool ok = commands.invokeDirectly (id, false);
            std::cout << "command " << commands.getNameOfCommand (id) << (ok ? " ok" : " not handled") << std::endl;
        }
    }

    void timerCallback() override
    {
        stopTimer();
        auto image = window->getContentComponent()->createComponentSnapshot (
            window->getContentComponent()->getLocalBounds(), true, 1.0f);
        screenshotFile.deleteFile();
        juce::FileOutputStream out (screenshotFile);
        juce::PNGImageFormat png;
        png.writeImageToStream (image, out);
        out.flush();
        // Other windows (movie windows, plug-ins) are saved next to it: name-2.png, ...
        int n = 1;
        for (int i = 0; i < juce::TopLevelWindow::getNumTopLevelWindows(); ++i)
            if (auto* w = juce::TopLevelWindow::getTopLevelWindow (i); w != nullptr && w != window.get() && w->isVisible())
            {
                std::cout << "window: " << w->getName() << " " << w->getBounds().toString() << std::endl;
                auto shot = w->createComponentSnapshot (w->getLocalBounds(), true, 1.0f);
                auto f = screenshotFile.getSiblingFile (screenshotFile.getFileNameWithoutExtension() + "-" + juce::String (++n) + ".png");
                f.deleteFile();
                juce::FileOutputStream o2 (f);
                png.writeImageToStream (shot, o2);
            }
        quit();   // screenshot mode never asks to save
    }

    ThinkinLookAndFeel lookAndFeel;
    juce::ApplicationCommandManager commands;
    std::unique_ptr<MainWindow> window;
    juce::File screenshotFile;
};

} // namespace thinkin

START_JUCE_APPLICATION (thinkin::ThinkinApplication)
