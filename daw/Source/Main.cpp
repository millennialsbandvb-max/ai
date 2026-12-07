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

class ThinkinApplication : public juce::JUCEApplication, private juce::Timer
{
public:
    const juce::String getApplicationName() override    { return JUCE_APPLICATION_NAME_STRING; }
    const juce::String getApplicationVersion() override { return JUCE_APPLICATION_VERSION_STRING; }
    bool moreThanOneInstanceAllowed() override          { return false; }

    void initialise (const juce::String& commandLine) override
    {
        juce::LookAndFeel::setDefaultLookAndFeel (&lookAndFeel);
        commands.registerAllCommandsForTarget (this);
        window = std::make_unique<MainWindow> (commands);

        auto args = juce::StringArray::fromTokens (commandLine, true);
        args.trim();
        for (auto& a : args)
            a = a.unquoted();

        const int shotIndex = args.indexOf ("--screenshot");
        if (args.contains ("--demo") || shotIndex >= 0)
            window->main->buildDemoProject();

        if (shotIndex >= 0)
        {
            screenshotFile = juce::File::getCurrentWorkingDirectory().getChildFile (args[shotIndex + 1]);
            const auto view = args.indexOf ("--view") >= 0 ? args[args.indexOf ("--view") + 1] : juce::String ("arrange");
            if (view == "mixer")      window->main->showBottomPane (MainComponent::BottomPane::mixer);
            if (view == "pianoroll")  window->main->showBottomPane (MainComponent::BottomPane::pianoRoll);
            window->setSize (1600, 1000);
            if (args.contains ("--exercise"))
                exerciseCommands();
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
                                 deleteSelection, undo, undo, redo };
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
        quit();   // screenshot mode never asks to save
    }

    ThinkinLookAndFeel lookAndFeel;
    juce::ApplicationCommandManager commands;
    std::unique_ptr<MainWindow> window;
    juce::File screenshotFile;
};

} // namespace thinkin

START_JUCE_APPLICATION (thinkin::ThinkinApplication)
