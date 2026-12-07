#include "ChannelStrip.h"
#include "../Engine/SynthProcessor.h"

namespace thinkin
{

class ChannelStrip::SlotButton : public juce::Component
{
public:
    SlotButton (ChannelStrip& o, int idx) : owner (o), index (idx) {}

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (1.0f, 0.5f);
        auto* t = owner.track();
        const PluginSlot* slot = nullptr;
        if (t != nullptr)
            slot = index < 0 ? &t->processors->instrument : &t->processors->inserts[index];
        const bool filled = slot != nullptr && ! slot->isEmpty();
        g.setColour (filled ? (slot->bypassed ? juce::Colour (0xff45454b) : juce::Colour (0xff3d6aa8)) : juce::Colour (0xff222225));
        g.fillRoundedRectangle (r, 3.0f);
        g.setColour (theme::outline);
        g.drawRoundedRectangle (r, 3.0f, 1.0f);
        g.setColour (filled ? theme::text : theme::textDim.withAlpha (0.5f));
        g.setFont (theme::font (10.5f, filled));
        g.drawText (filled ? slot->displayName() : juce::String(), r.reduced (4, 0).toNearestInt(),
                    juce::Justification::centred, true);
    }

    void mouseDown (const juce::MouseEvent&) override { owner.showSlotMenu (index, *this); }

    void mouseDoubleClick (const juce::MouseEvent&) override
    {
        if (auto* t = owner.track())
        {
            auto& slot = index < 0 ? t->processors->instrument : t->processors->inserts[index];
            if (slot.processor != nullptr)
                owner.ctx.openPluginWindow (*slot.processor, t->name + ": " + slot.displayName());
        }
    }

private:
    ChannelStrip& owner;
    int index;
};

class ChannelStrip::Meter : public juce::Component
{
public:
    void setLevels (float l, float r)
    {
        const float decay = 0.82f;
        levelL = juce::jmax (l, levelL * decay);
        levelR = juce::jmax (r, levelR * decay);
        holdL = juce::jmax (holdL * 0.995f, levelL);
        holdR = juce::jmax (holdR * 0.995f, levelR);
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        g.setColour (juce::Colour (0xff111113));
        g.fillRoundedRectangle (r, 2.0f);
        auto left = r.removeFromLeft (r.getWidth() * 0.5f).reduced (1.0f);
        auto right = r.reduced (1.0f);
        drawBar (g, left, levelL, holdL);
        drawBar (g, right, levelR, holdR);
    }

private:
    static float toY (float gain)
    {
        const float db = juce::Decibels::gainToDecibels (gain, -60.0f);
        return juce::jlimit (0.0f, 1.0f, (db + 60.0f) / 66.0f);
    }

    static void drawBar (juce::Graphics& g, juce::Rectangle<float> r, float level, float hold)
    {
        const float h = r.getHeight() * toY (level);
        juce::ColourGradient grad (juce::Colour (0xff3fcf5a), 0, r.getBottom(), juce::Colour (0xffe2453f), 0, r.getY(), false);
        grad.addColour (0.75, juce::Colour (0xffd8d23f));
        g.setGradientFill (grad);
        g.fillRect (r.withTop (r.getBottom() - h));
        if (hold > 0.0001f)
        {
            g.setColour (hold >= 1.0f ? theme::record : theme::text.withAlpha (0.7f));
            g.fillRect (r.getX(), r.getBottom() - r.getHeight() * toY (hold), r.getWidth(), 1.5f);
        }
    }

    float levelL = 0, levelR = 0, holdL = 0, holdR = 0;
};

//==============================================================================
ChannelStrip::ChannelStrip (EditorContext& c, const juce::String& id) : ctx (c), trackId (id)
{
    init();
}

ChannelStrip::ChannelStrip (EditorContext& c, const OutputRoute& r) : ctx (c), outputStripMode (true), route (r)
{
    init();
}

void ChannelStrip::init()
{
    auto* t = track();
    if (t != nullptr)
    {
        if (t->type == Track::Type::instrument)
        {
            instrumentSlot = std::make_unique<SlotButton> (*this, -1);
            addAndMakeVisible (*instrumentSlot);
        }
        else
        {
            inputBox.onChange = [this]
            {
                if (auto* tr = track())
                {
                    const int sel = inputBox.getSelectedId() - 1;
                    tr->stereoInput = sel >= 1000;
                    tr->inputChannel = sel % 1000;
                    ctx.project.changed (true);
                }
            };
            addAndMakeVisible (inputBox);
        }
        for (int i = 0; i < TrackProcessors::numInserts; ++i)
            addAndMakeVisible (insertSlots.add (new SlotButton (*this, i)));
    }

    pan.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    pan.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    pan.setRange (-1.0, 1.0, 0.01);
    pan.setDoubleClickReturnValue (true, 0.0);
    pan.setTooltip ("Pan");
    pan.onDragStart = [this] { ctx.project.beginEdit ("Pan"); };
    pan.onValueChange = [this]
    {
        if (auto* os = outStrip())
        {
            os->balance = (float) pan.getValue();
            os->pushToLive();
        }
        else if (auto* tr = track())
        {
            tr->pan = (float) pan.getValue();
            tr->pushToLive();
        }
    };
    pan.onDragEnd = [this] { ctx.project.changed (false); };
    addChildComponent (pan);
    pan.setVisible (isOutputStrip() ? route.stereo : ! isMaster());
    if (isOutputStrip())
        pan.setTooltip ("Balance");

    fader.setSliderStyle (juce::Slider::LinearVertical);
    fader.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    fader.setRange (-96.0, 6.0, 0.1);
    fader.setSkewFactorFromMidPoint (-10.0);
    fader.setDoubleClickReturnValue (true, 0.0);
    fader.onDragStart = [this] { if (track() != nullptr) ctx.project.beginEdit ("Volume"); };
    fader.onValueChange = [this]
    {
        const float db = (float) fader.getValue();
        dbLabel.setText (db <= -95.9f ? "-inf" : juce::String (db, 1), juce::dontSendNotification);
        if (auto* os = outStrip())
        {
            os->volumeDb = db;
            os->pushToLive();
        }
        else if (isMaster())
        {
            ctx.project.masterVolumeDb = db;
            ctx.engine.setMasterVolumeDb (db);
        }
        else if (auto* tr = track())
        {
            tr->volumeDb = db;
            tr->pushToLive();
        }
    };
    fader.onDragEnd = [this] { ctx.project.changed (false); };
    addAndMakeVisible (fader);

    dbLabel.setJustificationType (juce::Justification::centred);
    dbLabel.setFont (theme::font (11.0f, true));
    dbLabel.setColour (juce::Label::backgroundColourId, theme::lcd);
    addAndMakeVisible (dbLabel);

    nameLabel.setJustificationType (juce::Justification::centred);
    nameLabel.setFont (theme::font (11.5f, true));
    addAndMakeVisible (nameLabel);

    auto setup = [this] (juce::TextButton& b, juce::Colour on, const juce::String& tip, std::function<bool& (Track&)> field)
    {
        b.setColour (juce::TextButton::buttonOnColourId, on);
        b.setColour (juce::TextButton::textColourOnId, juce::Colours::black);
        b.setTooltip (tip);
        b.onClick = [this, field]
        {
            if (auto* tr = track())
            {
                auto& v = field (*tr);
                v = ! v;
                ctx.project.changed (false);
            }
        };
        addAndMakeVisible (b);
    };
    if (isOutputStrip())
    {
        muteB.setColour (juce::TextButton::buttonOnColourId, theme::mute);
        muteB.setColour (juce::TextButton::textColourOnId, juce::Colours::black);
        muteB.setTooltip ("Mute");
        muteB.onClick = [this]
        {
            if (auto* os = outStrip())
            {
                os->mute = ! os->mute;
                ctx.project.changed (false);
            }
        };
        addAndMakeVisible (muteB);
    }
    else if (! isMaster())
    {
        setup (muteB, theme::mute, "Mute", [] (Track& tr) -> bool& { return tr.mute; });
        setup (soloB, theme::solo, "Solo", [] (Track& tr) -> bool& { return tr.solo; });
        setup (recB, theme::record, "Record Enable", [] (Track& tr) -> bool& { return tr.armed; });
        if (t != nullptr && t->type == Track::Type::audio)
            setup (inB, theme::monitor, "Input Monitoring", [] (Track& tr) -> bool& { return tr.monitor; });
    }

    meter = std::make_unique<Meter>();
    addAndMakeVisible (*meter);

    refresh();
    startTimerHz (30);
}

ChannelStrip::~ChannelStrip() = default;

void ChannelStrip::updateInputBox()
{
    auto* t = track();
    if (t == nullptr || t->type != Track::Type::audio)
        return;
    inputBox.clear (juce::dontSendNotification);
    juce::StringArray names;
    if (auto* dev = ctx.engine.getDeviceManager().getCurrentAudioDevice())
        names = dev->getInputChannelNames();
    const int count = juce::jmax (2, names.size());
    for (int i = 0; i < count; ++i)
        inputBox.addItem ("Input " + juce::String (i + 1), i + 1);
    for (int i = 0; i + 1 < count; i += 2)
        inputBox.addItem ("Input " + juce::String (i + 1) + "-" + juce::String (i + 2), 1000 + i + 1);
    inputBox.setSelectedId ((t->stereoInput ? 1000 : 0) + t->inputChannel + 1, juce::dontSendNotification);
}

void ChannelStrip::refresh()
{
    if (auto* os = outStrip())
    {
        fader.setValue (os->volumeDb, juce::dontSendNotification);
        pan.setValue (os->balance, juce::dontSendNotification);
        muteB.setToggleState (os->mute, juce::dontSendNotification);
        nameLabel.setText (route.label(), juce::dontSendNotification);
        nameLabel.setColour (juce::Label::backgroundColourId, juce::Colour (0xff4a4a50));
    }
    else if (isMaster())
    {
        fader.setValue (ctx.project.masterVolumeDb, juce::dontSendNotification);
        nameLabel.setText ("Stereo Out", juce::dontSendNotification);
        nameLabel.setColour (juce::Label::backgroundColourId, juce::Colour (0xff4a4a50));
    }
    else if (auto* t = track())
    {
        fader.setValue (t->volumeDb, juce::dontSendNotification);
        pan.setValue (t->pan, juce::dontSendNotification);
        nameLabel.setText (t->name, juce::dontSendNotification);
        nameLabel.setColour (juce::Label::backgroundColourId, t->colour.withAlpha (0.85f));
        nameLabel.setColour (juce::Label::textColourId,
                             t->colour.getPerceivedBrightness() > 0.55f ? juce::Colours::black : juce::Colours::white);
        muteB.setToggleState (t->mute, juce::dontSendNotification);
        soloB.setToggleState (t->solo, juce::dontSendNotification);
        recB.setToggleState (t->armed, juce::dontSendNotification);
        inB.setToggleState (t->monitor, juce::dontSendNotification);
        updateInputBox();
    }
    const float db = (float) fader.getValue();
    dbLabel.setText (db <= -95.9f ? "-inf" : juce::String (db, 1), juce::dontSendNotification);
    if (instrumentSlot) instrumentSlot->repaint();
    for (auto* s : insertSlots) s->repaint();
}

void ChannelStrip::timerCallback()
{
    if (auto* os = outStrip())
    {
        meter->setLevels (os->live->peakL.exchange (0.0f), os->live->peakR.exchange (0.0f));
        return;
    }
    if (isMaster())
    {
        meter->setLevels (ctx.engine.takeMasterPeak (0), ctx.engine.takeMasterPeak (1));
        return;
    }
    if (auto* t = track())
        meter->setLevels (t->live->peakL.exchange (0.0f), t->live->peakR.exchange (0.0f));
}

void ChannelStrip::paint (juce::Graphics& g)
{
    g.fillAll (theme::panel);
    g.setColour (theme::outline);
    g.drawVerticalLine (getWidth() - 1, 0.0f, (float) getHeight());

    g.setColour (theme::textDim);
    g.setFont (theme::font (9.5f, true));
    auto* t = track();
    if (t != nullptr)
    {
        g.drawText (t->type == Track::Type::instrument ? "INSTRUMENT" : "INPUT", 4, 2, getWidth() - 8, 11, juce::Justification::centred);
        g.drawText ("AUDIO FX", 4, fxLabelY, getWidth() - 8, 11, juce::Justification::centred);
    }
    g.drawText ("OUTPUT", 4, outputY, getWidth() - 8, 11, juce::Justification::centred);
    outputBox = juce::Rectangle<int> (5, outputY + 12, getWidth() - 10, 18);
    const bool routable = t != nullptr;
    const auto outText = t != nullptr ? t->output.label() : (isOutputStrip() ? route.label() : juce::String ("Output 1-2"));
    const bool direct = t != nullptr && t->output.kind == OutputRoute::Kind::device;
    g.setColour (direct ? juce::Colour (0xff3a3f58) : juce::Colour (0xff222225));
    g.fillRoundedRectangle (outputBox.toFloat(), 3.0f);
    if (routable)
    {
        g.setColour (theme::outline);
        g.drawRoundedRectangle (outputBox.toFloat().reduced (0.5f), 3.0f, 1.0f);
    }
    g.setColour (t != nullptr && t->output.kind == OutputRoute::Kind::none ? theme::textDim : theme::text);
    g.setFont (theme::font (10.5f));
    g.drawText (outText, outputBox, juce::Justification::centred);

    // Fader scale.
    g.setColour (theme::textDim);
    g.setFont (theme::font (9.0f));
    for (float db : { 6.0f, 0.0f, -6.0f, -12.0f, -24.0f, -48.0f })
    {
        const int y = juce::roundToInt (fader.getPositionOfValue (db)) + fader.getY();
        g.drawText (juce::String ((int) db), fader.getX() - 22, y - 5, 20, 10, juce::Justification::centredRight);
    }
}

void ChannelStrip::resized()
{
    auto r = getLocalBounds().reduced (4, 2);
    // Fixed parts: labels, input/instrument, output, pan, dB, buttons, name. The
    // fader keeps at least 120 px; effect slots get what is left (up to six).
    const int fixed = 12 + 20 + 6 + 34 + 38 + 18 + 4 + 22 + 44 + 4;
    const int slotH = 19;
    const int visibleSlots = juce::jlimit (0, insertSlots.size(), (r.getHeight() - fixed - 14 - 120) / slotH);

    r.removeFromTop (12);
    if (instrumentSlot) instrumentSlot->setBounds (r.removeFromTop (20));
    else if (inputBox.isVisible()) inputBox.setBounds (r.removeFromTop (20));
    else r.removeFromTop (20);

    fxLabelY = -100;
    if (visibleSlots > 0)
    {
        fxLabelY = r.getY() + 2;
        r.removeFromTop (14);
    }
    for (int i = 0; i < insertSlots.size(); ++i)
    {
        insertSlots[i]->setVisible (i < visibleSlots);
        if (i < visibleSlots)
            insertSlots[i]->setBounds (r.removeFromTop (slotH));
    }
    if (isMaster() || isOutputStrip())
        r.removeFromTop (14 + slotH * juce::jlimit (0, TrackProcessors::numInserts, (r.getHeight() - fixed - 14 - 120) / slotH));
    r.removeFromTop (6);
    outputY = r.getY();
    r.removeFromTop (34);

    pan.setBounds (r.removeFromTop (38).withSizeKeepingCentre (38, 38));
    dbLabel.setBounds (r.removeFromTop (18).reduced (10, 1));
    r.removeFromTop (4);

    nameLabel.setBounds (r.removeFromBottom (22).expanded (4, 0).withTrimmedBottom (-2));
    auto buttons = r.removeFromBottom (44);
    auto row1 = buttons.removeFromTop (21);
    auto row2 = buttons.withTrimmedTop (2);
    muteB.setBounds (row1.removeFromLeft (row1.getWidth() / 2).reduced (2, 0));
    soloB.setBounds (row1.reduced (2, 0));
    recB.setBounds (row2.removeFromLeft (row2.getWidth() / 2).reduced (2, 0));
    inB.setBounds (row2.reduced (2, 0));

    r.removeFromBottom (4);
    auto meterArea = r.removeFromRight (14);
    meter->setBounds (meterArea);
    fader.setBounds (r.withTrimmedLeft (22).withTrimmedRight (2));
    repaint();
}

void ChannelStrip::mouseDown (const juce::MouseEvent& e)
{
    auto* t = track();
    if (t == nullptr)
        return;
    ctx.selectTrack (t);
    if (! outputBox.contains (e.getPosition()))
        return;

    juce::Component::SafePointer<ChannelStrip> safe (this);
    showOutputMenu (ctx, localAreaToGlobal (outputBox), t->output, [safe] (const OutputRoute& chosen)
    {
        if (safe == nullptr)
            return;
        if (auto* tr = safe->track(); tr != nullptr && tr->output != chosen)
        {
            safe->ctx.project.beginEdit ("Output");
            tr->output = chosen;
            safe->ctx.project.changed (true);
        }
    });
}

void ChannelStrip::showOutputMenu (EditorContext& ctx, juce::Rectangle<int> screenArea, const OutputRoute& current,
                                   std::function<void (const OutputRoute&)> onChosen)
{
    juce::StringArray names;
    if (auto* dev = ctx.engine.getDeviceManager().getCurrentAudioDevice())
        names = dev->getOutputChannelNames();
    const int count = juce::jlimit (2, 128, names.size());

    std::vector<OutputRoute> routes;
    auto add = [&routes, &current] (juce::PopupMenu& menu, const OutputRoute& r)
    {
        routes.push_back (r);
        menu.addItem ((int) routes.size(), r.label(), true, r == current);
    };

    juce::PopupMenu m;
    add (m, OutputRoute::none());
    add (m, OutputRoute::stereoOut());

    juce::PopupMenu outputs;
    outputs.addSectionHeader ("Mono");
    for (int i = 0; i < count; ++i)
        add (outputs, OutputRoute::device (i, false));
    outputs.addSectionHeader ("Stereo");
    for (int i = 0; i + 1 < count; i += 2)
    {
        if (i == 0)
        {
            // Output 1-2 is where the Stereo Out plays: picking it means Stereo Out.
            routes.push_back (OutputRoute::stereoOut());
            outputs.addItem ((int) routes.size(), "Output 1-2", true, current == OutputRoute::stereoOut());
            continue;
        }
        add (outputs, OutputRoute::device (i, true));
    }
    const bool inOutputs = current.kind == OutputRoute::Kind::device;
    m.addSubMenu ("Output", outputs, true, nullptr, inOutputs);

    m.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (screenArea).withMinimumWidth (140),
                     [routes, onChosen] (int result)
    {
        if (result > 0 && result <= (int) routes.size() && onChosen)
            onChosen (routes[(size_t) result - 1]);
    });
}

void ChannelStrip::showSlotMenu (int slotIndex, juce::Component& target)
{
    auto* t = track();
    if (t == nullptr)
        return;
    ctx.selectTrack (t);
    auto& slot = slotIndex < 0 ? t->processors->instrument : t->processors->inserts[slotIndex];
    const bool wantInstrument = slotIndex < 0;

    juce::PopupMenu m;
    if (! slot.isEmpty())
    {
        m.addItem (1, "Open " + slot.displayName());
        m.addItem (2, "Bypass", true, slot.bypassed);
        m.addItem (3, "Remove");
        m.addSeparator();
    }
    if (wantInstrument)
        m.addItem (10, "thinkin Synth (built-in)");

    const auto types = ctx.engine.getPluginHost().getKnownPlugins().getTypes();
    std::map<juce::String, juce::PopupMenu> byMaker;
    for (int i = 0; i < types.size(); ++i)
        if (types[i].isInstrument == wantInstrument)
            byMaker[types[i].manufacturerName.isNotEmpty() ? types[i].manufacturerName : juce::String ("Other")]
                .addItem (1000 + i, types[i].name);
    if (! byMaker.empty())
    {
        m.addSeparator();
        m.addSectionHeader (wantInstrument ? "VST3 Instruments" : "VST3 Effects");
        for (auto& [maker, sub] : byMaker)
            m.addSubMenu (maker, sub);
    }
    else if (! wantInstrument)
        m.addItem (-1, "No effects found yet", false);
    m.addSeparator();
    m.addItem (20, "Scan for Plug-ins...");

    juce::Component::SafePointer<ChannelStrip> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&target), [safe, slotIndex, types] (int result)
    {
        if (safe == nullptr || result <= 0)
            return;
        auto& self = *safe;
        auto* tr = self.track();
        if (tr == nullptr)
            return;
        auto& s = slotIndex < 0 ? tr->processors->instrument : tr->processors->inserts[slotIndex];
        if (result == 1 && s.processor != nullptr)
            self.ctx.openPluginWindow (*s.processor, tr->name + ": " + s.displayName());
        else if (result == 2)
        {
            self.ctx.engine.setSlotBypassed (*tr, slotIndex, ! s.bypassed);
            self.ctx.project.changed (false);
        }
        else if (result == 3)
        {
            self.ctx.closePluginWindows (s.processor.get());
            self.ctx.engine.setSlotProcessor (*tr, slotIndex, nullptr, {}, {});
            self.ctx.project.changed (false);
        }
        else if (result == 10)
            self.loadIntoSlot (slotIndex, SynthProcessor::builtinId, {});
        else if (result == 20 && self.ctx.scanPlugins)
            self.ctx.scanPlugins();
        else if (result >= 1000 && result - 1000 < types.size())
            self.loadIntoSlot (slotIndex, {}, types[result - 1000]);
        self.refresh();
    });
}

void ChannelStrip::loadIntoSlot (int slotIndex, const juce::String& builtinId, const juce::PluginDescription& desc)
{
    auto* t = track();
    if (t == nullptr)
        return;
    juce::String error;
    auto p = ctx.engine.getPluginHost().create (builtinId, desc, ctx.engine.getSampleRate(), ctx.engine.getBlockSize(), error);
    if (p == nullptr)
    {
        if (ctx.showMessage)
            ctx.showMessage ("Could not load " + (desc.name.isNotEmpty() ? desc.name : builtinId) + ": " + error);
        return;
    }
    auto& slot = slotIndex < 0 ? t->processors->instrument : t->processors->inserts[slotIndex];
    ctx.closePluginWindows (slot.processor.get());
    auto* raw = p.get();
    ctx.engine.setSlotProcessor (*t, slotIndex, std::move (p), builtinId, desc);
    ctx.project.changed (false);
    ctx.openPluginWindow (*raw, t->name + ": " + slot.displayName());
}

} // namespace thinkin
