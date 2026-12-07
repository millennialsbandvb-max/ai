#include "DmxEditor.h"
#include "../Dmx/DmxOutput.h"

namespace thinkin
{

//==============================================================================
// The channel lanes: label on the left, the region's time on the right.
class DmxEditor::Lanes : public juce::Component
{
public:
    static constexpr int laneHeight = 56, labelWidth = 86;

    Lanes (DmxEditor& o) : owner (o), ctx (o.ctx) {}

    void update()
    {
        auto* r = owner.region();
        setSize (getWidth(), juce::jmax (laneHeight, (r != nullptr ? (int) r->dmxLanes.size() : 1) * laneHeight));
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (theme::laneA);
        auto* r = owner.region();
        if (r == nullptr)
        {
            g.setColour (theme::textDim);
            g.setFont (theme::font (14.0f));
            g.drawText ("Double-click a DMX region to edit it, or pick a DMX track and use the pencil to make one.",
                        getLocalBounds().withTrimmedLeft (labelWidth), juce::Justification::centred);
            return;
        }
        if (r->dmxLanes.empty())
        {
            g.setColour (theme::textDim);
            g.setFont (theme::font (14.0f));
            g.drawText ("No channels yet: click \"Add Channels...\", or set the faders and store them at the playhead.",
                        getLocalBounds(), juce::Justification::centred);
            return;
        }

        const auto frame = ctx.dmx != nullptr ? ctx.dmx->getLastFrame() : DmxOutput::Frame {};
        const auto& p = ctx.project;
        for (int i = 0; i < (int) r->dmxLanes.size(); ++i)
        {
            const auto& lane = r->dmxLanes[(size_t) i];
            auto row = juce::Rectangle<int> (0, i * laneHeight, getWidth(), laneHeight);
            g.setColour (i % 2 == 0 ? theme::laneA : theme::laneB);
            g.fillRect (row);

            // Label: channel and what is going out right now.
            auto label = row.removeFromLeft (labelWidth);
            g.setColour (theme::panel);
            g.fillRect (label);
            g.setColour (theme::text);
            g.setFont (theme::font (13.0f, true));
            g.drawText ("Ch " + juce::String (lane.channel), label.reduced (8, 6).removeFromTop (18), juce::Justification::centredLeft);
            const int out = frame[(size_t) lane.channel - 1];
            g.setColour (theme::textDim);
            g.setFont (theme::font (11.0f));
            g.drawText ("out " + juce::String (out) + "  (" + juce::String (juce::roundToInt (out / 2.55)) + "%)",
                        label.reduced (8, 6).withTrimmedTop (20).removeFromTop (14), juce::Justification::centredLeft);
            auto meter = label.reduced (8, 0).removeFromBottom (8).withTrimmedBottom (3);
            g.setColour (juce::Colours::black.withAlpha (0.4f));
            g.fillRect (meter);
            g.setColour (owner.laneColour);
            g.fillRect (meter.withWidth (meter.getWidth() * out / 255));

            // Bars and beats of the region.
            auto area = graphArea (i);
            const double bpb = p.beatsPerBar();
            for (double b = std::ceil (r->startBeat / bpb) * bpb - r->startBeat; b <= r->lengthBeats; b += bpb)
            {
                g.setColour (theme::gridBar);
                g.drawVerticalLine (beatToX (b), (float) row.getY(), (float) row.getBottom());
            }
            g.setColour (theme::outline);
            g.drawHorizontalLine (row.getBottom() - 1, 0.0f, (float) getWidth());

            // The curve.
            if (! lane.points.empty())
            {
                juce::Path path;
                path.startNewSubPath ((float) area.getX(), valueToY (area, lane.points.front().value));
                for (auto& pt : lane.points)
                    path.lineTo ((float) beatToX (pt.beat), valueToY (area, pt.value));
                path.lineTo ((float) area.getRight(), valueToY (area, lane.points.back().value));
                juce::Path fill (path);
                fill.lineTo ((float) area.getRight(), (float) area.getBottom());
                fill.lineTo ((float) area.getX(), (float) area.getBottom());
                fill.closeSubPath();
                g.setColour (owner.laneColour.withAlpha (0.18f));
                g.fillPath (fill);
                g.setColour (owner.laneColour.brighter (0.3f));
                g.strokePath (path, juce::PathStrokeType (1.6f));
                for (int k = 0; k < (int) lane.points.size(); ++k)
                {
                    const auto& pt = lane.points[(size_t) k];
                    const bool hot = drag.lane == i && drag.point == k;
                    g.setColour (hot ? juce::Colours::white : owner.laneColour.brighter (0.6f));
                    g.fillRect (juce::Rectangle<float> (7.0f, 7.0f).withCentre ({ (float) beatToX (pt.beat), valueToY (area, pt.value) }));
                }
            }
        }

        const double ph = ctx.engine.getPositionBeats() - r->startBeat;
        if (ph >= 0.0 && ph <= r->lengthBeats)
        {
            g.setColour (theme::playhead);
            g.drawVerticalLine (beatToX (ph), 0.0f, (float) getHeight());
        }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        auto* r = owner.region();
        drag = {};
        if (r == nullptr)
            return;
        const int lane = e.y / laneHeight;
        if (lane < 0 || lane >= (int) r->dmxLanes.size())
            return;

        if (e.x < labelWidth)
        {
            if (e.mods.isPopupMenu())
            {
                const int channel = r->dmxLanes[(size_t) lane].channel;
                juce::PopupMenu m;
                m.addItem ("Remove Channel " + juce::String (channel), [this, channel]
                {
                    if (auto* reg = owner.region())
                    {
                        ctx.project.beginEdit ("Remove DMX Channel");
                        reg->dmxLanes.erase (std::remove_if (reg->dmxLanes.begin(), reg->dmxLanes.end(),
                                                             [channel] (const DmxLane& l) { return l.channel == channel; }),
                                             reg->dmxLanes.end());
                        ctx.project.changed (true);
                    }
                });
                m.showMenuAsync ({});
            }
            return;
        }

        auto& points = r->dmxLanes[(size_t) lane].points;
        const int hit = hitPoint (lane, e.getPosition());
        if (hit >= 0 && (e.mods.isAltDown() || e.mods.isPopupMenu()))
        {
            ctx.project.beginEdit ("Delete DMX Point");
            points.erase (points.begin() + hit);
            ctx.project.changed (true);
            return;
        }
        if (e.mods.isPopupMenu())
            return;

        ctx.project.beginEdit (hit >= 0 ? "Move DMX Point" : "Add DMX Point");
        drag.lane = lane;
        if (hit >= 0)
            drag.point = hit;
        else
        {
            DmxPoint pt { snapBeat (xToBeat (e.x), e.mods), yToValue (graphArea (lane), e.y) };
            auto it = std::upper_bound (points.begin(), points.end(), pt.beat, [] (double b, const DmxPoint& q) { return b < q.beat; });
            drag.point = (int) (points.insert (it, pt) - points.begin());
            ctx.project.changed (true);
        }
        repaint();
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        auto* r = owner.region();
        if (r == nullptr || drag.lane < 0 || drag.lane >= (int) r->dmxLanes.size())
            return;
        auto& points = r->dmxLanes[(size_t) drag.lane].points;
        if (drag.point < 0 || drag.point >= (int) points.size())
            return;
        auto& pt = points[(size_t) drag.point];
        // Points stay between their neighbours, like Logic's automation.
        const double lo = drag.point > 0 ? points[(size_t) drag.point - 1].beat : 0.0;
        const double hi = drag.point + 1 < (int) points.size() ? points[(size_t) drag.point + 1].beat : r->lengthBeats;
        pt.beat = juce::jlimit (lo, hi, snapBeat (xToBeat (e.x), e.mods));
        pt.value = yToValue (graphArea (drag.lane), e.y);
        ctx.project.changed (true);
    }

    void mouseUp (const juce::MouseEvent&) override { drag = {}; repaint(); }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        auto* r = owner.region();
        if (r == nullptr)
            return;
        const int lane = e.y / laneHeight;
        if (lane < 0 || lane >= (int) r->dmxLanes.size())
            return;
        if (const int hit = hitPoint (lane, e.getPosition()); hit >= 0)
        {
            ctx.project.beginEdit ("Delete DMX Point");
            auto& points = r->dmxLanes[(size_t) lane].points;
            points.erase (points.begin() + hit);
            ctx.project.changed (true);
        }
    }

private:
    juce::Rectangle<int> graphArea (int lane) const
    {
        return { labelWidth + 6, lane * laneHeight + 6, juce::jmax (10, getWidth() - labelWidth - 12), laneHeight - 12 };
    }

    int beatToX (double rel) const
    {
        auto* r = const_cast<DmxEditor&> (owner).region();
        const double len = r != nullptr ? juce::jmax (0.25, r->lengthBeats) : 4.0;
        const auto a = graphArea (0);
        return a.getX() + juce::roundToInt (rel / len * a.getWidth());
    }

    double xToBeat (int x) const
    {
        auto* r = const_cast<DmxEditor&> (owner).region();
        const double len = r != nullptr ? juce::jmax (0.25, r->lengthBeats) : 4.0;
        const auto a = graphArea (0);
        return juce::jlimit (0.0, len, (x - a.getX()) / (double) a.getWidth() * len);
    }

    static float valueToY (juce::Rectangle<int> a, int v) { return a.getBottom() - v / 255.0f * a.getHeight(); }
    static int yToValue (juce::Rectangle<int> a, int y)
    {
        return juce::jlimit (0, 255, juce::roundToInt ((a.getBottom() - y) / (double) a.getHeight() * 255.0));
    }

    double snapBeat (double rel, const juce::ModifierKeys& mods) const
    {
        auto* r = const_cast<DmxEditor&> (owner).region();
        if (r == nullptr || mods.isCtrlDown())
            return rel;
        // Snap to the editor grid (1/16) in project time.
        const double abs = r->startBeat + rel;
        return juce::jlimit (0.0, r->lengthBeats, std::round (abs / 0.25) * 0.25 - r->startBeat);
    }

    int hitPoint (int lane, juce::Point<int> pos) const
    {
        auto* r = const_cast<DmxEditor&> (owner).region();
        if (r == nullptr || lane >= (int) r->dmxLanes.size())
            return -1;
        const auto a = graphArea (lane);
        const auto& points = r->dmxLanes[(size_t) lane].points;
        for (int k = (int) points.size(); --k >= 0;)
        {
            const auto c = juce::Point<float> ((float) beatToX (points[(size_t) k].beat), valueToY (a, points[(size_t) k].value));
            if (c.getDistanceFrom (pos.toFloat()) <= 6.0f)
                return k;
        }
        return -1;
    }

    DmxEditor& owner;
    EditorContext& ctx;
    struct { int lane = -1, point = -1; } drag;
};

//==============================================================================
// One live fader. While it is up the channel follows it, whatever the tracks say.
class DmxEditor::Fader : public juce::Component
{
public:
    Fader (EditorContext& c) : ctx (c)
    {
        slider.setSliderStyle (juce::Slider::LinearBarVertical);
        slider.setRange (0, 255, 1);
        slider.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
        slider.setColour (juce::Slider::trackColourId, juce::Colour (0xffd9a23f));
        slider.onValueChange = [this]
        {
            if (! updating && ctx.dmx != nullptr)
                ctx.dmx->setLive (channel, (int) slider.getValue());
        };
        addAndMakeVisible (slider);
        release.setButtonText ("Ch");
        release.setTooltip ("Click to release this fader (the tracks take over again)");
        release.onClick = [this] { if (ctx.dmx != nullptr) ctx.dmx->setLive (channel, -1); };
        addAndMakeVisible (release);
    }

    void setChannel (int ch) { channel = ch; release.setButtonText (juce::String (ch)); refresh(); }

    void refresh()
    {
        if (ctx.dmx == nullptr)
            return;
        const int liveValue = ctx.dmx->getLive (channel);
        const int out = ctx.dmx->getLastFrame()[(size_t) channel - 1];
        const juce::ScopedValueSetter<bool> s (updating, true);
        if (! slider.isMouseButtonDown())
            slider.setValue (liveValue >= 0 ? liveValue : out, juce::dontSendNotification);
        slider.setColour (juce::Slider::trackColourId, liveValue >= 0 ? juce::Colour (0xffd9a23f) : juce::Colour (0xff6a5a3a));
        release.setColour (juce::TextButton::buttonColourId, liveValue >= 0 ? juce::Colour (0xffd9a23f) : theme::panelLight);
        valueText = juce::String (liveValue >= 0 ? liveValue : out);
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        g.setColour (theme::text);
        g.setFont (theme::font (10.5f));
        g.drawText (valueText, getLocalBounds().removeFromTop (14), juce::Justification::centred);
    }

    void resized() override
    {
        auto r = getLocalBounds();
        r.removeFromTop (14);
        release.setBounds (r.removeFromBottom (20));
        r.removeFromBottom (2);
        slider.setBounds (r.reduced (3, 0));
    }

private:
    EditorContext& ctx;
    juce::Slider slider;
    juce::TextButton release;
    juce::String valueText;
    int channel = 1;
    bool updating = false;
};

//==============================================================================
DmxEditor::DmxEditor (EditorContext& c) : ctx (c)
{
    title.setFont (theme::font (13.0f, true));
    addAndMakeVisible (title);
    for (auto* b : { &addButton, &snapshotButton, &releaseButton, &settingsButton, &pageDown, &pageUp })
    {
        b->setColour (juce::TextButton::buttonColourId, theme::panelLight);
        addAndMakeVisible (*b);
    }
    addButton.onClick = [this] { addChannels(); };
    snapshotButton.onClick = [this] { snapshot(); };
    snapshotButton.setTooltip ("Writes every fader you have moved as a point at the playhead, in this region");
    releaseButton.onClick = [this] { if (ctx.dmx != nullptr) ctx.dmx->releaseAll(); };
    settingsButton.onClick = [this] { if (ctx.showDmxSettings) ctx.showDmxSettings(); };
    pageDown.onClick = [this] { setPage (page - 1); };
    pageUp.onClick = [this] { setPage (page + 1); };
    pageLabel.setJustificationType (juce::Justification::centred);
    pageLabel.setFont (theme::font (11.5f));
    addAndMakeVisible (pageLabel);
    status.setFont (theme::font (11.5f));
    status.setColour (juce::Label::textColourId, theme::textDim);
    status.setJustificationType (juce::Justification::centredRight);
    addAndMakeVisible (status);

    lanes = std::make_unique<Lanes> (*this);
    viewport.setViewedComponent (lanes.get(), false);
    viewport.setScrollBarsShown (true, false);
    addAndMakeVisible (viewport);

    for (int i = 0; i < 16; ++i)
        addAndMakeVisible (faders.add (new Fader (ctx)));
    setPage (0);

    ctx.project.addListener (this);
    ctx.addChangeListener (this);
    startTimerHz (15);
}

DmxEditor::~DmxEditor()
{
    ctx.removeChangeListener (this);
    ctx.project.removeListener (this);
}

Region* DmxEditor::region()
{
    auto* r = ctx.project.findRegion (regionId);
    return r != nullptr && r->kind == Region::Kind::dmx ? r : nullptr;
}

void DmxEditor::showRegion (const juce::String& id)
{
    regionId = id;
    updateToolbar();
    lanes->update();
}

void DmxEditor::projectChanged (bool)
{
    updateToolbar();
    lanes->update();
}

void DmxEditor::changeListenerCallback (juce::ChangeBroadcaster*)
{
    // Follow the selection: a newly selected DMX region opens here.
    Track* owner = nullptr;
    if (auto* r = ctx.firstSelectedRegion (&owner); r != nullptr && r->kind == Region::Kind::dmx && r->id != regionId)
        showRegion (r->id);
}

void DmxEditor::timerCallback()
{
    for (auto* f : faders)
        f->refresh();
    if (ctx.dmx != nullptr)
        status.setText ("DMX: " + ctx.dmx->getStatus(), juce::dontSendNotification);
    lanes->repaint();
}

void DmxEditor::updateToolbar()
{
    Track* owner = nullptr;
    auto* r = ctx.project.findRegion (regionId, &owner);
    if (r != nullptr && owner != nullptr)
        laneColour = owner->colour;
    title.setText (r != nullptr && r->kind == Region::Kind::dmx ? "DMX: " + r->name : juce::String ("DMX Editor"),
                   juce::dontSendNotification);
    addButton.setEnabled (region() != nullptr);
    snapshotButton.setEnabled (region() != nullptr);
}

void DmxEditor::setPage (int p)
{
    page = juce::jlimit (0, DmxOutput::numChannels / 16 - 1, p);
    for (int i = 0; i < faders.size(); ++i)
        faders[i]->setChannel (page * 16 + i + 1);
    pageLabel.setText ("Faders " + juce::String (page * 16 + 1) + "-" + juce::String (page * 16 + 16), juce::dontSendNotification);
}

void DmxEditor::addChannels()
{
    auto* w = new juce::AlertWindow ("Add DMX Channels", "Channels to add, for example \"1-6, 10\"", juce::MessageBoxIconType::NoIcon, this);
    w->addTextEditor ("ch", "1-4");
    w->addButton ("Add", 1, juce::KeyPress (juce::KeyPress::returnKey));
    w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    w->enterModalState (true, juce::ModalCallbackFunction::create ([this, w] (int result)
    {
        auto* r = region();
        if (result != 1 || r == nullptr)
            return;
        std::vector<int> wanted;
        for (auto part : juce::StringArray::fromTokens (w->getTextEditorContents ("ch"), ",; ", ""))
        {
            if (part.isEmpty()) continue;
            const int a = part.upToFirstOccurrenceOf ("-", false, false).getIntValue();
            const int b = part.contains ("-") ? part.fromFirstOccurrenceOf ("-", false, false).getIntValue() : a;
            for (int ch = juce::jmax (1, juce::jmin (a, b)); ch <= juce::jmin (512, juce::jmax (a, b)); ++ch)
                wanted.push_back (ch);
        }
        if (wanted.empty())
            return;
        ctx.project.beginEdit ("Add DMX Channels");
        for (int ch : wanted)
            if (r->findLane (ch) == nullptr)
                r->dmxLanes.push_back ({ ch, { { 0.0, 0 } } });
        std::sort (r->dmxLanes.begin(), r->dmxLanes.end(), [] (auto& x, auto& y) { return x.channel < y.channel; });
        ctx.project.changed (true);
    }), true);
}

void DmxEditor::snapshot()
{
    auto* r = region();
    if (r == nullptr || ctx.dmx == nullptr)
        return;
    const double rel = ctx.engine.getPositionBeats() - r->startBeat;
    if (rel < 0.0 || rel > r->lengthBeats)
    {
        if (ctx.showMessage)
            ctx.showMessage ("Move the playhead into the region first: the faders are stored where the playhead is.");
        return;
    }
    if (! ctx.dmx->hasLiveValues())
    {
        if (ctx.showMessage)
            ctx.showMessage ("Move some faders first: only channels you have set by hand are stored.");
        return;
    }
    ctx.project.beginEdit ("Store DMX Faders");
    for (int ch = 1; ch <= DmxOutput::numChannels; ++ch)
    {
        const int v = ctx.dmx->getLive (ch);
        if (v < 0)
            continue;
        auto* lane = r->findLane (ch);
        if (lane == nullptr)
        {
            r->dmxLanes.push_back ({ ch, {} });
            lane = &r->dmxLanes.back();
        }
        auto& pts = lane->points;
        pts.erase (std::remove_if (pts.begin(), pts.end(), [rel] (const DmxPoint& q) { return std::abs (q.beat - rel) < 1e-6; }), pts.end());
        auto it = std::upper_bound (pts.begin(), pts.end(), rel, [] (double b, const DmxPoint& q) { return b < q.beat; });
        pts.insert (it, { rel, v });
    }
    std::sort (r->dmxLanes.begin(), r->dmxLanes.end(), [] (auto& x, auto& y) { return x.channel < y.channel; });
    ctx.project.changed (true);
    ctx.dmx->releaseAll();   // the region now holds the look
}

void DmxEditor::paint (juce::Graphics& g)
{
    g.fillAll (theme::panel);
    g.setColour (theme::outline);
    g.drawHorizontalLine (31, 0.0f, (float) getWidth());
}

void DmxEditor::resized()
{
    auto r = getLocalBounds();
    auto bar = r.removeFromTop (32).reduced (6, 4);
    title.setBounds (bar.removeFromLeft (220));
    addButton.setBounds (bar.removeFromLeft (120));
    bar.removeFromLeft (6);
    snapshotButton.setBounds (bar.removeFromLeft (180));
    bar.removeFromLeft (6);
    releaseButton.setBounds (bar.removeFromLeft (120));
    bar.removeFromLeft (6);
    settingsButton.setBounds (bar.removeFromLeft (110));
    status.setBounds (bar);

    auto faderArea = r.removeFromRight (16 * 34 + 12).reduced (6, 4);
    auto pageRow = faderArea.removeFromTop (22);
    pageDown.setBounds (pageRow.removeFromLeft (26));
    pageUp.setBounds (pageRow.removeFromRight (26));
    pageLabel.setBounds (pageRow);
    for (auto* f : faders)
        f->setBounds (faderArea.removeFromLeft (34));

    viewport.setBounds (r);
    lanes->setSize (viewport.getMaximumVisibleWidth(), lanes->getHeight());
    lanes->update();
}

} // namespace thinkin
