#include "ControlBar.h"
#include "CommandIDs.h"
#include "ChannelStrip.h"
#include "../IO/MidiIO.h"

namespace thinkin
{

// The display in the middle of the control bar: position, tempo, signature, key.
class ControlBar::Lcd : public juce::Component
{
public:
    explicit Lcd (EditorContext& c) : ctx (c) {}

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        g.setColour (theme::lcd);
        g.fillRoundedRectangle (r, 5.0f);
        g.setColour (theme::outline);
        g.drawRoundedRectangle (r.reduced (0.5f), 5.0f, 1.0f);

        auto& p = ctx.project;
        const auto pos = p.formatPosition (ctx.engine.getPositionBeats());
        const auto parts = juce::StringArray::fromTokens (pos, " ", "");
        const auto barBeat = parts.size() >= 2 ? parts[0] + "  " + parts[1] : pos;
        const auto divTick = parts.size() >= 4 ? parts[2] + "  " + parts[3].trim() : juce::String();

        auto cells = getCells();
        drawCell (g, cells[0], barBeat, "BAR      BEAT", 22.0f, theme::lcdText, divTick);
        drawCell (g, cells[1], juce::String (p.bpm, 2), "TEMPO", 20.0f, theme::lcdText, {});
        drawCell (g, cells[2], juce::String (p.timeSigNumerator) + "/" + juce::String (p.timeSigDenominator),
                  "SIGNATURE", 18.0f, theme::lcdText, {});
        drawCell (g, cells[3], shortKey (p.key), "KEY", 18.0f, theme::lcdText, {});

        g.setColour (juce::Colour (0xff2a2a2e));
        for (int i = 1; i < 4; ++i)
            g.drawVerticalLine ((int) cells[i].getX(), r.getY() + 6, r.getBottom() - 6);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        dragStartBpm = ctx.project.bpm;
        const auto cells = getCells();
        auto& p = ctx.project;
        if (cells[2].contains (e.position))
        {
            juce::PopupMenu m;
            const std::pair<int, int> sigs[] = { { 2, 4 }, { 3, 4 }, { 4, 4 }, { 5, 4 }, { 6, 4 }, { 7, 4 },
                                                 { 3, 8 }, { 5, 8 }, { 6, 8 }, { 7, 8 }, { 9, 8 }, { 12, 8 } };
            for (int i = 0; i < (int) std::size (sigs); ++i)
                m.addItem (i + 1, juce::String (sigs[i].first) + "/" + juce::String (sigs[i].second), true,
                           p.timeSigNumerator == sigs[i].first && p.timeSigDenominator == sigs[i].second);
            m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this), [this, sigs] (int result)
            {
                if (result <= 0) return;
                ctx.project.timeSigNumerator = sigs[result - 1].first;
                ctx.project.timeSigDenominator = sigs[result - 1].second;
                ctx.project.changed (true);
            });
        }
        else if (cells[3].contains (e.position))
        {
            juce::PopupMenu major, minor;
            for (int i = -7; i <= 7; ++i)
            {
                major.addItem (100 + i, MidiIO::keyName (i, false), true, p.key == MidiIO::keyName (i, false));
                minor.addItem (200 + i, MidiIO::keyName (i, true), true, p.key == MidiIO::keyName (i, true));
            }
            juce::PopupMenu m;
            m.addSubMenu ("Major", major);
            m.addSubMenu ("Minor", minor);
            m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this), [this] (int result)
            {
                if (result <= 0) return;
                ctx.project.key = MidiIO::keyName (result >= 200 ? result - 200 : result - 100, result >= 200);
                ctx.project.changed (false);
                repaint();
            });
        }
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (! getCells()[1].contains (e.mouseDownPosition))
            return;
        const double step = e.mods.isShiftDown() ? 0.01 : 0.25;
        const double bpm = juce::jlimit (5.0, 990.0, dragStartBpm - e.getDistanceFromDragStartY() * step);
        ctx.project.bpm = std::round (bpm * 100.0) / 100.0;
        repaint();
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        if (getCells()[1].contains (e.mouseDownPosition) && e.mouseWasDraggedSinceMouseDown())
            ctx.project.changed (true);
    }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        const auto cells = getCells();
        const bool tempo = cells[1].contains (e.position);
        const bool position = cells[0].contains (e.position);
        if (! tempo && ! position)
            return;
        auto* w = new juce::AlertWindow (tempo ? "Tempo" : "Go to Position",
                                         tempo ? "Beats per minute:" : "Bar:", juce::MessageBoxIconType::NoIcon);
        w->addTextEditor ("value", tempo ? juce::String (ctx.project.bpm, 2)
                                         : ctx.project.formatPosition (ctx.engine.getPositionBeats()).upToFirstOccurrenceOf (" ", false, false));
        w->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
        w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
        w->enterModalState (true, juce::ModalCallbackFunction::create ([this, w, tempo] (int result)
        {
            if (result != 1) return;
            const double v = w->getTextEditorContents ("value").getDoubleValue();
            if (tempo && v >= 5.0 && v <= 990.0)
            {
                ctx.project.bpm = v;
                ctx.project.changed (true);
            }
            else if (! tempo && v >= 1.0)
                ctx.engine.setPositionBeats ((v - 1.0) * ctx.project.beatsPerBar());
        }), true);
    }

private:
    std::array<juce::Rectangle<float>, 4> getCells() const
    {
        auto r = getLocalBounds().toFloat();
        const float w = r.getWidth();
        std::array<juce::Rectangle<float>, 4> cells;
        cells[0] = r.removeFromLeft (w * 0.38f);
        cells[1] = r.removeFromLeft (w * 0.22f);
        cells[2] = r.removeFromLeft (w * 0.18f);
        cells[3] = r;
        return cells;
    }

    static juce::String shortKey (const juce::String& key)
    {
        return key.replace (" major", " maj").replace (" minor", " min");
    }

    static void drawCell (juce::Graphics& g, juce::Rectangle<float> r, const juce::String& value, const juce::String& label,
                          float size, juce::Colour colour, const juce::String& small)
    {
        auto labelArea = r.removeFromBottom (14.0f);
        g.setColour (theme::textDim);
        g.setFont (theme::font (9.5f, true));
        g.drawText (label, labelArea, juce::Justification::centred);
        g.setColour (colour);
        if (small.isNotEmpty())
        {
            auto smallArea = r.removeFromRight (r.getWidth() * 0.4f);
            g.setFont (theme::font (14.0f));
            g.setColour (theme::textDim);
            g.drawText (small, smallArea.withTrimmedLeft (8), juce::Justification::centredLeft);
            g.setColour (colour);
            g.setFont (theme::font (size, true));
            g.drawText (value, r, juce::Justification::centredRight);
            return;
        }
        g.setFont (theme::font (size, true));
        g.drawText (value, r, juce::Justification::centred);
    }

    EditorContext& ctx;
    double dragStartBpm = 120.0;
};

//==============================================================================
ControlBar::ControlBar (EditorContext& c, juce::ApplicationCommandManager& cm)
    : ctx (c), commands (cm)
{
    auto bind = [this] (juce::Button& b, int command)
    {
        addAndMakeVisible (b);
        b.onClick = [this, command] { commands.invokeDirectly (command, true); };
    };
    bind (inspectorButton, CommandIDs::toggleInspector);
    bind (mixerButton, CommandIDs::toggleMixer);
    bind (pianoButton, CommandIDs::togglePianoRoll);
    bind (startButton, CommandIDs::goToStart);
    bind (rewindButton, CommandIDs::previousBar);
    bind (ffButton, CommandIDs::nextBar);
    bind (stopButton, CommandIDs::stop);
    bind (playButton, CommandIDs::play);
    bind (recordButton, CommandIDs::record);
    bind (cycleButton, CommandIDs::toggleCycle);
    bind (metroButton, CommandIDs::toggleMetronome);
    metroButton.setTooltip ("Metronome (K). Right-click to choose the click's output.");
    metroButton.onRightClick = [this]
    {
        ChannelStrip::showOutputMenu (ctx, metroButton.getScreenBounds(), ctx.project.clickOutput,
                                      [this] (const OutputRoute& r)
        {
            ctx.project.clickOutput = r.kind == OutputRoute::Kind::bus ? OutputRoute::stereoOut() : r;
            ctx.project.changed (true);
        }, Project::numBuses);
    };

    lcd = std::make_unique<Lcd> (ctx);
    addAndMakeVisible (*lcd);

    masterVolume.setSliderStyle (juce::Slider::LinearHorizontal);
    masterVolume.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    masterVolume.setRange (-60.0, 6.0, 0.1);
    masterVolume.setSkewFactorFromMidPoint (-12.0);
    masterVolume.setDoubleClickReturnValue (true, 0.0);
    masterVolume.setTooltip ("Master volume");
    masterVolume.onValueChange = [this]
    {
        ctx.project.masterVolumeDb = (float) masterVolume.getValue();
        ctx.engine.setMasterVolumeDb (ctx.project.masterVolumeDb);
    };
    addAndMakeVisible (masterVolume);

    cpuLabel.setFont (theme::font (11.0f));
    cpuLabel.setColour (juce::Label::textColourId, theme::textDim);
    cpuLabel.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (cpuLabel);

    ctx.project.addListener (this);
    updateFromProject();
    startTimerHz (30);
}

ControlBar::~ControlBar()
{
    ctx.project.removeListener (this);
}

void ControlBar::setViewStates (bool inspector, bool mixer, bool pianoRoll)
{
    inspectorButton.setToggleState (inspector, juce::dontSendNotification);
    mixerButton.setToggleState (mixer, juce::dontSendNotification);
    pianoButton.setToggleState (pianoRoll, juce::dontSendNotification);
}

void ControlBar::updateFromProject()
{
    cycleButton.setToggleState (ctx.project.cycleEnabled, juce::dontSendNotification);
    masterVolume.setValue (ctx.project.masterVolumeDb, juce::dontSendNotification);
    lcd->repaint();
}

void ControlBar::timerCallback()
{
    playButton.setToggleState (ctx.engine.isPlaying(), juce::dontSendNotification);
    recordButton.setToggleState (ctx.engine.isRecording(), juce::dontSendNotification);
    metroButton.setToggleState (ctx.engine.isMetronomeOn(), juce::dontSendNotification);
    cycleButton.setToggleState (ctx.project.cycleEnabled, juce::dontSendNotification);
    lcd->repaint();
    cpuLabel.setText ("CPU " + juce::String (juce::roundToInt (ctx.engine.getCpuUsage() * 100.0)) + "%",
                      juce::dontSendNotification);
}

void ControlBar::paint (juce::Graphics& g)
{
    g.setGradientFill (juce::ColourGradient (theme::controlBar.brighter (0.06f), 0, 0,
                                             theme::controlBar.darker (0.1f), 0, (float) getHeight(), false));
    g.fillAll();
    g.setColour (theme::outline);
    g.drawHorizontalLine (getHeight() - 1, 0, (float) getWidth());

    g.setColour (theme::textDim);
    g.setFont (theme::font (10.0f, true));
    g.drawText ("MASTER", masterVolume.getBounds().translated (0, -12).withHeight (12), juce::Justification::centredLeft);
}

void ControlBar::resized()
{
    auto r = getLocalBounds().reduced (8, 8);
    const int b = r.getHeight();

    auto left = r.removeFromLeft (b * 3 + 8);
    inspectorButton.setBounds (left.removeFromLeft (b));
    left.removeFromLeft (4);
    mixerButton.setBounds (left.removeFromLeft (b));
    left.removeFromLeft (4);
    pianoButton.setBounds (left.removeFromLeft (b));

    auto right = r.removeFromRight (juce::jmin (220, r.getWidth() / 4));
    cpuLabel.setBounds (right.removeFromRight (64));
    masterVolume.setBounds (right.reduced (4, 0).withTrimmedTop (10));

    // Transport and LCD centred in what is left.
    const int transportW = b * 8 + 7 * 3;
    const int lcdW = juce::jmin (430, juce::jmax (300, r.getWidth() - transportW - 40));
    auto centre = r.withSizeKeepingCentre (transportW + 24 + lcdW, b);
    for (auto* button : { &startButton, &rewindButton, &ffButton, &stopButton, &playButton, &recordButton,
                          &cycleButton, &metroButton })
    {
        if (button == &metroButton)
        {
            centre.removeFromLeft (12);
            lcd->setBounds (centre.removeFromLeft (lcdW).expanded (0, 3));
            centre.removeFromLeft (12);
        }
        button->setBounds (centre.removeFromLeft (b));
        centre.removeFromLeft (3);
    }
}

} // namespace thinkin
