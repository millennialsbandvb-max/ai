#include "PianoRoll.h"
#include "../Dmx/DmxOutput.h"

namespace thinkin
{

static bool isBlackKey (int note)
{
    const int n = note % 12;
    return n == 1 || n == 3 || n == 6 || n == 8 || n == 10;
}

PianoRoll::PianoRoll (EditorContext& c, bool forDmx) : ctx (c), dmxMode (forDmx)
{
    if (dmxMode)
        keyWidth = 150;
    setWantsKeyboardFocus (true);
    title.setFont (theme::font (12.5f, true));
    addAndMakeVisible (title);

    gridBox.addItem ("Grid: 1/4", 1);
    gridBox.addItem ("Grid: 1/8", 2);
    gridBox.addItem ("Grid: 1/16", 3);
    gridBox.addItem ("Grid: 1/32", 4);
    gridBox.addItem ("Grid: 1/8T", 5);
    gridBox.addItem ("Grid: 1/16T", 6);
    gridBox.setSelectedId (3, juce::dontSendNotification);
    gridBox.onChange = [this] { repaint(); };
    addAndMakeVisible (gridBox);

    quantizeButton.setTooltip ("Quantize the selected notes (or all notes) to the grid");
    quantizeButton.onClick = [this]
    {
        auto* r = region();
        if (r == nullptr) return;
        ctx.project.beginEdit ("Quantize Notes");
        const double q = snapLength();
        for (int i = 0; i < (int) r->notes.size(); ++i)
            if (selected.empty() || selected.count (i) > 0)
                r->notes[(size_t) i].startBeat = std::round (r->notes[(size_t) i].startBeat / q) * q;
        ctx.project.changed (true);
    };
    addAndMakeVisible (quantizeButton);

    velocity.setSliderStyle (juce::Slider::LinearBar);
    velocity.setRange (1, 127, 1);
    velocity.setColour (juce::Slider::trackColourId, juce::Colour (0xff3d6aa8));
    velocity.onDragStart = [this] { ctx.project.beginEdit ("Note Velocity"); };
    velocity.onValueChange = [this]
    {
        auto* r = region();
        if (r == nullptr || selected.empty()) return;
        for (int i : selected)
            if (i < (int) r->notes.size())
                r->notes[(size_t) i].velocity = (float) velocity.getValue() / 127.0f;
        ctx.project.changed (true);
    };
    if (dmxMode)
    {
        velocityLabel.setText ("Intensity", juce::dontSendNotification);
        velocity.setTooltip ("How bright the note's group is: 127 = the group's values as stored");
    }
    velocityLabel.setFont (theme::font (11.5f));
    velocityLabel.setColour (juce::Label::textColourId, theme::textDim);
    addAndMakeVisible (velocity);
    addAndMakeVisible (velocityLabel);

    ctx.project.addListener (this);
    ctx.addChangeListener (this);
    showRegion (dmxMode ? ctx.dmxRegionId : ctx.pianoRollRegionId);
    startTimerHz (30);
}

PianoRoll::~PianoRoll()
{
    previewNote (previewing, false);
    ctx.removeChangeListener (this);
    ctx.project.removeListener (this);
}

void PianoRoll::changeListenerCallback (juce::ChangeBroadcaster*)
{
    if (dmxMode)
    {
        if (ctx.selectedRegions.size() == 1)
            if (auto* r = ctx.project.findRegion (*ctx.selectedRegions.begin()); r != nullptr && r->kind == Region::Kind::dmx && r->id != regionId)
                showRegion (r->id);
        return;
    }
    if (ctx.pianoRollRegionId != regionId)
        showRegion (ctx.pianoRollRegionId);
    else if (ctx.selectedRegions.size() == 1)
    {
        // Follow the selection when a different MIDI region is clicked.
        auto* r = ctx.project.findRegion (*ctx.selectedRegions.begin());
        if (r != nullptr && r->kind == Region::Kind::midi && r->id != regionId)
            showRegion (r->id);
    }
}

void PianoRoll::showRegion (const juce::String& id)
{
    regionId = id;
    if (! dmxMode)
        ctx.pianoRollRegionId = id;
    selected.clear();
    if (auto* r = region())
    {
        scrollBeats = juce::jmax (0.0, r->startBeat - 0.5);
        if (dmxMode && grid().getWidth() > 100)
        {
            // Show the whole region, so a song section's looks are all in view.
            pixelsPerBeat = juce::jlimit (10.0, 800.0, (grid().getWidth() - 20) / (r->lengthBeats + 0.5));
            scrollBeats = juce::jmax (0.0, r->startBeat - 0.25);
        }
        if (dmxMode && selectedKey < 0)
            if (auto* t = owner())
                for (auto& [note, g] : t->dmxGroups)
                    if (! g.isEmpty())
                    {
                        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<PianoRoll> (this), n = note]
                                                         { if (safe != nullptr && safe->selectedKey < 0) safe->setSelectedKey (n); });
                        break;
                    }
        if (dmxMode && r->notes.empty())
        {
            // Start at the groups: the highest one that is set up, or C3.
            int hi = 64;
            if (auto* t = owner())
                for (auto& [note, g] : t->dmxGroups)
                    if (! g.isEmpty() || g.name.isNotEmpty())
                        hi = juce::jmax (hi, note + 4);
            scrollNote = juce::jmin (127, hi);
        }
        if (! r->notes.empty())
        {
            int hi = 0;
            for (auto& n : r->notes)
                hi = juce::jmax (hi, n.note);
            scrollNote = juce::jmin (127, hi + 6);
        }
    }
    updateToolbar();
    repaint();
}

Region* PianoRoll::region()
{
    auto* r = ctx.project.findRegion (regionId);
    return r != nullptr && r->kind == (dmxMode ? Region::Kind::dmx : Region::Kind::midi) ? r : nullptr;
}

Track* PianoRoll::owner()
{
    Track* t = nullptr;
    ctx.project.findRegion (regionId, &t);
    return t;
}

void PianoRoll::setSelectedKey (int note)
{
    selectedKey = note;
    repaint (keyboard());
    if (onKeySelected)
        onKeySelected (note);
}

void PianoRoll::updateToolbar()
{
    Track* t = nullptr;
    auto* r = ctx.project.findRegion (regionId, &t);
    const juce::String what = dmxMode ? "  DMX Piano Roll: " : "  Piano Roll: ";
    title.setText (r != nullptr && region() != nullptr ? what + r->name + (t != nullptr ? "  (" + t->name + ")" : juce::String())
                                : what + (dmxMode ? "click a DMX region" : "double-click a MIDI region to edit it"),
                   juce::dontSendNotification);
    const bool hasSelection = r != nullptr && ! selected.empty() && *selected.begin() < (int) r->notes.size();
    velocity.setEnabled (hasSelection);
    velocity.setValue (hasSelection ? juce::roundToInt (r->notes[(size_t) *selected.begin()].velocity * 127.0f) : 100,
                       juce::dontSendNotification);
}

double PianoRoll::snapLength() const
{
    const double values[] = { 1.0, 1.0, 0.5, 0.25, 0.125, 1.0 / 3.0, 1.0 / 6.0 };
    return values[juce::jlimit (1, 6, gridBox.getSelectedId())];
}

juce::Rectangle<int> PianoRoll::grid() const
{
    return getLocalBounds().withTrimmedTop (toolbarHeight + rulerHeight).withTrimmedLeft (keyWidth);
}

juce::Rectangle<int> PianoRoll::keyboard() const
{
    return getLocalBounds().withTrimmedTop (toolbarHeight + rulerHeight).withWidth (keyWidth);
}

int PianoRoll::noteToY (int note) const  { return grid().getY() + (scrollNote - note) * noteHeight; }
int PianoRoll::yToNote (int y) const     { return scrollNote - (int) std::floor ((y - grid().getY()) / (double) noteHeight); }
int PianoRoll::beatToX (double b) const  { return grid().getX() + juce::roundToInt ((b - scrollBeats) * pixelsPerBeat); }
double PianoRoll::xToBeat (int x) const  { return scrollBeats + (x - grid().getX()) / pixelsPerBeat; }

juce::Rectangle<int> PianoRoll::noteBounds (const Region& r, const MidiNote& n) const
{
    const int x0 = beatToX (r.startBeat + n.startBeat);
    const int x1 = beatToX (r.startBeat + n.startBeat + n.lengthBeats);
    return { x0, noteToY (n.note) + 1, juce::jmax (3, x1 - x0), noteHeight - 1 };
}

int PianoRoll::hitNote (juce::Point<int> p) const
{
    auto* r = const_cast<PianoRoll*> (this)->region();
    if (r == nullptr)
        return -1;
    for (int i = (int) r->notes.size(); --i >= 0;)
        if (noteBounds (*r, r->notes[(size_t) i]).contains (p))
            return i;
    return -1;
}

void PianoRoll::previewNote (int note, bool on)
{
    if (note < 0)
        return;
    if (dmxMode)
    {
        // Show the key's group on the lights while it is held.
        if (ctx.dmx == nullptr)
            return;
        std::vector<std::pair<int, int>> values;
        if (auto* t = owner(); t != nullptr && on)
            if (auto g = t->dmxGroups.find (note); g != t->dmxGroups.end())
                values = g->second.values;
        ctx.dmx->setPreview (values);
        return;
    }
    const double now = juce::Time::getMillisecondCounterHiRes() * 0.001;
    auto msg = on ? juce::MidiMessage::noteOn (1, note, 0.8f) : juce::MidiMessage::noteOff (1, note);
    msg.setTimeStamp (now);
    ctx.engine.getMidiCollector().addMessageToQueue (msg);
}

void PianoRoll::paint (juce::Graphics& g)
{
    g.fillAll (theme::window);
    auto bar = getLocalBounds().removeFromTop (toolbarHeight);
    g.setColour (theme::controlBar);
    g.fillRect (bar);
    g.setColour (theme::outline);
    g.drawHorizontalLine (0, 0.0f, (float) getWidth());
    g.drawHorizontalLine (toolbarHeight - 1, 0.0f, (float) getWidth());

    auto gr = grid();
    auto* r = region();
    auto& p = ctx.project;

    // Rows.
    {
        juce::Graphics::ScopedSaveState s (g);
        g.reduceClipRegion (gr);
        for (int note = 127; note >= 0; --note)
        {
            const int y = noteToY (note);
            if (y > gr.getBottom() || y + noteHeight < gr.getY())
                continue;
            g.setColour (isBlackKey (note) ? juce::Colour (0xff222224) : juce::Colour (0xff2b2b2e));
            g.fillRect (gr.getX(), y, gr.getWidth(), noteHeight);
            if (note % 12 == 0)
            {
                g.setColour (theme::gridBar);
                g.drawHorizontalLine (y + noteHeight - 1, (float) gr.getX(), (float) gr.getRight());
            }
        }

        // Region extent.
        if (r != nullptr)
        {
            g.setColour (juce::Colours::white.withAlpha (0.03f));
            g.fillRect (beatToX (r->startBeat), gr.getY(), beatToX (r->endBeat()) - beatToX (r->startBeat), gr.getHeight());
        }

        // Grid.
        const double step = pixelsPerBeat * snapLength() >= 8 ? snapLength() : 1.0;
        const double bpb = p.beatsPerBar();
        for (double b = std::floor (xToBeat (gr.getX()) / step) * step; b <= xToBeat (gr.getRight()); b += step)
        {
            const bool isBar = std::abs (std::fmod (b + 1e-9, bpb)) < 1e-6;
            const bool isBeat = std::abs (std::fmod (b + 1e-9, 1.0)) < 1e-6;
            g.setColour (isBar ? theme::gridBar.brighter (0.2f) : (isBeat ? theme::gridBar : theme::gridBeat));
            g.drawVerticalLine (beatToX (b), (float) gr.getY(), (float) gr.getBottom());
        }

        if (r != nullptr)
        {
            g.setColour (juce::Colours::white.withAlpha (0.35f));
            g.drawVerticalLine (beatToX (r->startBeat), (float) gr.getY(), (float) gr.getBottom());
            g.drawVerticalLine (beatToX (r->endBeat()), (float) gr.getY(), (float) gr.getBottom());

            for (int i = 0; i < (int) r->notes.size(); ++i)
            {
                const auto& n = r->notes[(size_t) i];
                auto nb = noteBounds (*r, n).toFloat();
                // Velocity colours: green (soft) to yellow to red (hard).
                const float v = n.velocity;
                auto colour = v < 0.5f ? juce::Colour (0xff4fbf5a).interpolatedWith (juce::Colour (0xffe6c23f), v * 2.0f)
                                       : juce::Colour (0xffe6c23f).interpolatedWith (juce::Colour (0xffe2453f), (v - 0.5f) * 2.0f);
                if (n.startBeat >= r->lengthBeats)
                    colour = colour.withSaturation (0.1f);
                g.setColour (colour);
                g.fillRoundedRectangle (nb, 2.0f);
                g.setColour (selected.count (i) > 0 ? theme::selection : juce::Colours::black.withAlpha (0.6f));
                g.drawRoundedRectangle (nb.reduced (0.5f), 2.0f, selected.count (i) > 0 ? 1.5f : 1.0f);
            }
        }

        const int px = beatToX (ctx.engine.getPositionBeats());
        g.setColour (theme::playhead);
        g.drawVerticalLine (px, (float) gr.getY(), (float) gr.getBottom());

        if (r == nullptr)
        {
            g.setColour (theme::textDim);
            g.setFont (theme::font (14.0f));
            g.drawText (dmxMode ? "Click a DMX region to draw notes. Each key is a group of faders: pick one on the left and store faders in it."
                                : "Double-click a MIDI region (or an empty instrument track lane) to edit notes here.",
                        gr, juce::Justification::centred);
        }
    }

    // Ruler.
    auto rulerArea = juce::Rectangle<int> (gr.getX(), toolbarHeight, gr.getWidth(), rulerHeight);
    g.setColour (theme::panel);
    g.fillRect (rulerArea.withX (0).withWidth (getWidth()));
    {
        juce::Graphics::ScopedSaveState s (g);
        g.reduceClipRegion (rulerArea);
        g.setFont (theme::font (10.5f, true));
        const double bpb = p.beatsPerBar();
        for (int bar = juce::jmax (0, (int) std::floor (xToBeat (gr.getX()) / bpb)); bar * bpb <= xToBeat (gr.getRight()); ++bar)
        {
            const int x = beatToX (bar * bpb);
            g.setColour (theme::textDim);
            g.drawVerticalLine (x, (float) rulerArea.getY(), (float) rulerArea.getBottom());
            g.setColour (theme::text);
            g.drawText (juce::String (bar + 1), x + 3, rulerArea.getY(), 40, rulerHeight, juce::Justification::centredLeft);
        }
    }

    // Keyboard.
    auto kb = keyboard();
    juce::Graphics::ScopedSaveState s (g);
    g.reduceClipRegion (kb);
    if (dmxMode)
    {
        // A list of groups: a narrow key, then the group's name.
        auto* t = owner();
        const auto colour = t != nullptr ? t->colour : juce::Colour (0xffd9a23f);
        for (int note = 127; note >= 0; --note)
        {
            const int y = noteToY (note);
            if (y > kb.getBottom() || y + noteHeight < kb.getY())
                continue;
            const DmxGroup* grp = nullptr;
            if (t != nullptr)
                if (auto it = t->dmxGroups.find (note); it != t->dmxGroups.end())
                    grp = &it->second;
            const bool used = grp != nullptr && ! grp->isEmpty();
            auto row = juce::Rectangle<int> (kb.getX(), y, kb.getWidth(), noteHeight);
            g.setColour (note == selectedKey ? juce::Colour (0xff3d6fb0)
                         : used ? colour.withAlpha (0.35f) : (isBlackKey (note) ? juce::Colour (0xff222224) : juce::Colour (0xff2e2e31)));
            g.fillRect (row);
            auto key = row.removeFromLeft (14);
            g.setColour (note == previewing ? juce::Colour (0xff7fb2ec) : (isBlackKey (note) ? juce::Colour (0xff1a1a1a) : juce::Colour (0xffe8e8ea)));
            g.fillRect (key.reduced (0, 1));
            g.setColour (juce::Colour (0xff18181a));
            g.drawHorizontalLine (y + noteHeight - 1, (float) kb.getX(), (float) kb.getRight());
            g.setFont (theme::font (9.5f, used));
            g.setColour (used || note == selectedKey ? theme::text : theme::textDim);
            juce::String text = juce::MidiMessage::getMidiNoteName (note, true, true, 3);
            if (grp != nullptr && grp->name.isNotEmpty())
                text << "  " << grp->name;
            else if (used)
                text << "  (" << (int) grp->values.size() << " ch)";
            g.drawText (text, row.reduced (4, 0), juce::Justification::centredLeft);
        }
        return;
    }
    for (int note = 127; note >= 0; --note)
    {
        const int y = noteToY (note);
        if (y > kb.getBottom() || y + noteHeight < kb.getY())
            continue;
        const bool black = isBlackKey (note);
        g.setColour (note == previewing ? juce::Colour (0xff7fb2ec) : (black ? juce::Colour (0xff1a1a1a) : juce::Colour (0xffe8e8ea)));
        g.fillRect (kb.getX(), y, black ? kb.getWidth() * 2 / 3 : kb.getWidth(), noteHeight);
        g.setColour (juce::Colour (0xff808084));
        g.drawHorizontalLine (y + noteHeight - 1, (float) kb.getX(), (float) kb.getRight());
        if (note % 12 == 0)
        {
            g.setColour (juce::Colour (0xff303034));
            g.setFont (theme::font (9.5f, true));
            g.drawText ("C" + juce::String (note / 12 - 2), kb.withY (y).withHeight (noteHeight).reduced (3, 0),
                        juce::Justification::centredRight);
        }
    }
}

void PianoRoll::resized()
{
    if (dmxMode && getWidth() > 0 && lastWidth == 0 && region() != nullptr)
    {
        lastWidth = getWidth();
        showRegion (regionId);   // now the width is known: fit the region
    }
    auto bar = getLocalBounds().removeFromTop (toolbarHeight).reduced (4, 4);
    title.setBounds (bar.removeFromLeft (juce::jmin (420, bar.getWidth() / 2)));
    gridBox.setBounds (bar.removeFromLeft (110));
    bar.removeFromLeft (4);
    quantizeButton.setBounds (bar.removeFromLeft (28));
    bar.removeFromLeft (12);
    velocityLabel.setBounds (bar.removeFromLeft (58));
    velocity.setBounds (bar.removeFromLeft (130));
}

void PianoRoll::mouseDown (const juce::MouseEvent& e)
{
    grabKeyboardFocus();
    drag = Drag::none;
    editStarted = false;
    auto* r = region();

    if (keyboard().contains (e.getPosition()))
    {
        if (dmxMode)
            setSelectedKey (juce::jlimit (0, 127, yToNote (e.y)));
        if (dmxMode && e.getNumberOfClicks() > 1)
        {
            if (onKeyDoubleClicked)
                onKeyDoubleClicked (selectedKey);
            return;
        }
        previewing = yToNote (e.y);
        previewNote (previewing, true);
        repaint (keyboard());
        return;
    }
    if (r == nullptr || ! grid().contains (e.getPosition()))
        return;

    const int hit = hitNote (e.getPosition());
    if (hit >= 0)
    {
        if (e.mods.isShiftDown())
        {
            if (selected.count (hit)) selected.erase (hit); else selected.insert (hit);
        }
        else if (selected.count (hit) == 0)
        {
            selected.clear();
            selected.insert (hit);
        }
        const auto nb = noteBounds (*r, r->notes[(size_t) hit]);
        drag = e.x > nb.getRight() - 5 ? Drag::resize : Drag::move;
        dragNote = hit;
        dragOriginal = r->notes;
        grabBeatOffset = xToBeat (e.x) - (r->startBeat + r->notes[(size_t) hit].startBeat);
        previewing = r->notes[(size_t) hit].note;
        previewNote (previewing, true);
        if (dmxMode)
            setSelectedKey (previewing);
        updateToolbar();
    }
    else if (ctx.tool == EditorContext::Tool::pencil)
    {
        mouseDoubleClick (e);
    }
    else
    {
        selected.clear();
    }
    updateToolbar();
    repaint();
}

void PianoRoll::mouseDoubleClick (const juce::MouseEvent& e)
{
    auto* r = region();
    if (r == nullptr || ! grid().contains (e.getPosition()) || hitNote (e.getPosition()) >= 0)
        return;
    const double q = snapLength();
    MidiNote n;
    n.startBeat = juce::jmax (0.0, std::floor ((xToBeat (e.x) - r->startBeat) / q) * q);
    n.lengthBeats = q;
    n.note = juce::jlimit (0, 127, yToNote (e.y));
    n.velocity = dmxMode ? 1.0f : 0.8f;   // DMX: full intensity
    ctx.project.beginEdit ("Add Note");
    r->notes.push_back (n);
    if (n.startBeat + n.lengthBeats > r->lengthBeats)
        r->lengthBeats = std::ceil ((n.startBeat + n.lengthBeats) / ctx.project.beatsPerBar()) * ctx.project.beatsPerBar();
    selected = { (int) r->notes.size() - 1 };
    dragNote = (int) r->notes.size() - 1;
    dragOriginal = r->notes;
    drag = Drag::resize;
    editStarted = true;
    previewing = n.note;
    previewNote (previewing, true);
    if (dmxMode)
        setSelectedKey (n.note);
    ctx.project.changed (true);
}

void PianoRoll::mouseDrag (const juce::MouseEvent& e)
{
    auto* r = region();
    if (r == nullptr || drag == Drag::none || dragNote < 0 || dragNote >= (int) dragOriginal.size())
        return;
    if (! editStarted)
    {
        if (e.getDistanceFromDragStart() < 3)
            return;
        ctx.project.beginEdit (drag == Drag::move ? "Move Notes" : "Note Length");
        editStarted = true;
    }
    const double q = snapLength();
    const auto& clicked = dragOriginal[(size_t) dragNote];
    if (drag == Drag::move)
    {
        const double newStart = std::round ((xToBeat (e.x) - grabBeatOffset - r->startBeat) / q) * q;
        const double dBeat = newStart - clicked.startBeat;
        const int dNote = yToNote (e.y) - clicked.note;
        for (int i : selected)
        {
            if (i >= (int) r->notes.size()) continue;
            auto& n = r->notes[(size_t) i];
            n.startBeat = juce::jmax (0.0, dragOriginal[(size_t) i].startBeat + dBeat);
            n.note = juce::jlimit (0, 127, dragOriginal[(size_t) i].note + dNote);
        }
        if (r->notes[(size_t) dragNote].note != previewing)
        {
            previewNote (previewing, false);
            previewing = r->notes[(size_t) dragNote].note;
            previewNote (previewing, true);
        }
    }
    else
    {
        const double end = std::round ((xToBeat (e.x) - r->startBeat) / q) * q;
        const double newLength = juce::jmax (q * 0.5, end - clicked.startBeat);
        const double delta = newLength - clicked.lengthBeats;
        for (int i : selected)
            if (i < (int) r->notes.size())
                r->notes[(size_t) i].lengthBeats = juce::jmax (q * 0.5, dragOriginal[(size_t) i].lengthBeats + delta);
    }
    ctx.project.changed (true);
}

void PianoRoll::mouseUp (const juce::MouseEvent&)
{
    previewNote (previewing, false);
    previewing = -1;
    drag = Drag::none;
    repaint();
}

void PianoRoll::mouseMove (const juce::MouseEvent& e)
{
    auto cursor = juce::MouseCursor::NormalCursor;
    if (auto* r = region())
    {
        const int hit = hitNote (e.getPosition());
        if (hit >= 0 && e.x > noteBounds (*r, r->notes[(size_t) hit]).getRight() - 5)
            cursor = juce::MouseCursor::LeftRightResizeCursor;
    }
    setMouseCursor (cursor);
}

void PianoRoll::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    if (e.mods.isCommandDown() || e.mods.isCtrlDown())
    {
        const double anchor = xToBeat (e.x);
        pixelsPerBeat = juce::jlimit (10.0, 800.0, pixelsPerBeat * (w.deltaY > 0 ? 1.15 : 1.0 / 1.15));
        scrollBeats = juce::jmax (0.0, anchor - (e.x - grid().getX()) / pixelsPerBeat);
    }
    else if (e.mods.isShiftDown() || std::abs (w.deltaX) > std::abs (w.deltaY))
    {
        const float d = std::abs (w.deltaX) > std::abs (w.deltaY) ? w.deltaX : w.deltaY;
        scrollBeats = juce::jmax (0.0, scrollBeats - d * 200.0 / pixelsPerBeat);
    }
    else
    {
        const int visible = grid().getHeight() / noteHeight;
        scrollNote = juce::jlimit (visible, 127, scrollNote + juce::roundToInt (w.deltaY * 20.0f));
    }
    repaint();
}

void PianoRoll::deleteSelected()
{
    auto* r = region();
    if (r == nullptr || selected.empty())
        return;
    ctx.project.beginEdit ("Delete Notes");
    std::vector<MidiNote> kept;
    for (int i = 0; i < (int) r->notes.size(); ++i)
        if (selected.count (i) == 0)
            kept.push_back (r->notes[(size_t) i]);
    r->notes = kept;
    selected.clear();
    ctx.project.changed (true);
}

bool PianoRoll::keyPressed (const juce::KeyPress& key)
{
    auto* r = region();
    if (r == nullptr)
        return false;
    if (key == juce::KeyPress::deleteKey || key == juce::KeyPress::backspaceKey)
    {
        deleteSelected();
        return true;
    }
    if (key == juce::KeyPress ('a', juce::ModifierKeys::commandModifier, 0))
    {
        selected.clear();
        for (int i = 0; i < (int) r->notes.size(); ++i)
            selected.insert (i);
        repaint();
        return true;
    }
    const bool up = key.isKeyCode (juce::KeyPress::upKey), down = key.isKeyCode (juce::KeyPress::downKey);
    if ((up || down) && ! selected.empty())
    {
        const int step = (key.getModifiers().isShiftDown() ? 12 : 1) * (up ? 1 : -1);
        ctx.project.beginEdit ("Transpose Notes");
        for (int i : selected)
            if (i < (int) r->notes.size())
                r->notes[(size_t) i].note = juce::jlimit (0, 127, r->notes[(size_t) i].note + step);
        ctx.project.changed (true);
        return true;
    }
    return false;
}

} // namespace thinkin
