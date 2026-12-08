#include "TracksArea.h"
#include "CommandIDs.h"
#include "../Video/VideoEngine.h"
#include "../Video/VideoDecoder.h"

namespace thinkin
{

//==============================================================================
// Track header: colour, number, icon, name and the M S R I buttons.
class TracksArea::Header : public juce::Component
{
public:
    Header (EditorContext& c, Track& t, int idx) : ctx (c), trackId (t.id), index (idx)
    {
        name.setText (t.name, juce::dontSendNotification);
        name.setFont (theme::font (13.0f, true));
        name.setEditable (false, true, false);
        name.setInterceptsMouseClicks (false, false);
        name.onTextChange = [this]
        {
            if (auto* tr = track())
            {
                ctx.project.beginEdit ("Rename Track");
                tr->name = name.getText();
                ctx.project.changed (true);
            }
        };
        addAndMakeVisible (name);

        setupButton (muteB, "M", theme::mute, "Mute (M)");
        setupButton (soloB, "S", theme::solo, "Solo (S)");
        setupButton (recB, "R", theme::record, "Record Enable");
        setupButton (inB, "I", theme::monitor, "Input Monitoring");
        inB.setVisible (t.type == Track::Type::audio);
        recB.setVisible (t.type == Track::Type::audio || t.type == Track::Type::instrument);

        muteB.onClick = [this] { toggle ([] (Track& tr) -> bool& { return tr.mute; }); };
        soloB.onClick = [this] { toggle ([] (Track& tr) -> bool& { return tr.solo; }); };
        recB.onClick  = [this] { toggle ([] (Track& tr) -> bool& { return tr.armed; }); };
        inB.onClick   = [this] { toggle ([] (Track& tr) -> bool& { return tr.monitor; }); };
        refresh();
    }

    Track* track() { return ctx.project.findTrack (trackId); }

    void refresh()
    {
        if (auto* t = track())
        {
            name.setText (t->name, juce::dontSendNotification);
            muteB.setToggleState (t->mute, juce::dontSendNotification);
            soloB.setToggleState (t->solo, juce::dontSendNotification);
            recB.setToggleState (t->armed, juce::dontSendNotification);
            inB.setToggleState (t->monitor, juce::dontSendNotification);
        }
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        auto* t = track();
        if (t == nullptr)
            return;
        const bool selected = ctx.selectedTrackId == trackId;
        auto r = getLocalBounds();
        g.setColour (selected ? juce::Colour (0xff3a3a40) : theme::panel);
        g.fillRect (r);
        g.setColour (theme::outline);
        g.drawHorizontalLine (r.getBottom() - 1, 0.0f, (float) r.getRight());
        g.drawVerticalLine (r.getRight() - 1, 0.0f, (float) r.getBottom());

        g.setColour (t->colour);
        g.fillRect (r.removeFromLeft (5));

        g.setColour (theme::textDim);
        g.setFont (theme::font (11.0f));
        g.drawText (juce::String (index + 1), r.removeFromLeft (24), juce::Justification::centred);

        // Track icon.
        auto icon = r.removeFromLeft (34).withSizeKeepingCentre (28, 28).toFloat();
        g.setColour (t->colour.withAlpha (0.25f));
        g.fillRoundedRectangle (icon, 4.0f);
        g.setColour (t->colour.brighter (0.4f));
        if (t->type == Track::Type::audio)
        {
            juce::Path wave;
            wave.startNewSubPath (icon.getX() + 4, icon.getCentreY());
            for (int i = 0; i <= 20; ++i)
                wave.lineTo (icon.getX() + 4 + i * (icon.getWidth() - 8) / 20.0f,
                             icon.getCentreY() + std::sin (i * 1.3f) * (i % 3 + 2) * 2.0f);
            g.strokePath (wave, juce::PathStrokeType (1.4f));
        }
        else if (t->type == Track::Type::dmx)
        {
            // A spotlight with its beam.
            auto c = icon.reduced (5);
            juce::Path beam;
            beam.addTriangle (c.getX() + c.getWidth() * 0.3f, c.getY() + 6, c.getX() + c.getWidth() * 0.7f, c.getY() + 6,
                              c.getCentreX(), c.getY() - 2);
            g.fillRoundedRectangle (c.getX() + c.getWidth() * 0.3f, c.getY() + 2, c.getWidth() * 0.4f, 7.0f, 2.0f);
            juce::Path cone;
            cone.addTriangle (c.getCentreX() - 2, c.getY() + 9, c.getCentreX() + 2, c.getY() + 9, c.getCentreX(), c.getY() + 9);
            cone.startNewSubPath (c.getX() + c.getWidth() * 0.35f, c.getY() + 9);
            cone.lineTo (c.getX(), c.getBottom());
            cone.lineTo (c.getRight(), c.getBottom());
            cone.lineTo (c.getX() + c.getWidth() * 0.65f, c.getY() + 9);
            cone.closeSubPath();
            g.setColour (t->colour.brighter (0.4f).withAlpha (0.45f));
            g.fillPath (cone);
        }
        else if (t->type == Track::Type::video)
        {
            // A film strip.
            auto c = icon.reduced (4, 6);
            g.drawRect (c, 1.2f);
            for (int i = 0; i < 4; ++i)
            {
                const float x = c.getX() + 2 + i * (c.getWidth() - 4) / 4.0f;
                g.fillRect (x, c.getY() + 1.5f, 2.5f, 2.0f);
                g.fillRect (x, c.getBottom() - 3.5f, 2.5f, 2.0f);
            }
            g.drawRect (c.reduced (1.0f, 4.0f), 1.0f);
        }
        else
        {
            auto k = icon.reduced (5, 7);
            g.drawRect (k, 1.0f);
            for (int i = 1; i < 5; ++i)
                g.drawVerticalLine ((int) (k.getX() + k.getWidth() * i / 5.0f), k.getY(), k.getBottom());
            for (int i : { 1, 2, 4 })
                g.fillRect (k.getX() + k.getWidth() * i / 5.0f - 1.5f, k.getY(), 3.0f, k.getHeight() * 0.55f);
        }
    }

    void resized() override
    {
        auto r = getLocalBounds().withTrimmedLeft (5 + 24 + 34 + 4).reduced (2, 4);
        auto buttons = r.removeFromBottom (20);
        name.setBounds (r);
        for (auto* b : { &muteB, &soloB, &recB, &inB })
        {
            b->setBounds (buttons.removeFromLeft (24));
            buttons.removeFromLeft (3);
        }
    }

    // Called while dragging the bottom edge: new height in pixels.
    std::function<void (Track&, int)> onResize;

    bool nearBottomEdge (juce::Point<int> p) const { return p.y >= getHeight() - 4; }

    void mouseMove (const juce::MouseEvent& e) override
    {
        setMouseCursor (nearBottomEdge (e.getPosition()) ? juce::MouseCursor::UpDownResizeCursor
                                                         : juce::MouseCursor::NormalCursor);
    }

    void mouseExit (const juce::MouseEvent&) override { setMouseCursor (juce::MouseCursor::NormalCursor); }

    void mouseDown (const juce::MouseEvent& e) override
    {
        auto* t = track();
        if (t == nullptr)
            return;
        resizing = ! e.mods.isPopupMenu() && nearBottomEdge (e.getPosition());
        startHeight = getHeight();
        if (resizing)
            return;
        ctx.selectTrack (t);
        if (e.mods.isPopupMenu())
            showMenu();
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (! resizing)
            return;
        if (auto* t = track())
            if (onResize)
                onResize (*t, startHeight + e.getDistanceFromDragStartY());
    }

    void mouseUp (const juce::MouseEvent&) override { resizing = false; }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        if (nearBottomEdge (e.getPosition()))
        {
            if (auto* t = track(); t != nullptr && onResize)
                onResize (*t, -1);   // reset to the global height
            return;
        }
        if (name.getBounds().contains (e.getPosition()))
            name.showEditor();
    }

private:
    void setupButton (juce::TextButton& b, const juce::String& text, juce::Colour on, const juce::String& tip)
    {
        b.setButtonText (text);
        b.setTooltip (tip);
        b.setClickingTogglesState (false);
        b.setColour (juce::TextButton::buttonOnColourId, on);
        b.setColour (juce::TextButton::textColourOnId, juce::Colours::black);
        addAndMakeVisible (b);
    }

    void toggle (std::function<bool& (Track&)> field)
    {
        if (auto* t = track())
        {
            auto& v = field (*t);
            v = ! v;
            ctx.project.changed (false);
        }
    }

    void showMenu()
    {
        juce::PopupMenu colours;
        const juce::uint32 palette[] = { 0xff3f8fdb, 0xff2fa7c9, 0xff4fbf5a, 0xff9bc23a, 0xffe6c23f,
                                         0xffe58a2e, 0xffe2453f, 0xffd94f9b, 0xff9b6be0, 0xff8e8e94 };
        for (int i = 0; i < (int) std::size (palette); ++i)
            colours.addColouredItem (100 + i, "Colour " + juce::String (i + 1), juce::Colour (palette[i]));

        juce::PopupMenu m;
        m.addItem (1, "Rename Track");
        m.addSubMenu ("Track Colour", colours);
        m.addSeparator();
        m.addItem (2, "Delete Track");
        m.showMenuAsync (juce::PopupMenu::Options(), [this, palette] (int result)
        {
            auto* t = track();
            if (t == nullptr || result == 0) return;
            if (result == 1)
                name.showEditor();
            else if (result == 2)
            {
                ctx.project.beginEdit ("Delete Track");
                ctx.closeWindowsForTrack (*t);
                ctx.project.removeTrack (trackId);
                ctx.project.changed (true);
            }
            else if (result >= 100)
            {
                ctx.project.beginEdit ("Track Colour");
                t->colour = juce::Colour (palette[result - 100]);
                ctx.project.changed (true);
            }
        });
    }

    EditorContext& ctx;
    juce::String trackId;
    int index;
    bool resizing = false;
    int startHeight = 0;
    juce::Label name;
    juce::TextButton muteB, soloB, recB, inB;
};

//==============================================================================
// Bar ruler with the cycle strip on top and markers.
class TracksArea::Ruler : public juce::Component
{
public:
    Ruler (TracksArea& o, EditorContext& c) : owner (o), ctx (c) {}

    void paint (juce::Graphics& g) override
    {
        auto& p = ctx.project;
        auto r = getLocalBounds();
        g.fillAll (theme::panel);
        auto cycleStrip = r.removeFromTop (cycleHeight);
        g.setColour (theme::panelLight.darker (0.25f));
        g.fillRect (cycleStrip);

        // Cycle range.
        const int cx0 = owner.beatToX (p.cycleStartBeat), cx1 = owner.beatToX (p.cycleEndBeat);
        auto cycleRect = juce::Rectangle<int> (cx0, cycleStrip.getY() + 1, juce::jmax (2, cx1 - cx0), cycleStrip.getHeight() - 2);
        g.setColour (p.cycleEnabled ? theme::cycleOn : theme::cycleOff);
        g.fillRoundedRectangle (cycleRect.toFloat(), 2.0f);

        // Bars and beats.
        const double bpb = p.beatsPerBar();
        const double firstBeat = owner.xToBeat (0), lastBeat = owner.xToBeat (getWidth());
        const double pxPerBar = bpb * ctx.pixelsPerBeat;
        int barStep = 1;
        while (pxPerBar * barStep < 40.0)
            barStep *= 2;
        const int firstBar = juce::jmax (0, (int) std::floor (firstBeat / bpb));
        g.setFont (theme::font (11.0f, true));
        for (int bar = firstBar; bar * bpb <= lastBeat; ++bar)
        {
            const int x = owner.beatToX (bar * bpb);
            if (bar % barStep == 0)
            {
                g.setColour (theme::textDim);
                g.drawVerticalLine (x, (float) r.getY(), (float) getHeight());
                g.setColour (theme::text);
                g.drawText (juce::String (bar + 1), x + 3, r.getY(), 40, 12, juce::Justification::centredLeft);
            }
            if (pxPerBar > 60)
                for (int beat = 1; beat < (int) std::ceil (bpb); ++beat)
                {
                    g.setColour (theme::gridBar);
                    const int bx = owner.beatToX (bar * bpb + beat * 4.0 / p.timeSigDenominator);
                    g.drawVerticalLine (bx, (float) getHeight() - 6, (float) getHeight());
                }
        }

        // Markers.
        g.setFont (theme::font (10.5f, true));
        for (auto& m : p.markers)
        {
            const int x = owner.beatToX (m.beat);
            const int w = juce::jmin (140, theme::font (10.5f, true).getStringWidth (m.name) + 10);
            g.setColour (theme::marker);
            g.fillRect (x, r.getY() + 13, w, 11);
            g.setColour (juce::Colours::black);
            g.drawText (m.name, x + 3, r.getY() + 13, w - 4, 11, juce::Justification::centredLeft, true);
        }

        // Playhead.
        const int px = owner.beatToX (ctx.engine.getPositionBeats());
        juce::Path tri;
        tri.addTriangle ((float) px - 6, (float) getHeight() - 9, (float) px + 6, (float) getHeight() - 9,
                         (float) px, (float) getHeight());
        g.setColour (theme::playhead);
        g.fillPath (tri);
        g.drawVerticalLine (px, (float) cycleHeight, (float) getHeight());

        g.setColour (theme::outline);
        g.drawHorizontalLine (getHeight() - 1, 0.0f, (float) getWidth());
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        auto& p = ctx.project;
        if (e.mods.isPopupMenu())
        {
            showMenu (e);
            return;
        }
        inCycle = e.y < cycleHeight;
        if (inCycle)
        {
            const double bpb = p.beatsPerBar();
            dragAnchor = std::floor (owner.xToBeat (e.x) / bpb) * bpb;
            const bool insideCycle = owner.xToBeat (e.x) >= p.cycleStartBeat && owner.xToBeat (e.x) <= p.cycleEndBeat;
            movingCycle = insideCycle;
            cycleLength = p.cycleEndBeat - p.cycleStartBeat;
            cycleGrab = owner.xToBeat (e.x) - p.cycleStartBeat;
        }
        else
        {
            ctx.engine.setPositionBeats (juce::jmax (0.0, ctx.snap (owner.xToBeat (e.x))));
            repaint();
        }
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        auto& p = ctx.project;
        if (inCycle)
        {
            const double bpb = p.beatsPerBar();
            if (movingCycle)
            {
                const double start = juce::jmax (0.0, std::round ((owner.xToBeat (e.x) - cycleGrab) / bpb) * bpb);
                p.cycleStartBeat = start;
                p.cycleEndBeat = start + cycleLength;
            }
            else
            {
                const double here = std::round (owner.xToBeat (e.x) / bpb) * bpb;
                p.cycleStartBeat = juce::jmax (0.0, juce::jmin (dragAnchor, here));
                p.cycleEndBeat = juce::jmax (dragAnchor, here);
                if (p.cycleEndBeat <= p.cycleStartBeat)
                    p.cycleEndBeat = p.cycleStartBeat + bpb;
            }
            p.cycleEnabled = true;
            getParentComponent()->repaint();
        }
        else
        {
            ctx.engine.setPositionBeats (juce::jmax (0.0, ctx.snap (owner.xToBeat (e.x))));
            repaint();
        }
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        if (inCycle)
        {
            if (! e.mouseWasDraggedSinceMouseDown())
                ctx.project.cycleEnabled = ! ctx.project.cycleEnabled;
            ctx.project.changed (true);
        }
    }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        if (e.y >= cycleHeight)
            addMarker (ctx.snap (owner.xToBeat (e.x)));
    }

private:
    void addMarker (double beat)
    {
        ctx.project.markers.push_back ({ juce::jmax (0.0, beat), "Marker " + juce::String ((int) ctx.project.markers.size() + 1) });
        std::sort (ctx.project.markers.begin(), ctx.project.markers.end(), [] (auto& a, auto& b) { return a.beat < b.beat; });
        ctx.project.changed (false);
        repaint();
    }

    void showMenu (const juce::MouseEvent& e)
    {
        const double beat = owner.xToBeat (e.x);
        int hit = -1;
        for (int i = 0; i < (int) ctx.project.markers.size(); ++i)
        {
            const int x = owner.beatToX (ctx.project.markers[(size_t) i].beat);
            if (e.x >= x && e.x <= x + 140)
                hit = i;
        }
        juce::PopupMenu m;
        m.addItem (1, "Create Marker Here");
        m.addItem (2, "Create Marker at Playhead");
        if (hit >= 0)
        {
            m.addItem (3, "Rename Marker \"" + ctx.project.markers[(size_t) hit].name + "\"");
            m.addItem (4, "Delete Marker \"" + ctx.project.markers[(size_t) hit].name + "\"");
        }
        m.showMenuAsync (juce::PopupMenu::Options(), [this, beat, hit] (int result)
        {
            if (result == 1) addMarker (ctx.snap (beat));
            if (result == 2) addMarker (ctx.engine.getPositionBeats());
            if (result == 3 && hit < (int) ctx.project.markers.size())
            {
                auto* w = new juce::AlertWindow ("Rename Marker", {}, juce::MessageBoxIconType::NoIcon);
                w->addTextEditor ("name", ctx.project.markers[(size_t) hit].name);
                w->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
                w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
                w->enterModalState (true, juce::ModalCallbackFunction::create ([this, w, hit] (int r)
                {
                    if (r == 1 && hit < (int) ctx.project.markers.size())
                    {
                        ctx.project.markers[(size_t) hit].name = w->getTextEditorContents ("name");
                        ctx.project.changed (false);
                        repaint();
                    }
                }), true);
            }
            if (result == 4 && hit < (int) ctx.project.markers.size())
            {
                ctx.project.markers.erase (ctx.project.markers.begin() + hit);
                ctx.project.changed (false);
                repaint();
            }
        });
    }

    TracksArea& owner;
    EditorContext& ctx;
    static constexpr int cycleHeight = 13;
    bool inCycle = false, movingCycle = false;
    double dragAnchor = 0.0, cycleLength = 0.0, cycleGrab = 0.0;
};

//==============================================================================
// The lanes: grid, regions and playhead, with region editing.
class TracksArea::Lanes : public juce::Component
{
public:
    Lanes (TracksArea& o, EditorContext& c) : owner (o), ctx (c) {}

    void paint (juce::Graphics& g) override
    {
        auto& p = ctx.project;
        g.fillAll (theme::laneA);

        for (int i = 0; i < (int) p.tracks.size(); ++i)
        {
            const int y = owner.trackY (i);
            const int h = owner.trackHeightAt (i);
            if (y > getHeight() || y + h < 0)
                continue;
            const bool selected = p.tracks[(size_t) i]->id == ctx.selectedTrackId;
            g.setColour (selected ? theme::laneSelected : (i % 2 == 0 ? theme::laneA : theme::laneB));
            g.fillRect (0, y, getWidth(), h);
        }

        paintGrid (g);

        for (int i = 0; i < (int) p.tracks.size(); ++i)
        {
            const int y = owner.trackY (i);
            const int h = owner.trackHeightAt (i);
            if (y > getHeight() || y + h < 0)
                continue;
            auto& t = *p.tracks[(size_t) i];
            for (auto& r : t.regions)
            {
                auto rect = regionBounds (i, r);
                if (rect.getRight() < 0 || rect.getX() > getWidth())
                    continue;
                paintRegion (g, rect, r, t, ctx.selectedRegions.count (r.id) > 0);
            }
            g.setColour (theme::outline.withAlpha (0.6f));
            g.drawHorizontalLine (y + h - 1, 0.0f, (float) getWidth());
        }

        for (auto& m : p.markers)
        {
            g.setColour (theme::marker.withAlpha (0.35f));
            g.drawVerticalLine (owner.beatToX (m.beat), 0.0f, (float) getHeight());
        }

        if (p.tracks.empty())
        {
            g.setColour (theme::textDim);
            g.setFont (theme::font (15.0f));
            g.drawFittedText ("Drag audio files, MIDI files, an AAF file or a Logic export folder here,\n"
                              "or use the + button to create a track.",
                              getLocalBounds().reduced (40), juce::Justification::centred, 3);
        }

        const int px = owner.beatToX (ctx.engine.getPositionBeats());
        g.setColour (theme::playhead);
        g.drawVerticalLine (px, 0.0f, (float) getHeight());
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        auto& p = ctx.project;
        drag = {};
        const int ti = owner.trackIndexAtY (e.y);
        Track* track = ti >= 0 ? p.tracks[(size_t) ti].get() : nullptr;
        auto* region = track != nullptr ? hitRegion (ti, e.getPosition()) : nullptr;
        const double beat = owner.xToBeat (e.x);

        if (track != nullptr && region == nullptr)
            ctx.selectTrack (track);

        if (e.mods.isPopupMenu())
        {
            if (region != nullptr && ctx.selectedRegions.count (region->id) == 0)
                ctx.selectRegion (region->id, false);
            showMenu (track, region, beat);
            return;
        }

        switch (ctx.tool)
        {
            case EditorContext::Tool::pencil:
                if (region == nullptr && track != nullptr && (track->type == Track::Type::instrument || track->type == Track::Type::dmx))
                    createMidiRegion (*track, beat);
                else if (region != nullptr)
                    ctx.selectRegion (region->id, false);
                return;
            case EditorContext::Tool::scissors:
                if (region != nullptr)
                    splitRegion (region->id, ctx.snap (beat));
                return;
            case EditorContext::Tool::eraser:
                if (region != nullptr)
                {
                    p.beginEdit ("Delete Region");
                    removeRegion (region->id);
                    p.changed (true);
                }
                return;
            case EditorContext::Tool::pointer:
                break;
        }

        if (region == nullptr)
        {
            ctx.clearRegionSelection();
            return;
        }

        if (e.mods.isShiftDown() || e.mods.isCommandDown())
            ctx.selectRegion (region->id, true);
        else if (ctx.selectedRegions.count (region->id) == 0)
            ctx.selectRegion (region->id, false);
        else
            ctx.selectTrack (track);   // already selected: keep the selection for dragging

        auto rect = regionBounds (ti, *region);
        drag.clickedId = region->id;
        drag.mode = e.x > rect.getRight() - 7 ? DragMode::resizeRight
                  : (e.x < rect.getX() + 7 ? DragMode::resizeLeft : DragMode::move);
        drag.startTrack = ti;
        drag.copy = e.mods.isAltDown();
        for (auto& id : ctx.selectedRegions)
        {
            Track* owner2 = nullptr;
            if (auto* r = p.findRegion (id, &owner2))
            {
                Original o;
                o.start = r->startBeat;
                o.length = r->lengthBeats;
                o.offset = r->sourceOffsetSeconds;
                o.notes = r->notes;
                o.trackIndex = p.indexOf (owner2);
                o.maxLengthBeats = 1e9;
                if (r->kind == Region::Kind::audio)
                {
                    const auto info = ctx.engine.getFileCache().getInfo (r->audioFile);
                    if (info.ok)
                        o.maxLengthBeats = p.secondsToBeats (info.lengthSeconds());
                }
                drag.originals[id] = o;
            }
        }
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (drag.mode == DragMode::none || drag.originals.empty())
            return;
        auto& p = ctx.project;
        if (! drag.started)
        {
            if (e.getDistanceFromDragStart() < 3)
                return;
            drag.started = true;
            p.beginEdit (drag.copy ? "Copy Regions" : (drag.mode == DragMode::move ? "Move Regions" : "Resize Region"));
            if (drag.copy && drag.mode == DragMode::move)
                duplicateSelectionInPlace();
        }

        const double deltaBeats = (e.x - e.getMouseDownX()) / ctx.pixelsPerBeat;
        const auto& clicked = drag.originals[drag.clickedId];

        if (drag.mode == DragMode::move)
        {
            const double newStart = juce::jmax (0.0, e.mods.isCtrlDown() && ! e.mods.isCommandDown()
                                                         ? clicked.start + deltaBeats
                                                         : ctx.snap (clicked.start + deltaBeats));
            const double applied = newStart - clicked.start;
            const int deltaTracks = owner.trackIndexAtY (juce::jlimit (0, getHeight() - 1, e.y)) - drag.startTrack;
            for (auto& [id, o] : drag.originals)
            {
                Track* current = nullptr;
                auto* r = p.findRegion (id, &current);
                if (r == nullptr)
                    continue;
                r->startBeat = juce::jmax (0.0, o.start + applied);
                const int target = juce::jlimit (0, (int) p.tracks.size() - 1, o.trackIndex + deltaTracks);
                auto* targetTrack = p.tracks[(size_t) target].get();
                if (targetTrack != current && Track::regionFits (targetTrack->type, r->kind))
                {
                    Region moved = *r;
                    removeRegion (id);
                    targetTrack->regions.push_back (moved);
                }
            }
        }
        else if (auto* r = p.findRegion (drag.clickedId))
        {
            constexpr double minLength = 0.0625;
            if (drag.mode == DragMode::resizeRight)
            {
                const double end = ctx.snap (clicked.start + clicked.length + deltaBeats);
                double maxLen = clicked.maxLengthBeats - (r->kind == Region::Kind::audio ? p.secondsToBeats (clicked.offset) : 0.0);
                r->lengthBeats = juce::jlimit (minLength, juce::jmax (minLength, maxLen), end - clicked.start);
            }
            else
            {
                double newStart = ctx.snap (clicked.start + deltaBeats);
                newStart = juce::jmin (newStart, clicked.start + clicked.length - minLength);
                if (r->kind == Region::Kind::audio)
                    newStart = juce::jmax (newStart, clicked.start - p.secondsToBeats (clicked.offset));
                newStart = juce::jmax (0.0, newStart);
                const double shift = newStart - clicked.start;
                r->startBeat = newStart;
                r->lengthBeats = clicked.length - shift;
                if (r->kind == Region::Kind::audio)
                    r->sourceOffsetSeconds = clicked.offset + p.beatsToSeconds (shift);
                else
                {
                    r->notes = clicked.notes;
                    for (auto& n : r->notes)
                        n.startBeat -= shift;
                }
            }
        }
        p.changed (true);
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        drag = {};
    }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        auto& p = ctx.project;
        const int ti = owner.trackIndexAtY (e.y);
        if (ti < 0)
            return;
        auto* track = p.tracks[(size_t) ti].get();
        if (auto* region = hitRegion (ti, e.getPosition()))
        {
            if (region->kind == Region::Kind::midi)
            {
                ctx.selectRegion (region->id, false);
                ctx.pianoRollRegionId = region->id;
                if (ctx.openPianoRoll)
                    ctx.openPianoRoll();
            }
            else if (region->kind == Region::Kind::dmx)
            {
                ctx.selectRegion (region->id, false);
                ctx.dmxRegionId = region->id;
                if (ctx.openDmxEditor)
                    ctx.openDmxEditor();
            }
            else if (region->kind == Region::Kind::video)
            {
                // Brings up the track's own movie window (or its full screen).
                ctx.selectRegion (region->id, false);
                if (ctx.showMovieWindowForTrack)
                    ctx.showMovieWindowForTrack (track->id);
            }
        }
        else if (track->type == Track::Type::instrument || track->type == Track::Type::dmx)
            createMidiRegion (*track, owner.xToBeat (e.x));
    }

    void mouseMove (const juce::MouseEvent& e) override
    {
        const int ti = owner.trackIndexAtY (e.y);
        auto cursor = juce::MouseCursor::NormalCursor;
        if (ti >= 0 && ctx.tool == EditorContext::Tool::pointer)
            if (auto* r = hitRegion (ti, e.getPosition()))
            {
                auto rect = regionBounds (ti, *r);
                if (e.x > rect.getRight() - 7 || e.x < rect.getX() + 7)
                    cursor = juce::MouseCursor::LeftRightResizeCursor;
            }
        if (ctx.tool == EditorContext::Tool::pencil)   cursor = juce::MouseCursor::CrosshairCursor;
        if (ctx.tool == EditorContext::Tool::scissors) cursor = juce::MouseCursor::IBeamCursor;
        setMouseCursor (cursor);
    }

    juce::Rectangle<int> regionBounds (int trackIndex, const Region& r) const
    {
        const int x0 = owner.beatToX (r.startBeat), x1 = owner.beatToX (r.endBeat());
        return { x0, owner.trackY (trackIndex) + 2, juce::jmax (4, x1 - x0), owner.trackHeightAt (trackIndex) - 4 };
    }

private:
    enum class DragMode { none, move, resizeLeft, resizeRight };
    struct Original { double start = 0, length = 0, offset = 0, maxLengthBeats = 0; int trackIndex = 0; std::vector<MidiNote> notes; };
    struct DragState
    {
        DragMode mode = DragMode::none;
        juce::String clickedId;
        int startTrack = 0;
        bool started = false, copy = false;
        std::map<juce::String, Original> originals;
    } drag;

    Region* hitRegion (int trackIndex, juce::Point<int> pos)
    {
        auto& t = *ctx.project.tracks[(size_t) trackIndex];
        for (auto it = t.regions.rbegin(); it != t.regions.rend(); ++it)
            if (regionBounds (trackIndex, *it).contains (pos))
                return &*it;
        return nullptr;
    }

    // Waveform straight from the audio in memory, for zoom levels finer than
    // the overview holds: min/max per pixel, then a line through the samples
    // with a dot on each once they are far enough apart.
    void paintSamples (juce::Graphics& g, juce::Rectangle<float> area, const Region& r, double startSeconds,
                       float gain, double samplesPerPixel)
    {
        auto data = ctx.engine.getFileCache().get (r.audioFile, ctx.engine.getSampleRate());
        if (data == nullptr || data->getNumSamples() == 0)
            return;
        const double sr = ctx.engine.getSampleRate();
        const int chans = juce::jmin (2, data->getNumChannels());
        const auto clip = g.getClipBounds().toFloat().getIntersection (area);
        if (clip.isEmpty())
            return;
        const double secondsPerPixel = samplesPerPixel / sr;
        const auto total = (juce::int64) data->getNumSamples();
        const float bandH = area.getHeight() / (float) chans;

        for (int ch = 0; ch < chans; ++ch)
        {
            const float* d = data->getReadPointer (ch);
            const float mid = area.getY() + bandH * (ch + 0.5f);
            const float scale = bandH * 0.5f * gain;
            g.setColour (juce::Colours::white.withAlpha (0.12f));
            g.drawHorizontalLine ((int) mid, clip.getX(), clip.getRight());
            g.setColour (r.muted ? theme::textDim : juce::Colours::white.withAlpha (0.85f));

            if (samplesPerPixel >= 1.0)
            {
                for (int x = (int) clip.getX(); x < (int) clip.getRight(); ++x)
                {
                    const double t = startSeconds + (x - area.getX()) * secondsPerPixel;
                    auto i0 = (juce::int64) std::floor (t * sr);
                    auto i1 = (juce::int64) std::floor ((t + secondsPerPixel) * sr) + 1;
                    i0 = juce::jlimit<juce::int64> (0, total, i0);
                    i1 = juce::jlimit<juce::int64> (0, total, i1);
                    if (i1 <= i0)
                        continue;
                    auto mm = juce::FloatVectorOperations::findMinAndMax (d + i0, (int) (i1 - i0));
                    const float y0 = juce::jlimit (mid - bandH * 0.5f, mid + bandH * 0.5f, mid - mm.getEnd() * scale);
                    const float y1 = juce::jlimit (mid - bandH * 0.5f, mid + bandH * 0.5f, mid - mm.getStart() * scale);
                    g.drawVerticalLine (x, y0, juce::jmax (y0 + 1.0f, y1));
                }
            }
            else
            {
                const double pxPerSample = 1.0 / samplesPerPixel;
                auto first = (juce::int64) std::floor ((startSeconds + (clip.getX() - area.getX()) * secondsPerPixel) * sr) - 1;
                auto last = (juce::int64) std::ceil ((startSeconds + (clip.getRight() - area.getX()) * secondsPerPixel) * sr) + 1;
                first = juce::jlimit<juce::int64> (0, total - 1, first);
                last = juce::jlimit<juce::int64> (0, total - 1, last);
                juce::Path path;
                for (auto i = first; i <= last; ++i)
                {
                    const float x = area.getX() + (float) ((i / sr - startSeconds) / secondsPerPixel);
                    const float y = juce::jlimit (mid - bandH * 0.5f, mid + bandH * 0.5f, mid - d[i] * scale);
                    if (i == first) path.startNewSubPath (x, y); else path.lineTo (x, y);
                    if (pxPerSample >= 6.0)
                        g.fillEllipse (x - 2.0f, y - 2.0f, 4.0f, 4.0f);
                }
                g.strokePath (path, juce::PathStrokeType (1.2f));
            }
        }
    }

    void paintGrid (juce::Graphics& g)
    {
        auto& p = ctx.project;
        const double bpb = p.beatsPerBar();
        const double first = juce::jmax (0.0, owner.xToBeat (0)), last = owner.xToBeat (getWidth());
        const double beatUnit = 4.0 / p.timeSigDenominator;
        const bool showBeats = ctx.pixelsPerBeat * beatUnit >= 10.0;
        const bool showSixteenths = ctx.pixelsPerBeat >= 90.0;
        const double step = showSixteenths ? 0.25 : (showBeats ? beatUnit : bpb);
        for (double b = std::floor (first / step) * step; b <= last; b += step)
        {
            const bool isBar = std::abs (std::fmod (b + 1e-9, bpb)) < 1e-6;
            g.setColour (isBar ? theme::gridBar : theme::gridBeat.withAlpha (showSixteenths && std::fmod (b, beatUnit) > 1e-6 ? 0.45f : 1.0f));
            g.drawVerticalLine (owner.beatToX (b), 0.0f, (float) getHeight());
        }
        if (p.cycleEnabled)
        {
            g.setColour (theme::cycleOn.withAlpha (0.05f));
            const int x0 = owner.beatToX (p.cycleStartBeat), x1 = owner.beatToX (p.cycleEndBeat);
            g.fillRect (x0, 0, x1 - x0, getHeight());
        }
    }

    void paintRegion (juce::Graphics& g, juce::Rectangle<int> rect, const Region& r, const Track& t, bool selected)
    {
        auto colour = r.muted ? juce::Colour (0xff6a6a70) : t.colour;
        auto rf = rect.toFloat();
        g.setColour (colour.withAlpha (selected ? 0.55f : 0.38f));
        g.fillRoundedRectangle (rf, 3.0f);

        auto header = rf.removeFromTop (14.0f);
        g.setColour (colour.withAlpha (selected ? 1.0f : 0.85f));
        g.fillRoundedRectangle (header.withHeight (16.0f), 3.0f);
        g.setColour (colour.getPerceivedBrightness() > 0.55f ? juce::Colour (0xff141414) : juce::Colours::white);
        g.setFont (theme::font (11.0f, true));
        g.drawText (r.name + (r.muted ? "  (muted)" : ""), header.reduced (4, 0).toNearestInt(), juce::Justification::centredLeft, true);

        auto content = rf.reduced (1.0f, 2.0f);
        auto& p = ctx.project;
        if (r.kind == Region::Kind::audio)
        {
            if (auto* thumb = ctx.waveforms.get (r.audioFile))
            {
                const double start = r.sourceOffsetSeconds;
                const double end = start + p.beatsToSeconds (r.lengthBeats);
                const float gain = juce::Decibels::decibelsToGain (r.gainDb) * (float) ctx.waveformZoom;
                const double samplesPerPixel = ctx.engine.getSampleRate() * p.secondsPerBeat() / ctx.pixelsPerBeat;
                g.setColour (colour.brighter (0.7f).withAlpha (0.9f));
                juce::Graphics::ScopedSaveState s (g);
                g.reduceClipRegion (content.toNearestInt());
                // Zoomed out: the overview. Zoomed in: the samples themselves.
                if (samplesPerPixel < 128.0)
                    paintSamples (g, content, r, start, gain, samplesPerPixel);
                else if (thumb->getTotalLength() > 0)
                    thumb->drawChannels (g, content.toNearestInt(), start, end, gain);
            }
            else
            {
                g.setColour (theme::record.withAlpha (0.8f));
                g.setFont (theme::font (11.0f));
                g.drawText ("File not found", content.toNearestInt(), juce::Justification::centred);
            }
            // Fades.
            g.setColour (juce::Colours::white.withAlpha (0.6f));
            if (r.fadeInSeconds > 0)
            {
                const float fx = (float) (p.secondsToBeats (r.fadeInSeconds) * ctx.pixelsPerBeat);
                g.drawLine (content.getX(), content.getBottom(), content.getX() + fx, content.getY(), 1.2f);
            }
            if (r.fadeOutSeconds > 0)
            {
                const float fx = (float) (p.secondsToBeats (r.fadeOutSeconds) * ctx.pixelsPerBeat);
                g.drawLine (content.getRight() - fx, content.getY(), content.getRight(), content.getBottom(), 1.2f);
            }
        }
        else if (r.kind == Region::Kind::dmx)
        {
            // Each channel's curve, stacked on top of each other like a mini lighting desk.
            juce::Graphics::ScopedSaveState s (g);
            g.reduceClipRegion (content.toNearestInt());
            g.setColour (colour.brighter (0.8f).withAlpha (0.85f));
            const float pxPerBeat = (float) ctx.pixelsPerBeat;
            for (auto& lane : r.dmxLanes)
            {
                if (lane.points.empty())
                    continue;
                juce::Path path;
                auto yOf = [&content] (int v) { return content.getBottom() - 2.0f - v / 255.0f * (content.getHeight() - 4.0f); };
                path.startNewSubPath (content.getX(), yOf (lane.points.front().value));
                for (auto& pt : lane.points)
                    path.lineTo (content.getX() + (float) pt.beat * pxPerBeat, yOf (pt.value));
                path.lineTo (content.getRight(), yOf (lane.points.back().value));
                g.strokePath (path, juce::PathStrokeType (1.1f));
            }
            if (! r.notes.empty())
            {
                // Notes (fader groups) as bars, like a MIDI region.
                int lo = 127, hi = 0;
                for (auto& n : r.notes) { lo = juce::jmin (lo, n.note); hi = juce::jmax (hi, n.note); }
                lo -= 1; hi += 1;
                const float noteH = juce::jlimit (1.5f, 5.0f, content.getHeight() / (float) (hi - lo + 1));
                g.setColour (juce::Colours::white.withAlpha (0.9f));
                for (auto& n : r.notes)
                {
                    if (n.startBeat >= r.lengthBeats)
                        continue;
                    const float y = content.getBottom() - (float) (n.note - lo + 1) / (float) (hi - lo + 1) * content.getHeight();
                    g.fillRect (content.getX() + (float) n.startBeat * pxPerBeat, y,
                                juce::jmax (2.0f, (float) n.lengthBeats * pxPerBeat - 1.0f), noteH);
                }
            }
            if (r.dmxLanes.empty() && r.notes.empty())
            {
                g.setColour (juce::Colours::white.withAlpha (0.5f));
                g.setFont (theme::font (10.5f));
                g.drawText ("double-click to edit", content.toNearestInt(), juce::Justification::centred);
            }
        }
        else if (r.kind == Region::Kind::video)
            paintVideoRegion (g, content, r, colour);
        else if (! r.notes.empty())
        {
            int lo = 127, hi = 0;
            for (auto& n : r.notes) { lo = juce::jmin (lo, n.note); hi = juce::jmax (hi, n.note); }
            lo -= 2; hi += 2;
            const float noteH = juce::jlimit (1.5f, 5.0f, content.getHeight() / (float) (hi - lo + 1));
            g.setColour (colour.brighter (0.8f));
            juce::Graphics::ScopedSaveState s (g);
            g.reduceClipRegion (content.toNearestInt());
            for (auto& n : r.notes)
            {
                if (n.startBeat >= r.lengthBeats)
                    continue;
                const float x = content.getX() + (float) (n.startBeat * ctx.pixelsPerBeat);
                const float w = juce::jmax (1.5f, (float) (n.lengthBeats * ctx.pixelsPerBeat));
                const float y = content.getBottom() - (n.note - lo + 1) * (content.getHeight() / (float) (hi - lo + 1));
                g.fillRect (x, y, w, noteH);
            }
        }

        g.setColour (selected ? theme::selection : theme::outline);
        g.drawRoundedRectangle (rect.toFloat().reduced (0.5f), 3.0f, selected ? 1.5f : 1.0f);
    }

    // An empty one-bar region: MIDI on instrument tracks, DMX on DMX tracks.
    void paintVideoRegion (juce::Graphics& g, juce::Rectangle<float> content, const Region& r, juce::Colour colour)
    {
        // Thumbnails along the region, each showing the movie at its left edge (Logic's movie track).
        juce::Graphics::ScopedSaveState s (g);
        g.reduceClipRegion (content.toNearestInt());
        bool drewAny = false;
        if (ctx.video != nullptr && r.videoFile.existsAsFile())
        {
            const float h = content.getHeight();
            float w = h * 16.0f / 9.0f;
            auto probe = ctx.video->getThumbnail (r.videoFile, r.sourceOffsetSeconds);
            if (probe.isValid())
                w = juce::jmax (8.0f, h * probe.getWidth() / (float) juce::jmax (1, probe.getHeight()));
            const auto clip = g.getClipBounds().toFloat();
            const float first = content.getX() + std::floor ((juce::jmax (content.getX(), clip.getX()) - content.getX()) / w) * w;
            for (float x = first; x < juce::jmin (content.getRight(), clip.getRight()); x += w)
            {
                const double beat = r.startBeat + (x - content.getX()) / ctx.pixelsPerBeat;
                const double t = r.sourceOffsetSeconds + ctx.project.beatsToSeconds (beat - r.startBeat);
                auto img = ctx.video->getThumbnail (r.videoFile, t);
                if (! img.isValid())
                    continue;
                g.setOpacity (r.muted ? 0.35f : 0.9f);
                g.drawImage (img, { x, content.getY(), w, h }, juce::RectanglePlacement::stretchToFit);
                drewAny = true;
            }
            g.setOpacity (1.0f);
        }
        if (! drewAny)
        {
            g.setColour (colour.brighter (0.8f));
            g.setFont (theme::font (10.5f));
            g.drawText (r.videoFile.existsAsFile() ? r.videoFile.getFileName() : "Movie not found: " + r.videoFile.getFileName(),
                        content.toNearestInt().reduced (4, 0), juce::Justification::centredLeft);
        }
    }

    void createMidiRegion (Track& t, double beat)
    {
        auto& p = ctx.project;
        const double bar = p.beatsPerBar();
        Region r;
        r.id = Project::newId();
        r.kind = t.type == Track::Type::dmx ? Region::Kind::dmx : Region::Kind::midi;
        r.name = t.name;
        r.startBeat = juce::jmax (0.0, std::floor (beat / bar) * bar);
        r.lengthBeats = t.type == Track::Type::dmx ? bar * 4 : bar;
        p.beginEdit (t.type == Track::Type::dmx ? "Create DMX Region" : "Create MIDI Region");
        t.regions.push_back (r);
        p.changed (true);
        ctx.selectRegion (r.id, false);
    }

    void removeRegion (const juce::String& id)
    {
        for (auto& t : ctx.project.tracks)
            t->regions.erase (std::remove_if (t->regions.begin(), t->regions.end(),
                                              [&id] (const Region& r) { return r.id == id; }),
                              t->regions.end());
    }

    void duplicateSelectionInPlace()
    {
        // Alt-drag: leave copies behind, keep dragging the originals.
        for (auto& [id, o] : drag.originals)
        {
            Track* owner2 = nullptr;
            if (auto* r = ctx.project.findRegion (id, &owner2))
            {
                Region copy = *r;
                copy.id = Project::newId();
                owner2->regions.push_back (copy);
            }
        }
    }

    void splitRegion (const juce::String& id, double beat)
    {
        Track* t = nullptr;
        auto* r = ctx.project.findRegion (id, &t);
        if (r == nullptr || beat <= r->startBeat || beat >= r->endBeat())
            return;
        ctx.project.beginEdit ("Split Region");
        Region right = ctx.project.splitRegion (*r, beat - r->startBeat);
        t->regions.push_back (right);
        ctx.project.changed (true);
    }

    void showMenu (Track* track, Region* region, double beat)
    {
        juce::PopupMenu m;
        auto& cm = owner.commands;
        if (region != nullptr)
        {
            m.addCommandItem (&cm, CommandIDs::splitAtPlayhead);
            m.addItem (10, "Split at Mouse Position");
            m.addCommandItem (&cm, CommandIDs::repeatRegion);
            m.addCommandItem (&cm, CommandIDs::muteRegion);
            if (region->kind == Region::Kind::midi)
                m.addItem (11, "Open in Piano Roll");
            if (region->kind == Region::Kind::dmx)
                m.addItem (13, "Open in DMX Editor");
            m.addSeparator();
            m.addCommandItem (&cm, CommandIDs::deleteSelection);
        }
        else if (track != nullptr && track->type == Track::Type::instrument)
            m.addItem (12, "Create Empty MIDI Region");
        else if (track != nullptr && track->type == Track::Type::dmx)
            m.addItem (12, "Create Empty DMX Region");
        m.addSeparator();
        m.addCommandItem (&cm, CommandIDs::newAudioTrack);
        m.addCommandItem (&cm, CommandIDs::newInstrumentTrack);
        m.addCommandItem (&cm, CommandIDs::newDmxTrack);
        m.addCommandItem (&cm, CommandIDs::newVideoTrack);
        const auto regionId = region != nullptr ? region->id : juce::String();
        const auto trackId = track != nullptr ? track->id : juce::String();
        m.showMenuAsync (juce::PopupMenu::Options(), [this, regionId, trackId, beat] (int result)
        {
            if (result == 10) splitRegion (regionId, ctx.snap (beat));
            if (result == 11)
            {
                ctx.pianoRollRegionId = regionId;
                if (ctx.openPianoRoll) ctx.openPianoRoll();
            }
            if (result == 13)
            {
                ctx.dmxRegionId = regionId;
                if (ctx.openDmxEditor) ctx.openDmxEditor();
            }
            if (result == 12)
                if (auto* t = ctx.project.findTrack (trackId))
                    createMidiRegion (*t, beat);
        });
    }

    TracksArea& owner;
    EditorContext& ctx;
};

//==============================================================================
TracksArea::TracksArea (EditorContext& c, juce::ApplicationCommandManager& cm)
    : ctx (c), commands (cm)
{
    for (auto* b : { &editMenu, &functionsMenu, &viewMenu })
    {
        b->setColour (juce::TextButton::buttonColourId, theme::panel);
        addAndMakeVisible (*b);
    }
    editMenu.onClick = [this] { showMenu (0, editMenu); };
    functionsMenu.onClick = [this] { showMenu (1, functionsMenu); };
    viewMenu.onClick = [this] { showMenu (2, viewMenu); };

    addAndMakeVisible (addTrackButton);
    addTrackButton.onClick = [this]
    {
        juce::PopupMenu m;
        m.addCommandItem (&commands, CommandIDs::newAudioTrack);
        m.addCommandItem (&commands, CommandIDs::newInstrumentTrack);
        m.addCommandItem (&commands, CommandIDs::newVideoTrack);
        m.addCommandItem (&commands, CommandIDs::newDmxTrack);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&addTrackButton));
    };

    auto setupTool = [this] (IconButton& b, EditorContext::Tool tool)
    {
        addAndMakeVisible (b);
        b.onClick = [this, tool] { ctx.tool = tool; updateToolButtons(); };
    };
    setupTool (pointerTool, EditorContext::Tool::pointer);
    setupTool (pencilTool, EditorContext::Tool::pencil);
    setupTool (scissorsTool, EditorContext::Tool::scissors);
    setupTool (eraserTool, EditorContext::Tool::eraser);

    snapBox.addItem ("Snap: Bar", 1);
    snapBox.addItem ("Snap: Beat", 2);
    snapBox.addItem ("Snap: 1/8", 3);
    snapBox.addItem ("Snap: 1/16", 4);
    snapBox.addItem ("Snap: Off", 5);
    snapBox.setSelectedId (2, juce::dontSendNotification);
    snapBox.onChange = [this]
    {
        const double values[] = { 0, -1, 1.0, 0.5, 0.25, 0.0 };
        const int id = snapBox.getSelectedId();
        ctx.snapBeats = id == 1 ? ctx.project.beatsPerBar() : values[id];
    };
    addAndMakeVisible (snapBox);

    zoomSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    zoomSlider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    // Horizontal zoom, logarithmic: from the whole song down to single samples.
    zoomSlider.setRange (0.0, 1.0);
    zoomSlider.setTooltip ("Horizontal zoom (Ctrl+Left/Right, Ctrl or Alt + mouse wheel, pinch)");
    zoomSlider.onValueChange = [this]
    {
        const double lo = std::log (0.5), hi = std::log (maxPixelsPerBeat());
        zoom (std::exp (lo + zoomSlider.getValue() * (hi - lo)) / ctx.pixelsPerBeat);
    };
    addAndMakeVisible (zoomSlider);

    vZoomSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    vZoomSlider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    vZoomSlider.setRange (EditorContext::minTrackHeight, 600.0, 1.0);
    vZoomSlider.setSkewFactorFromMidPoint (90.0);
    vZoomSlider.setValue (ctx.trackHeight, juce::dontSendNotification);
    vZoomSlider.setTooltip ("Vertical zoom: track height (Ctrl+Up/Down)");
    vZoomSlider.onValueChange = [this] { zoomVertical (vZoomSlider.getValue() / ctx.trackHeight); };
    addAndMakeVisible (vZoomSlider);

    waveZoomButton.setTooltip ("Waveform zoom: click to enlarge the waveforms, right-click to reset "
                               "(Ctrl+= / Ctrl+-)");
    waveZoomButton.setClickingTogglesState (false);
    waveZoomButton.onClick = [this]
    {
        if (juce::ModifierKeys::getCurrentModifiers().isPopupMenu())
            zoomWaveform (1.0 / ctx.waveformZoom);
        else
            zoomWaveform (ctx.waveformZoom >= 16.0 ? 1.0 / ctx.waveformZoom : 2.0);
    };
    addAndMakeVisible (waveZoomButton);

    ruler = std::make_unique<Ruler> (*this, ctx);
    lanes = std::make_unique<Lanes> (*this, ctx);
    addAndMakeVisible (*ruler);
    addAndMakeVisible (*lanes);
    addAndMakeVisible (headerHolder);
    addAndMakeVisible (vScroll);
    addAndMakeVisible (hScroll);
    vScroll.addListener (this);
    hScroll.addListener (this);
    vScroll.setAutoHide (false);
    hScroll.setAutoHide (false);

    ctx.project.addListener (this);
    ctx.addChangeListener (this);
    ctx.waveforms.onUpdate = [this] { lanes->repaint(); };
    zoom (1.0, 0);   // sets the zoom slider
    rebuildHeaders();
    updateToolButtons();
    startTimerHz (30);
}

TracksArea::~TracksArea()
{
    ctx.waveforms.onUpdate = nullptr;
    ctx.removeChangeListener (this);
    ctx.project.removeListener (this);
}

int TracksArea::beatToX (double beat) const
{
    return juce::roundToInt ((beat - scrollBeats) * ctx.pixelsPerBeat);
}

double TracksArea::xToBeat (int x) const
{
    return scrollBeats + x / ctx.pixelsPerBeat;
}

int TracksArea::trackY (int index) const
{
    int y = 0;
    const int n = juce::jmin (index, (int) ctx.project.tracks.size());
    for (int i = 0; i < n; ++i)
        y += ctx.heightOfTrack (*ctx.project.tracks[(size_t) i]);
    return y - scrollY;
}

int TracksArea::trackHeightAt (int index) const
{
    if (index < 0 || index >= (int) ctx.project.tracks.size())
        return ctx.trackHeight;
    return ctx.heightOfTrack (*ctx.project.tracks[(size_t) index]);
}

int TracksArea::contentHeight() const
{
    return trackY ((int) ctx.project.tracks.size()) + scrollY + ctx.trackHeight;
}

int TracksArea::trackIndexAtY (int y) const
{
    int top = -scrollY;
    for (int i = 0; i < (int) ctx.project.tracks.size(); ++i)
    {
        const int h = ctx.heightOfTrack (*ctx.project.tracks[(size_t) i]);
        if (y >= top && y < top + h)
            return i;
        top += h;
    }
    return -1;
}

void TracksArea::paint (juce::Graphics& g)
{
    g.fillAll (theme::panel);
    auto bar = getLocalBounds().removeFromTop (toolbarHeight);
    g.setColour (theme::controlBar);
    g.fillRect (bar);
    g.setColour (theme::outline);
    g.drawHorizontalLine (toolbarHeight - 1, 0.0f, (float) getWidth());

    // Corner above the headers, next to the ruler.
    auto corner = juce::Rectangle<int> (0, toolbarHeight, headerWidth, rulerHeight);
    g.setColour (theme::panel);
    g.fillRect (corner);
    g.setColour (theme::textDim);
    g.setFont (theme::font (11.0f));
    g.drawText (juce::String ((int) ctx.project.tracks.size()) + " tracks", corner.reduced (10, 0), juce::Justification::centredLeft);
    g.setColour (theme::outline);
    g.drawHorizontalLine (toolbarHeight + rulerHeight - 1, 0.0f, (float) headerWidth);
}

void TracksArea::resized()
{
    auto r = getLocalBounds();
    auto bar = r.removeFromTop (toolbarHeight).reduced (4, 3);
    for (auto* b : { &editMenu, &functionsMenu, &viewMenu })
    {
        b->setBounds (bar.removeFromLeft (b == &functionsMenu ? 76 : 50));
        bar.removeFromLeft (2);
    }
    bar.removeFromLeft (8);
    addTrackButton.setBounds (bar.removeFromLeft (bar.getHeight() + 4));
    bar.removeFromLeft (12);
    for (auto* b : { &pointerTool, &pencilTool, &scissorsTool, &eraserTool })
    {
        b->setBounds (bar.removeFromLeft (bar.getHeight() + 4));
        bar.removeFromLeft (2);
    }
    bar.removeFromLeft (10);
    snapBox.setBounds (bar.removeFromLeft (110));
    zoomSlider.setBounds (bar.removeFromRight (130));
    bar.removeFromRight (6);
    vZoomSlider.setBounds (bar.removeFromRight (90));
    bar.removeFromRight (6);
    waveZoomButton.setBounds (bar.removeFromRight (bar.getHeight() + 6).reduced (2, 3));

    constexpr int sb = 12;
    auto content = r;
    auto rulerRow = content.removeFromTop (rulerHeight);
    ruler->setBounds (rulerRow.withTrimmedLeft (headerWidth).withTrimmedRight (sb));
    hScroll.setBounds (content.removeFromBottom (sb).withTrimmedLeft (headerWidth).withTrimmedRight (sb));
    vScroll.setBounds (content.removeFromRight (sb));
    headerHolder.setBounds (content.removeFromLeft (headerWidth));
    lanes->setBounds (content);
    layoutHeaders();
    updateScrollBars();
}

void TracksArea::rebuildHeaders()
{
    headers.clear();
    for (int i = 0; i < (int) ctx.project.tracks.size(); ++i)
    {
        auto* h = headers.add (new Header (ctx, *ctx.project.tracks[(size_t) i], i));
        h->onResize = [this] (Track& t, int height)
        {
            if (height < 0) { resetTrackZoom (&t); return; }
            const int h2 = juce::jlimit (EditorContext::minTrackHeight, EditorContext::maxTrackHeight, height);
            ctx.trackZoom[t.id] = (double) h2 / ctx.trackHeight;
            resized();
            lanes->repaint();
        };
        headerHolder.addAndMakeVisible (h);
    }
    layoutHeaders();
}

void TracksArea::layoutHeaders()
{
    for (int i = 0; i < headers.size(); ++i)
        headers[i]->setBounds (0, trackY (i), headerWidth, trackHeightAt (i));
}

void TracksArea::updateScrollBars()
{
    const double contentBeats = juce::jmax (ctx.project.endBeat() + 32.0, 128.0);
    const double visibleBeats = lanes->getWidth() / ctx.pixelsPerBeat;
    hScroll.setRangeLimits (0.0, juce::jmax (contentBeats, scrollBeats + visibleBeats), juce::dontSendNotification);
    hScroll.setCurrentRange (scrollBeats, visibleBeats, juce::dontSendNotification);
    vScroll.setRangeLimits (0.0, juce::jmax (contentHeight(), lanes->getHeight()), juce::dontSendNotification);
    vScroll.setCurrentRange (scrollY, lanes->getHeight(), juce::dontSendNotification);
}

void TracksArea::scrollBarMoved (juce::ScrollBar* bar, double start)
{
    if (bar == &hScroll)
        scrollBeats = juce::jmax (0.0, start);
    else
        scrollY = juce::jmax (0, (int) start);
    layoutHeaders();
    ruler->repaint();
    lanes->repaint();
}

double TracksArea::maxPixelsPerBeat() const
{
    // Zoom in until one sample is 16 pixels wide, as Logic does.
    const double samplesPerBeat = ctx.engine.getSampleRate() * ctx.project.secondsPerBeat();
    return juce::jmax (400.0, samplesPerBeat * 16.0);
}

void TracksArea::zoom (double factor, int anchorX)
{
    if (anchorX < 0)
        anchorX = juce::jlimit (0, lanes->getWidth(), beatToX (ctx.engine.getPositionBeats()));
    const double anchorBeat = xToBeat (anchorX);
    ctx.pixelsPerBeat = juce::jlimit (0.5, maxPixelsPerBeat(), ctx.pixelsPerBeat * factor);
    scrollBeats = juce::jmax (0.0, anchorBeat - anchorX / ctx.pixelsPerBeat);
    const double lo = std::log (0.5), hi = std::log (maxPixelsPerBeat());
    zoomSlider.setValue ((std::log (ctx.pixelsPerBeat) - lo) / (hi - lo), juce::dontSendNotification);
    updateScrollBars();
    ruler->repaint();
    lanes->repaint();
}

void TracksArea::ensureTrackVisible (int index)
{
    if (index < 0)
        return;
    const int top = trackY (index) + scrollY;
    const int bottom = top + trackHeightAt (index);
    if (top < scrollY)
        scrollY = top;
    else if (bottom > scrollY + lanes->getHeight())
        scrollY = juce::jmax (0, juce::jmin (top, bottom - lanes->getHeight()));
    layoutHeaders();
    updateScrollBars();
    lanes->repaint();
}

void TracksArea::zoomVertical (double factor)
{
    ctx.trackHeight = juce::jlimit (EditorContext::minTrackHeight, 600, juce::roundToInt (ctx.trackHeight * factor));
    vZoomSlider.setValue (ctx.trackHeight, juce::dontSendNotification);
    scrollY = juce::jlimit (0, juce::jmax (0, contentHeight() - lanes->getHeight()), scrollY);
    resized();
    if (auto* t = ctx.selectedTrack())
        ensureTrackVisible (ctx.project.indexOf (t));
    lanes->repaint();
}

void TracksArea::zoomTrack (Track& t, double factor)
{
    auto& z = ctx.trackZoom[t.id];
    if (z <= 0.0) z = 1.0;
    const int current = ctx.heightOfTrack (t);
    const int wanted = juce::jlimit (EditorContext::minTrackHeight, EditorContext::maxTrackHeight,
                                     juce::roundToInt (current * factor));
    z = (double) wanted / ctx.trackHeight;
    resized();
    ensureTrackVisible (ctx.project.indexOf (&t));
}

void TracksArea::resetTrackZoom (Track* t)
{
    if (t == nullptr)
        ctx.trackZoom.clear();
    else
        ctx.trackZoom.erase (t->id);
    resized();
    lanes->repaint();
}

void TracksArea::zoomWaveform (double factor)
{
    ctx.waveformZoom = juce::jlimit (1.0, 64.0, ctx.waveformZoom * factor);
    waveZoomButton.setButtonText (ctx.waveformZoom > 1.01 ? "W" + juce::String (juce::roundToInt (ctx.waveformZoom)) + "x" : "W");
    waveZoomButton.setToggleState (ctx.waveformZoom > 1.01, juce::dontSendNotification);
    lanes->repaint();
}

void TracksArea::toggleZoomToFit()
{
    if (beforeFit)
    {
        // Back to the zoom before "fit", as Logic's Z does.
        ctx.pixelsPerBeat = beforeFit->pixelsPerBeat;
        ctx.trackHeight = beforeFit->trackHeight;
        scrollBeats = beforeFit->scrollBeats;
        scrollY = beforeFit->scrollY;
        beforeFit.reset();
        vZoomSlider.setValue (ctx.trackHeight, juce::dontSendNotification);
        zoom (1.0, 0);
        resized();
        return;
    }
    beforeFit = ZoomState { ctx.pixelsPerBeat, scrollBeats, ctx.trackHeight, scrollY };

    // Fit the selected regions, or everything when nothing is selected.
    double s = 1e12, e = 0.0;
    int firstTrack = 1 << 30, lastTrack = -1;
    for (int i = 0; i < (int) ctx.project.tracks.size(); ++i)
        for (auto& r : ctx.project.tracks[(size_t) i]->regions)
            if (ctx.selectedRegions.empty() || ctx.selectedRegions.count (r.id) > 0)
            {
                s = juce::jmin (s, r.startBeat);
                e = juce::jmax (e, r.endBeat());
                firstTrack = juce::jmin (firstTrack, i);
                lastTrack = juce::jmax (lastTrack, i);
            }
    if (e <= s)
    {
        s = 0.0;
        e = juce::jmax (16.0, ctx.project.endBeat());
        firstTrack = 0;
        lastTrack = (int) ctx.project.tracks.size() - 1;
    }
    const double margin = (e - s) * 0.03;
    ctx.pixelsPerBeat = juce::jlimit (0.5, maxPixelsPerBeat(), lanes->getWidth() / (e - s + 2.0 * margin));
    scrollBeats = juce::jmax (0.0, s - margin);
    if (lastTrack >= firstTrack)
    {
        const int count = lastTrack - firstTrack + 1;
        ctx.trackHeight = juce::jlimit (EditorContext::minTrackHeight, 600, lanes->getHeight() / count);
        vZoomSlider.setValue (ctx.trackHeight, juce::dontSendNotification);
        resized();
        scrollY = juce::jmax (0, trackY (firstTrack) + scrollY);
    }
    zoom (1.0, 0);
    resized();
}

void TracksArea::zoomToFitLocators()
{
    const double s = ctx.project.cycleStartBeat, e = ctx.project.cycleEndBeat;
    if (e <= s)
        return;
    ctx.pixelsPerBeat = juce::jlimit (0.5, maxPixelsPerBeat(), lanes->getWidth() / (e - s));
    scrollBeats = s;
    zoom (1.0, 0);
}

void TracksArea::page (int horizontal, int vertical)
{
    if (horizontal != 0)
        scrollBeats = juce::jmax (0.0, scrollBeats + horizontal * lanes->getWidth() / ctx.pixelsPerBeat);
    if (vertical != 0)
        scrollY = juce::jlimit (0, juce::jmax (0, contentHeight() - lanes->getHeight()), scrollY + vertical * lanes->getHeight());
    layoutHeaders();
    updateScrollBars();
    ruler->repaint();
    lanes->repaint();
}

void TracksArea::mouseMagnify (const juce::MouseEvent& e, float scaleFactor)
{
    zoom (scaleFactor, e.getEventRelativeTo (lanes.get()).getPosition().x);
}

void TracksArea::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    const auto pos = e.getEventRelativeTo (lanes.get()).getPosition();
    if (e.mods.isCommandDown() || e.mods.isCtrlDown() || e.mods.isAltDown())
    {
        // Ctrl or Alt (Logic's Option) + wheel zooms horizontally around the
        // pointer; add Shift to zoom vertically.
        const float d = std::abs (w.deltaY) > std::abs (w.deltaX) ? w.deltaY : w.deltaX;
        if (e.mods.isShiftDown())
            zoomVertical (d > 0 ? 1.12 : 1.0 / 1.12);
        else
            zoom (std::pow (1.25, d * 4.0), pos.x);
    }
    else if (e.mods.isShiftDown() || std::abs (w.deltaX) > std::abs (w.deltaY))
    {
        const float d = std::abs (w.deltaX) > std::abs (w.deltaY) ? w.deltaX : w.deltaY;
        scrollBeats = juce::jmax (0.0, scrollBeats - d * 300.0 / ctx.pixelsPerBeat);
        updateScrollBars();
        ruler->repaint();
        lanes->repaint();
    }
    else
    {
        const int maxY = juce::jmax (0, contentHeight() - lanes->getHeight());
        scrollY = juce::jlimit (0, maxY, scrollY - juce::roundToInt (w.deltaY * 200.0f));
        layoutHeaders();
        updateScrollBars();
        lanes->repaint();
    }
}

void TracksArea::scrollToShowPlayhead()
{
    const int x = beatToX (ctx.engine.getPositionBeats());
    if (x < 0 || x > lanes->getWidth() - 20)
    {
        scrollBeats = juce::jmax (0.0, ctx.engine.getPositionBeats() - 2.0);
        updateScrollBars();
        ruler->repaint();
        lanes->repaint();
    }
}

void TracksArea::timerCallback()
{
    const int x = beatToX (ctx.engine.getPositionBeats());
    if (x != lastPlayheadX)
    {
        if (ctx.catchPlayhead && ctx.engine.isPlaying() && (x > lanes->getWidth() - 20 || x < 0))
        {
            scrollBeats = juce::jmax (0.0, ctx.engine.getPositionBeats() - 1.0);   // page with the playhead
            updateScrollBars();
            lanes->repaint();
        }
        else
        {
            lanes->repaint (lastPlayheadX - 2, 0, 5, lanes->getHeight());
            lanes->repaint (x - 2, 0, 5, lanes->getHeight());
        }
        ruler->repaint();
        lastPlayheadX = x;
    }
}

void TracksArea::projectChanged (bool structure)
{
    bool sameTracks = headers.size() == (int) ctx.project.tracks.size();
    for (int i = 0; sameTracks && i < headers.size(); ++i)
        sameTracks = headers[i]->track() == ctx.project.tracks[(size_t) i].get();
    if (! sameTracks)
        rebuildHeaders();
    else
        for (auto* h : headers)
            h->refresh();
    if (structure)
    {
        // Track snap "Bar" with the time signature.
        if (snapBox.getSelectedId() == 1)
            ctx.snapBeats = ctx.project.beatsPerBar();
        updateScrollBars();
    }
    ruler->repaint();
    lanes->repaint();
    repaint (0, toolbarHeight, headerWidth, rulerHeight);
}

void TracksArea::changeListenerCallback (juce::ChangeBroadcaster*)
{
    for (auto* h : headers)
        h->repaint();
    lanes->repaint();
    updateToolButtons();
}

void TracksArea::updateToolButtons()
{
    pointerTool.setToggleState (ctx.tool == EditorContext::Tool::pointer, juce::dontSendNotification);
    pencilTool.setToggleState (ctx.tool == EditorContext::Tool::pencil, juce::dontSendNotification);
    scissorsTool.setToggleState (ctx.tool == EditorContext::Tool::scissors, juce::dontSendNotification);
    eraserTool.setToggleState (ctx.tool == EditorContext::Tool::eraser, juce::dontSendNotification);
}

void TracksArea::showMenu (int which, juce::Component& target)
{
    juce::PopupMenu m;
    auto* cm = &commands;
    if (which == 0)
    {
        for (int id : { CommandIDs::undo, CommandIDs::redo })
            m.addCommandItem (cm, id);
        m.addSeparator();
        for (int id : { CommandIDs::selectAll, CommandIDs::deleteSelection, CommandIDs::splitAtPlayhead,
                        CommandIDs::repeatRegion, CommandIDs::muteRegion })
            m.addCommandItem (cm, id);
    }
    else if (which == 1)
    {
        for (int id : { CommandIDs::cycleToSelection, CommandIDs::newAudioTrack, CommandIDs::newInstrumentTrack,
                        CommandIDs::deleteTrack })
            m.addCommandItem (cm, id);
    }
    else
    {
        for (int id : { CommandIDs::toggleInspector, CommandIDs::toggleMixer, CommandIDs::togglePianoRoll,
                        CommandIDs::zoomIn, CommandIDs::zoomOut })
            m.addCommandItem (cm, id);
        m.addSeparator();
        m.addItem ("Track Height: Small", [this] { zoomVertical (44.0 / ctx.trackHeight); });
        m.addItem ("Track Height: Medium", [this] { zoomVertical (58.0 / ctx.trackHeight); });
        m.addItem ("Track Height: Large", [this] { zoomVertical (90.0 / ctx.trackHeight); });
    }
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&target));
}

void TracksArea::filesDropped (const juce::StringArray& files, int x, int y)
{
    const auto lanePos = lanes->getLocalPoint (this, juce::Point<int> (x, y));
    const double beat = lanes->getLocalBounds().contains (lanePos) ? juce::jmax (0.0, ctx.snap (xToBeat (lanePos.x))) : 0.0;
    Track* target = nullptr;
    if (lanes->getLocalBounds().contains (lanePos))
        if (const int ti = trackIndexAtY (lanePos.y); ti >= 0)
            target = ctx.project.tracks[(size_t) ti].get();
    if (ctx.importFiles)
        ctx.importFiles (files, beat, target);
}

} // namespace thinkin
