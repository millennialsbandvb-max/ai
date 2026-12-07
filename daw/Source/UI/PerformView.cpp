#include "PerformView.h"
#include "../Dmx/DmxOutput.h"

namespace thinkin
{

namespace
{
    // Faders: 0.75 of the travel is 0 dB, the top is +6 dB, as on a channel strip.
    float faderToDb (float v)
    {
        if (v <= 0.001f)
            return -96.0f;
        return juce::jlimit (-96.0f, 6.0f, 40.0f * std::log10 (v / 0.75f));
    }
    float dbToFader (float db)
    {
        if (db <= -95.0f)
            return 0.0f;
        return juce::jlimit (0.0f, 1.0f, 0.75f * std::pow (10.0f, db / 40.0f));
    }

    juce::String noteName (int n) { return juce::MidiMessage::getMidiNoteName (n, true, true, 3); }

    const juce::Colour layerColours[] = { juce::Colour (0xff5a9be0), juce::Colour (0xffe0a03c), juce::Colour (0xff6cc070),
                                          juce::Colour (0xffc46fd0), juce::Colour (0xffe06a5a), juce::Colour (0xff4fc6c0) };

    juce::AudioProcessorParameter* parameterFor (Track& t, const ControlTarget& target)
    {
        auto& slot = target.slot < 0 ? t.processors->instrument
                                     : t.processors->inserts[juce::jlimit (0, TrackProcessors::numInserts - 1, target.slot)];
        if (slot.processor == nullptr)
            return nullptr;
        auto& params = slot.processor->getParameters();
        return target.parameter < params.size() ? params[target.parameter] : nullptr;
    }
}

//==============================================================================
// The screen controls: knobs, faders, buttons and a keyboard.
class PerformView::Workspace : public juce::Component
{
public:
    Workspace (PerformView& o, EditorContext& c, juce::MidiKeyboardState& state)
        : owner (o), ctx (c), keyboard (state, juce::MidiKeyboardComponent::horizontalKeyboard)
    {
        keyboard.setAvailableRange (21, 108);
        keyboard.setMouseClickGrabsKeyboardFocus (false);
        keyboard.setWantsKeyboardFocus (false);
        keyboard.setColour (juce::MidiKeyboardComponent::keyDownOverlayColourId, juce::Colour (0xff5a9be0));
        addAndMakeVisible (keyboard);
    }

    void resized() override
    {
        keyboard.setVisible (false);
        for (auto& c : ctx.project.concert.controls)
            if (c.kind == ScreenControl::Kind::keyboard)
            {
                auto r = toPixels (c.bounds);
                keyboard.setBounds (r);
                keyboard.setKeyWidth (juce::jmax (6.0f, (float) r.getWidth() / 52.0f));
                keyboard.setVisible (true);
                keyboard.setInterceptsMouseClicks (owner.getMode() != Mode::layout, false);
                break;
            }
    }

    juce::Rectangle<int> toPixels (juce::Rectangle<float> b) const
    {
        const auto area = getLocalBounds().toFloat();
        return juce::Rectangle<float> (area.getX() + b.getX() * area.getWidth(), area.getY() + b.getY() * area.getHeight(),
                                       b.getWidth() * area.getWidth(), b.getHeight() * area.getHeight()).toNearestInt();
    }

    void paint (juce::Graphics& g) override
    {
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff2b2b30), 0, 0, juce::Colour (0xff1d1d21), 0, (float) getHeight(), false));
        g.fillAll();
        const bool layout = owner.getMode() == Mode::layout;
        if (layout)
        {
            g.setColour (juce::Colours::white.withAlpha (0.04f));
            for (int x = 0; x < getWidth(); x += 20) g.drawVerticalLine (x, 0, (float) getHeight());
            for (int y = 0; y < getHeight(); y += 20) g.drawHorizontalLine (y, 0, (float) getWidth());
        }
        for (auto& c : ctx.project.concert.controls)
            paintControl (g, c, layout);
    }

    void paintControl (juce::Graphics& g, ScreenControl& c, bool layout)
    {
        const auto r = toPixels (c.bounds).toFloat();
        const bool selected = c.id == owner.selectedControlId && owner.getMode() != Mode::perform;
        const auto target = owner.targetFor (c);
        const bool mapped = target.kind != ControlTarget::Kind::none;
        const auto accent = mapped ? juce::Colour (0xff5a9be0) : theme::textDim;
        auto body = r.reduced (2.0f);
        auto labelArea = body.removeFromBottom (16.0f);

        switch (c.kind)
        {
            case ScreenControl::Kind::knob:
            {
                const float s = juce::jmin (body.getWidth(), body.getHeight()) - 4.0f;
                auto k = body.withSizeKeepingCentre (s, s);
                g.setColour (juce::Colour (0xff141416));
                g.fillEllipse (k);
                const float a0 = juce::MathConstants<float>::pi * 1.25f, a1 = juce::MathConstants<float>::pi * 2.75f;
                juce::Path track, value;
                track.addCentredArc (k.getCentreX(), k.getCentreY(), s * 0.42f, s * 0.42f, 0, a0, a1, true);
                value.addCentredArc (k.getCentreX(), k.getCentreY(), s * 0.42f, s * 0.42f, 0, a0, a0 + (a1 - a0) * c.value, true);
                g.setColour (theme::panelLight);
                g.strokePath (track, juce::PathStrokeType (3.0f));
                g.setColour (accent);
                g.strokePath (value, juce::PathStrokeType (3.0f));
                const float ang = a0 + (a1 - a0) * c.value;
                g.setColour (theme::text);
                g.drawLine (k.getCentreX(), k.getCentreY(), k.getCentreX() + std::sin (ang) * s * 0.3f,
                            k.getCentreY() - std::cos (ang) * s * 0.3f, 2.0f);
                break;
            }
            case ScreenControl::Kind::fader:
            {
                auto t = body.withSizeKeepingCentre (6.0f, body.getHeight() - 10.0f);
                g.setColour (juce::Colour (0xff111113));
                g.fillRoundedRectangle (t, 3.0f);
                g.setColour (accent.withAlpha (0.8f));
                g.fillRoundedRectangle (t.withTop (t.getBottom() - t.getHeight() * c.value), 3.0f);
                const float y = t.getBottom() - t.getHeight() * c.value;
                auto cap = juce::Rectangle<float> (juce::jmin (34.0f, body.getWidth() - 4.0f), 14.0f).withCentre ({ t.getCentreX(), y });
                g.setColour (juce::Colour (0xffb9b9be));
                g.fillRoundedRectangle (cap, 2.0f);
                g.setColour (juce::Colour (0xff303034));
                g.drawHorizontalLine ((int) cap.getCentreY(), cap.getX() + 3.0f, cap.getRight() - 3.0f);
                break;
            }
            case ScreenControl::Kind::button:
            {
                auto b = body.reduced (2.0f);
                const bool on = c.value > 0.5f;
                g.setColour (on ? accent : juce::Colour (0xff3a3a3f));
                g.fillRoundedRectangle (b, 4.0f);
                g.setColour (theme::outline);
                g.drawRoundedRectangle (b, 4.0f, 1.0f);
                break;
            }
            case ScreenControl::Kind::keyboard:
                break;
        }
        if (c.kind != ScreenControl::Kind::keyboard)
        {
            g.setColour (theme::text);
            g.setFont (theme::font (11.0f));
            g.drawFittedText (c.label, labelArea.toNearestInt(), juce::Justification::centred, 1);
            if (owner.getMode() != Mode::perform && mapped && r.getHeight() > 60.0f)
            {
                g.setColour (theme::textDim);
                g.setFont (theme::font (9.0f));
                g.drawFittedText (target.describe(), r.withHeight (12.0f).toNearestInt(), juce::Justification::centred, 1);
            }
        }
        if (layout || selected)
        {
            g.setColour (selected ? theme::selection : juce::Colours::white.withAlpha (0.25f));
            g.drawRect (r, selected ? 1.5f : 1.0f);
            if (layout)
                g.fillRect (r.getRight() - 6.0f, r.getBottom() - 6.0f, 6.0f, 6.0f);
        }
        if (c.id == owner.learningControlId)
        {
            g.setColour (theme::record.withAlpha (0.35f));
            g.fillRect (r);
            g.setColour (theme::text);
            g.setFont (theme::font (10.0f, true));
            g.drawText ("Move a control", r.toNearestInt(), juce::Justification::centred);
        }
        if (c.midiCC >= 0 && owner.getMode() == Mode::layout)
        {
            g.setColour (theme::cycleOn);
            g.setFont (theme::font (9.0f));
            g.drawText ("CC " + juce::String (c.midiCC), r.reduced (3.0f).toNearestInt(), juce::Justification::topLeft);
        }
    }

    ScreenControl* controlAt (juce::Point<int> p)
    {
        auto& cs = ctx.project.concert.controls;
        for (auto it = cs.rbegin(); it != cs.rend(); ++it)
            if (toPixels (it->bounds).contains (p))
                return &*it;
        return nullptr;
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        auto* c = controlAt (e.getPosition());
        dragId = c != nullptr ? c->id : juce::String();
        if (c == nullptr)
        {
            owner.showControlInspector ({});
            return;
        }
        owner.showControlInspector (c->id);
        if (e.mods.isPopupMenu())
        {
            showMenu (*c);
            return;
        }
        startBounds = c->bounds;
        startValue = c->value;
        resizing = owner.getMode() == Mode::layout
                   && toPixels (c->bounds).getBottomRight().getDistanceFrom (e.getPosition()) < 12;
        if (owner.getMode() != Mode::layout && c->kind == ScreenControl::Kind::button)
        {
            const auto kind = owner.targetFor (*c).kind;
            const bool momentary = kind == ControlTarget::Kind::nextPatch || kind == ControlTarget::Kind::previousPatch
                                || kind == ControlTarget::Kind::playStop;
            c->value = momentary ? 1.0f : (c->value > 0.5f ? 0.0f : 1.0f);
            owner.applyControl (*c, false);
            repaint();
        }
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        auto* c = find (dragId);
        if (c == nullptr || e.mods.isPopupMenu())
            return;
        const auto area = getLocalBounds().toFloat();
        if (owner.getMode() == Mode::layout)
        {
            const float dx = (float) e.getDistanceFromDragStartX() / area.getWidth();
            const float dy = (float) e.getDistanceFromDragStartY() / area.getHeight();
            auto snap = [] (float v) { return std::round (v * 100.0f) / 100.0f; };
            if (resizing)
                c->bounds = startBounds.withSize (juce::jmax (0.03f, snap (startBounds.getWidth() + dx)),
                                                  juce::jmax (0.05f, snap (startBounds.getHeight() + dy)));
            else
                c->bounds = startBounds.withPosition (juce::jlimit (0.0f, 1.0f - startBounds.getWidth(), snap (startBounds.getX() + dx)),
                                                      juce::jlimit (0.0f, 1.0f - startBounds.getHeight(), snap (startBounds.getY() + dy)));
            ctx.project.markDirty();
            resized();
            repaint();
            return;
        }
        if (c->kind == ScreenControl::Kind::knob || c->kind == ScreenControl::Kind::fader)
        {
            const float range = c->kind == ScreenControl::Kind::fader ? (float) toPixels (c->bounds).getHeight() : 150.0f;
            c->value = juce::jlimit (0.0f, 1.0f, startValue - (float) e.getDistanceFromDragStartY() / range);
            owner.applyControl (*c, false);
            repaint();
        }
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        if (auto* c = find (dragId))
            if (c->kind == ScreenControl::Kind::button && owner.getMode() != Mode::layout)
            {
                const auto kind = owner.targetFor (*c).kind;
                if (kind == ControlTarget::Kind::nextPatch || kind == ControlTarget::Kind::previousPatch
                    || kind == ControlTarget::Kind::playStop)
                {
                    c->value = 0.0f;
                    repaint();
                }
            }
        resizing = false;
    }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        // Double-click a fader or knob: back to its default (0 dB, centre).
        if (owner.getMode() == Mode::layout)
            return;
        if (auto* c = controlAt (e.getPosition()))
            if (c->kind == ScreenControl::Kind::knob || c->kind == ScreenControl::Kind::fader)
            {
                c->value = c->kind == ScreenControl::Kind::fader ? 0.75f : 0.5f;
                owner.applyControl (*c, false);
                repaint();
            }
    }

    void showMenu (ScreenControl& c)
    {
        juce::PopupMenu m;
        m.addSectionHeader (c.label);
        m.addItem (1, "Learn Hardware Assignment");
        m.addItem (2, "Clear Hardware Assignment", c.midiCC >= 0);
        m.addSeparator();
        m.addItem (3, "Map to...");
        m.addItem (4, "Unmap", owner.targetFor (c).kind != ControlTarget::Kind::none);
        m.addSeparator();
        m.addItem (5, "Rename...");
        m.addItem (6, "Delete", c.kind != ScreenControl::Kind::keyboard);
        const auto id = c.id;
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition(),
                         [this, id] (int r) { owner.handleControlMenu (id, r); });
    }

    ScreenControl* find (const juce::String& id)
    {
        for (auto& c : ctx.project.concert.controls)
            if (c.id == id)
                return &c;
        return nullptr;
    }

    PerformView& owner;
    EditorContext& ctx;
    juce::MidiKeyboardComponent keyboard;
    juce::String dragId;
    juce::Rectangle<float> startBounds;
    float startValue = 0.0f;
    bool resizing = false;
};

//==============================================================================
// Sets and patches, as in MainStage's Patch List.
class PerformView::PatchList : public juce::Component, private juce::ListBoxModel
{
public:
    PatchList (PerformView& o, EditorContext& c) : owner (o), ctx (c)
    {
        title.setText ("Patch List", juce::dontSendNotification);
        title.setFont (theme::font (13.0f, true));
        addAndMakeVisible (title);
        addAndMakeVisible (addButton);
        addButton.setTooltip ("New Patch (Ctrl+N in MainStage) or New Set");
        addButton.onClick = [this]
        {
            juce::PopupMenu m;
            m.addItem (1, "New Patch");
            m.addItem (2, "New Set");
            m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&addButton), [this] (int r)
            {
                if (r == 1) owner.addPatch();
                if (r == 2) owner.addSet();
            });
        };
        list.setModel (this);
        list.setRowHeight (24);
        list.setColour (juce::ListBox::backgroundColourId, theme::panel);
        list.setWantsKeyboardFocus (false);
        addAndMakeVisible (list);
    }

    struct Row { int set = -1, patch = -1; };
    std::vector<Row> rows;

    void refresh()
    {
        rows.clear();
        auto& sets = ctx.project.concert.sets;
        for (int s = 0; s < (int) sets.size(); ++s)
        {
            rows.push_back ({ s, -1 });
            for (int p = 0; p < (int) sets[(size_t) s].patches.size(); ++p)
                rows.push_back ({ s, p });
        }
        list.updateContent();
        list.repaint();
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (4);
        auto top = r.removeFromTop (24);
        addButton.setBounds (top.removeFromRight (28));
        title.setBounds (top);
        r.removeFromTop (4);
        list.setBounds (r);
    }

    void paint (juce::Graphics& g) override { g.fillAll (theme::panel); }

    int getNumRows() override { return (int) rows.size(); }

    Patch* patchFor (int row)
    {
        if (row < 0 || row >= (int) rows.size() || rows[(size_t) row].patch < 0)
            return nullptr;
        auto& set = ctx.project.concert.sets[(size_t) rows[(size_t) row].set];
        return &set.patches[(size_t) rows[(size_t) row].patch];
    }

    void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool) override
    {
        if (row >= (int) rows.size())
            return;
        auto& rw = rows[(size_t) row];
        auto& set = ctx.project.concert.sets[(size_t) rw.set];
        if (rw.patch < 0)
        {
            g.setColour (theme::panelLight);
            g.fillRect (0, 0, w, h);
            g.setColour (theme::textDim);
            g.setFont (theme::font (12.0f, true));
            g.drawText (set.name.toUpperCase(), 8, 0, w - 12, h, juce::Justification::centredLeft);
            return;
        }
        auto& p = set.patches[(size_t) rw.patch];
        const bool active = p.id == ctx.project.concert.activePatchId;
        if (active)
        {
            g.setColour (juce::Colour (0xff3d6fb0));
            g.fillRect (0, 0, w, h);
        }
        int number = 0;
        for (auto* q : ctx.project.concert.allPatches())
        {
            ++number;
            if (q == &p)
                break;
        }
        g.setColour (active ? juce::Colours::white : theme::textDim);
        g.setFont (theme::font (11.0f));
        g.drawText (juce::String (number), 6, 0, 22, h, juce::Justification::centredRight);
        g.setColour (active ? juce::Colours::white : theme::text);
        g.setFont (theme::font (13.0f));
        g.drawText (p.name, 34, 0, w - 40, h, juce::Justification::centredLeft);
    }

    void listBoxItemClicked (int row, const juce::MouseEvent& e) override
    {
        if (row < 0 || row >= (int) rows.size())
            return;
        auto& rw = rows[(size_t) row];
        if (e.mods.isPopupMenu())
        {
            showMenu (row);
            return;
        }
        if (auto* p = patchFor (row))
            owner.selectPatch (p->id);
        else if (auto& set = ctx.project.concert.sets[(size_t) rw.set]; ! set.patches.empty())
            owner.selectPatch (set.patches.front().id);
    }

    void listBoxItemDoubleClicked (int row, const juce::MouseEvent&) override { rename (row); }

    void rename (int row)
    {
        if (row < 0 || row >= (int) rows.size())
            return;
        auto rw = rows[(size_t) row];
        auto& set = ctx.project.concert.sets[(size_t) rw.set];
        const auto current = rw.patch < 0 ? set.name : set.patches[(size_t) rw.patch].name;
        auto* w = new juce::AlertWindow (rw.patch < 0 ? "Rename Set" : "Rename Patch", {}, juce::MessageBoxIconType::NoIcon);
        w->addTextEditor ("name", current);
        w->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
        w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
        juce::Component::SafePointer<PatchList> safe (this);
        w->enterModalState (true, juce::ModalCallbackFunction::create ([safe, w, rw] (int r)
        {
            const auto text = w->getTextEditorContents ("name").trim();
            if (safe == nullptr || r != 1 || text.isEmpty())
                return;
            auto& c = safe->ctx.project.concert;
            if (rw.set >= (int) c.sets.size())
                return;
            safe->ctx.project.beginEdit ("Rename");
            auto& s = c.sets[(size_t) rw.set];
            if (rw.patch < 0)
                s.name = text;
            else if (rw.patch < (int) s.patches.size())
                s.patches[(size_t) rw.patch].name = text;
            safe->ctx.project.changed (true);
        }), true);
    }

    void showMenu (int row)
    {
        auto rw = rows[(size_t) row];
        juce::PopupMenu m;
        m.addItem (1, "Rename...");
        m.addItem (2, rw.patch < 0 ? "Delete Set" : "Delete Patch");
        if (rw.patch >= 0)
        {
            m.addItem (3, "Duplicate Patch");
            juce::PopupMenu pc;
            auto* p = patchFor (row);
            pc.addItem (200, "By Position", true, p->programChange < 0);
            for (int i = 0; i < 128; ++i)
                pc.addItem (201 + i, juce::String (i), true, p->programChange == i);
            m.addSubMenu ("Program Change", pc);
        }
        m.addSeparator();
        m.addItem (4, "New Patch");
        m.addItem (5, "New Set");
        m.showMenuAsync (juce::PopupMenu::Options(), [this, rw, row] (int r)
        {
            auto& c = ctx.project.concert;
            if (rw.set >= (int) c.sets.size())
                return;
            auto& set = c.sets[(size_t) rw.set];
            if (r == 1)
                rename (row);
            else if (r == 2)
            {
                ctx.project.beginEdit (rw.patch < 0 ? "Delete Set" : "Delete Patch");
                if (rw.patch < 0)
                {
                    std::vector<juce::String> ids;
                    for (auto& p : set.patches)
                        ids.push_back (p.id);
                    for (auto& id : ids)
                        ctx.project.removePatch (id);
                    c.sets.erase (c.sets.begin() + rw.set);
                }
                else if (rw.patch < (int) set.patches.size())
                    ctx.project.removePatch (set.patches[(size_t) rw.patch].id);
                owner.ensureConcert();
                owner.selectPatch (c.activePatchId, false);
                ctx.project.changed (true);
            }
            else if (r == 3 && rw.patch < (int) set.patches.size())
            {
                ctx.project.beginEdit ("Duplicate Patch");
                const Patch original = set.patches[(size_t) rw.patch];
                Patch copy = original;
                copy.id = Project::newId();
                copy.name = original.name + " copy";
                copy.strips.clear();
                copy.programChange = -1;
                // New strips with the same settings (instruments start as the default synth).
                for (auto& sid : original.strips)
                    if (auto* src = ctx.project.findTrack (sid))
                    {
                        auto& t = ctx.project.addPatchStrip (copy, src->type);
                        t.name = src->name;
                        t.volumeDb = src->volumeDb;
                        t.pan = src->pan;
                        t.lowKey = src->lowKey;
                        t.highKey = src->highKey;
                        t.transpose = src->transpose;
                        t.output = src->output;
                        t.inputChannel = src->inputChannel;
                        t.stereoInput = src->stereoInput;
                        t.pushToLive();
                    }
                set.patches.insert (set.patches.begin() + rw.patch + 1, copy);
                owner.selectPatch (copy.id, false);
                ctx.project.changed (true);
            }
            else if (r == 4)
                owner.addPatch();
            else if (r == 5)
                owner.addSet();
            else if (r >= 200 && r <= 328 && rw.patch < (int) set.patches.size())
            {
                set.patches[(size_t) rw.patch].programChange = r - 201;
                ctx.project.markDirty();
            }
        });
    }

private:
    PerformView& owner;
    EditorContext& ctx;
    juce::Label title;
    juce::TextButton addButton { "+" };
    juce::ListBox list;
};

//==============================================================================
// Splits and layers: one bar per channel strip over the keyboard range. Drag
// the ends to set the key range, drag the middle to move it.
class PerformView::LayerEditor : public juce::Component
{
public:
    LayerEditor (PerformView& o, EditorContext& c) : owner (o), ctx (c) {}

    static constexpr int lowest = 21, highest = 108, rowHeight = 18, keysHeight = 16;

    std::vector<Track*> strips()
    {
        std::vector<Track*> out;
        if (auto* p = ctx.project.concert.findPatch (ctx.project.concert.activePatchId))
            for (auto& id : p->strips)
                if (auto* t = ctx.project.findTrack (id); t != nullptr && t->type == Track::Type::instrument)
                    out.push_back (t);
        return out;
    }

    int preferredHeight() { return keysHeight + 4 + juce::jmax (1, (int) strips().size()) * (rowHeight + 2); }

    float xFor (int key) const
    {
        const float w = (float) getWidth() - 70.0f;
        return 70.0f + w * (float) (key - lowest) / (float) (highest - lowest + 1);
    }
    int keyAt (float x) const
    {
        const float w = (float) getWidth() - 70.0f;
        return juce::jlimit (0, 127, lowest + (int) std::floor ((x - 70.0f) / w * (float) (highest - lowest + 1)));
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (theme::panel);
        // A strip of keys along the top.
        for (int k = lowest; k <= highest; ++k)
        {
            const bool black = juce::MidiMessage::isMidiNoteBlack (k);
            g.setColour (black ? juce::Colour (0xff222225) : juce::Colour (0xffd6d6da));
            g.fillRect (juce::Rectangle<float> (xFor (k), 0.0f, xFor (k + 1) - xFor (k) - 0.5f, (float) keysHeight));
            if (k % 12 == 0)
            {
                g.setColour (theme::textDim);
                g.setFont (theme::font (9.0f));
                g.drawText (noteName (k), juce::Rectangle<float> (xFor (k) - 40.0f, 0.0f, 38.0f, (float) keysHeight).toNearestInt(),
                            juce::Justification::centredRight);
            }
        }
        g.setColour (theme::textDim);
        g.setFont (theme::font (10.0f, true));
        g.drawText ("Layers", 4, 0, 62, keysHeight, juce::Justification::centredLeft);
        auto list = strips();
        for (int i = 0; i < (int) list.size(); ++i)
        {
            auto* t = list[(size_t) i];
            const float y = (float) (keysHeight + 4 + i * (rowHeight + 2));
            g.setColour (theme::text);
            g.setFont (theme::font (11.0f));
            g.drawFittedText (t->name, 4, (int) y, 62, rowHeight, juce::Justification::centredLeft, 1);
            const auto colour = layerColours[(size_t) i % std::size (layerColours)];
            auto bar = juce::Rectangle<float> (xFor (juce::jmax (lowest, t->lowKey)), y,
                                               xFor (juce::jmin (highest, t->highKey) + 1) - xFor (juce::jmax (lowest, t->lowKey)),
                                               (float) rowHeight);
            g.setColour (colour.withAlpha (0.75f));
            g.fillRoundedRectangle (bar, 3.0f);
            g.setColour (juce::Colours::white);
            g.setFont (theme::font (10.0f));
            juce::String text = noteName (t->lowKey) + " - " + noteName (t->highKey);
            if (t->transpose != 0)
                text << "   " << (t->transpose > 0 ? "+" : "") << t->transpose << " st";
            g.drawFittedText (text, bar.reduced (4.0f, 0.0f).toNearestInt(), juce::Justification::centredLeft, 1);
        }
        if (list.empty())
        {
            g.setColour (theme::textDim);
            g.drawText ("Add a Software Instrument channel strip to play this patch.", getLocalBounds().withTrimmedTop (keysHeight),
                        juce::Justification::centred);
        }
    }

    Track* rowAt (int y, int& index)
    {
        index = (y - keysHeight - 4) / (rowHeight + 2);
        auto list = strips();
        return y >= keysHeight + 4 && index >= 0 && index < (int) list.size() ? list[(size_t) index] : nullptr;
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        int index = 0;
        auto* t = rowAt (e.y, index);
        dragId = t != nullptr ? t->id : juce::String();
        if (t == nullptr)
            return;
        if (e.mods.isPopupMenu())
        {
            showMenu (*t);
            dragId = {};
            return;
        }
        ctx.project.beginEdit ("Change Key Range");
        startLow = t->lowKey;
        startHigh = t->highKey;
        const float lx = xFor (t->lowKey), hx = xFor (t->highKey + 1);
        dragWhat = std::abs ((float) e.x - lx) < 6.0f ? 1 : std::abs ((float) e.x - hx) < 6.0f ? 2 : 0;
        startKey = keyAt ((float) e.x);
    }

    void mouseMove (const juce::MouseEvent& e) override
    {
        int index = 0;
        auto* t = rowAt (e.y, index);
        bool edge = t != nullptr && (std::abs ((float) e.x - xFor (t->lowKey)) < 6.0f || std::abs ((float) e.x - xFor (t->highKey + 1)) < 6.0f);
        setMouseCursor (edge ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor);
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        auto* t = ctx.project.findTrack (dragId);
        if (t == nullptr)
            return;
        const int key = keyAt ((float) e.x);
        if (dragWhat == 1)
            t->lowKey = juce::jlimit (0, t->highKey, key);
        else if (dragWhat == 2)
            t->highKey = juce::jlimit (t->lowKey, 127, key);
        else
        {
            const int d = juce::jlimit (-startLow, 127 - startHigh, key - startKey);
            t->lowKey = startLow + d;
            t->highKey = startHigh + d;
        }
        ctx.project.changed (false);
        repaint();
    }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        int index = 0;
        if (auto* t = rowAt (e.y, index))
        {
            ctx.project.beginEdit ("Change Key Range");
            t->lowKey = 0;
            t->highKey = 127;
            ctx.project.changed (false);
            repaint();
        }
    }

    void showMenu (Track& t)
    {
        juce::PopupMenu m, range, transpose;
        range.addItem (1, "Full Keyboard");
        range.addItem (2, "Lower Split (below C3)");
        range.addItem (3, "Upper Split (C3 and above)");
        range.addItem (4, "Set Low Key from Next Note Played");
        range.addItem (5, "Set High Key from Next Note Played");
        for (int st : { -24, -12, -7, -5, -2, -1, 0, 1, 2, 5, 7, 12, 24 })
            transpose.addItem (1000 + st + 100, (st > 0 ? "+" : "") + juce::String (st) + " semitones", true, t.transpose == st);
        m.addSubMenu ("Key Range", range);
        m.addSubMenu ("Transpose", transpose);
        const auto id = t.id;
        m.showMenuAsync (juce::PopupMenu::Options(), [this, id] (int r)
        {
            auto* tr = ctx.project.findTrack (id);
            if (tr == nullptr || r == 0)
                return;
            ctx.project.beginEdit ("Change Layer");
            if (r == 1) { tr->lowKey = 0; tr->highKey = 127; }
            if (r == 2) { tr->lowKey = 0; tr->highKey = 59; }
            if (r == 3) { tr->lowKey = 60; tr->highKey = 127; }
            if (r == 4 || r == 5) { learnStrip = id; learnHigh = r == 5; }
            if (r >= 1000)
                tr->transpose = r - 1100;
            ctx.project.changed (false);
            repaint();
        });
    }

    // Set Low/High Key from the next note played.
    void notePlayed (int note)
    {
        if (learnStrip.isEmpty())
            return;
        if (auto* t = ctx.project.findTrack (learnStrip))
        {
            if (learnHigh) t->highKey = juce::jmax (t->lowKey, note);
            else           t->lowKey = juce::jmin (t->highKey, note);
            ctx.project.changed (false);
        }
        learnStrip = {};
        repaint();
    }

    PerformView& owner;
    EditorContext& ctx;
    juce::String dragId, learnStrip;
    bool learnHigh = false;
    int dragWhat = 0, startLow = 0, startHigh = 127, startKey = 0;
};

//==============================================================================
// The active patch's channel strips, with the layer editor above them.
class PerformView::StripsArea : public juce::Component
{
public:
    StripsArea (PerformView& o, EditorContext& c) : owner (o), ctx (c), layers (o, c)
    {
        addAndMakeVisible (layers);
        addAndMakeVisible (viewport);
        viewport.setViewedComponent (&content, false);
        viewport.setScrollBarsShown (false, true);
        content.addAndMakeVisible (addStrip);
        addStrip.setTooltip ("New Channel Strip");
        addStrip.onClick = [this]
        {
            juce::PopupMenu m;
            m.addItem (1, "Software Instrument");
            m.addItem (2, "Audio (live input)");
            m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&addStrip), [this] (int r)
            {
                auto* p = ctx.project.concert.findPatch (ctx.project.concert.activePatchId);
                if (p == nullptr || r == 0)
                    return;
                ctx.project.beginEdit ("New Channel Strip");
                ctx.project.addPatchStrip (*p, r == 1 ? Track::Type::instrument : Track::Type::audio);
                owner.selectPatch (p->id, false);   // makes the new strip play
                ctx.project.changed (true);
            });
        };
    }

    void refresh()
    {
        std::vector<juce::String> ids;
        if (auto* p = ctx.project.concert.findPatch (ctx.project.concert.activePatchId))
            ids = p->strips;
        bool same = ids.size() == stripViews.size();
        for (size_t i = 0; same && i < ids.size(); ++i)
            same = stripViews[i]->getTrackId() == ids[i];
        if (! same)
        {
            stripViews.clear();
            removeButtons.clear();
            for (auto& id : ids)
            {
                if (ctx.project.findTrack (id) == nullptr)
                    continue;
                auto s = std::make_unique<ChannelStrip> (ctx, id);
                content.addAndMakeVisible (*s);
                stripViews.push_back (std::move (s));
                auto b = std::make_unique<juce::TextButton> ("Remove");
                b->setTooltip ("Delete this channel strip from the patch");
                b->onClick = [this, id]
                {
                    if (auto* p = ctx.project.concert.findPatch (ctx.project.concert.activePatchId))
                    {
                        ctx.project.beginEdit ("Delete Channel Strip");
                        if (auto* t = ctx.project.findTrack (id))
                            ctx.closeWindowsForTrack (*t);
                        ctx.project.removePatchStrip (*p, id);
                        ctx.project.changed (true);
                    }
                };
                content.addAndMakeVisible (*b);
                removeButtons.push_back (std::move (b));
            }
        }
        else
            for (auto& s : stripViews)
                s->refresh();
        layers.repaint();
        resized();
    }

    void resized() override
    {
        auto r = getLocalBounds();
        layers.setBounds (r.removeFromTop (layers.preferredHeight()));
        r.removeFromTop (4);
        viewport.setBounds (r);
        const int h = juce::jmax (200, r.getHeight() - (viewport.isHorizontalScrollBarShown() ? 10 : 0));
        int x = 4;
        for (size_t i = 0; i < stripViews.size(); ++i)
        {
            stripViews[i]->setBounds (x, 0, ChannelStrip::preferredWidth, h - 24);
            removeButtons[i]->setBounds (x + 4, h - 22, ChannelStrip::preferredWidth - 8, 20);
            x += ChannelStrip::preferredWidth + 4;
        }
        addStrip.setBounds (x + 4, 8, 36, 36);
        content.setSize (x + 48, h);
    }

    void paint (juce::Graphics& g) override { g.fillAll (theme::window); }

    PerformView& owner;
    EditorContext& ctx;
    LayerEditor layers;
    juce::Viewport viewport;
    juce::Component content;
    juce::TextButton addStrip { "+" };
    std::vector<std::unique_ptr<ChannelStrip>> stripViews;
    std::vector<std::unique_ptr<juce::TextButton>> removeButtons;
};

//==============================================================================
PerformView::PerformView (EditorContext& c) : ctx (c)
{
    setWantsKeyboardFocus (true);
    workspace = std::make_unique<Workspace> (*this, ctx, keyboardState);
    patchList = std::make_unique<PatchList> (*this, ctx);
    strips = std::make_unique<StripsArea> (*this, ctx);
    addAndMakeVisible (*workspace);
    addAndMakeVisible (*patchList);
    addAndMakeVisible (*strips);
    keyboardState.addListener (this);

    for (auto* b : { &layoutButton, &editButton, &performButton })
    {
        b->setClickingTogglesState (false);
        b->setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff3d6fb0));
        addAndMakeVisible (*b);
    }
    layoutButton.onClick = [this] { setMode (Mode::layout); };
    editButton.onClick = [this] { setMode (Mode::edit); };
    performButton.onClick = [this] { setMode (Mode::perform); };
    layoutButton.setTooltip ("Layout: arrange the screen controls and assign hardware controls");
    editButton.setTooltip ("Edit: build patches and map screen controls");
    performButton.setTooltip ("Perform: full screen for the stage (Esc to leave)");
    exitButton.setTooltip ("Back to the tracks (Window > Open Main Window, Ctrl+1)");
    exitButton.onClick = [this] { if (onExit) onExit(); };
    addAndMakeVisible (exitButton);

    // ---- inspector
    for (auto* l : { &inspTitle, &controlTitle })
    {
        l->setFont (theme::font (13.0f, true));
        addAndMakeVisible (*l);
    }
    inspTitle.setText ("Patch", juce::dontSendNotification);
    for (auto* l : { &patchNameLabel, &tempoLabel, &markerLabel, &programLabel, &controlLabelLabel, &hardwareLabel,
                     &mappingLabel, &hardwareInfo, &mappingInfo })
    {
        l->setFont (theme::font (11.0f));
        l->setColour (juce::Label::textColourId, theme::textDim);
        addAndMakeVisible (*l);
    }
    hardwareInfo.setColour (juce::Label::textColourId, theme::text);
    mappingInfo.setColour (juce::Label::textColourId, theme::text);
    addAndMakeVisible (patchName);
    patchName.onReturnKey = patchName.onFocusLost = [this]
    {
        if (auto* p = ctx.project.concert.findPatch (ctx.project.concert.activePatchId))
            if (patchName.getText().trim().isNotEmpty() && patchName.getText() != p->name)
            {
                ctx.project.beginEdit ("Rename Patch");
                p->name = patchName.getText().trim();
                ctx.project.changed (true);
            }
    };
    tempo.setSliderStyle (juce::Slider::IncDecButtons);
    tempo.setRange (20.0, 300.0, 0.1);
    tempo.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 60, 22);
    addAndMakeVisible (tempo);
    addAndMakeVisible (changeTempo);
    addAndMakeVisible (startPlay);
    addAndMakeVisible (stopPlay);
    addAndMakeVisible (marker);
    addAndMakeVisible (program);
    auto patchEdit = [this] (std::function<void (Patch&)> f)
    {
        if (updating)
            return;
        if (auto* p = ctx.project.concert.findPatch (ctx.project.concert.activePatchId))
        {
            f (*p);
            ctx.project.markDirty();
            refreshInspector();
        }
    };
    tempo.onValueChange = [this, patchEdit] { patchEdit ([this] (Patch& p) { if (changeTempo.getToggleState()) p.tempo = tempo.getValue(); }); };
    changeTempo.onClick = [this, patchEdit] { patchEdit ([this] (Patch& p) { p.tempo = changeTempo.getToggleState() ? tempo.getValue() : 0.0; }); };
    startPlay.onClick = [this, patchEdit] { patchEdit ([this] (Patch& p) { p.startPlayback = startPlay.getToggleState(); if (p.startPlayback) p.stopPlayback = false; }); };
    stopPlay.onClick = [this, patchEdit] { patchEdit ([this] (Patch& p) { p.stopPlayback = stopPlay.getToggleState(); if (p.stopPlayback) p.startPlayback = false; }); };
    marker.onChange = [this, patchEdit] { patchEdit ([this] (Patch& p) { p.playbackMarker = marker.getSelectedId() - 2; }); };
    program.onChange = [this, patchEdit] { patchEdit ([this] (Patch& p) { p.programChange = program.getSelectedId() - 2; }); };
    startPlay.setTooltip ("Backing track: when this patch is chosen, the tracks start playing (from the marker, if set)");
    marker.setTooltip ("When this patch is chosen, the playhead jumps to this marker (the song's backing track)");

    addAndMakeVisible (controlLabel);
    controlLabel.onReturnKey = controlLabel.onFocusLost = [this]
    {
        for (auto& sc : ctx.project.concert.controls)
            if (sc.id == selectedControlId && sc.label != controlLabel.getText())
            {
                sc.label = controlLabel.getText();
                ctx.project.markDirty();
                workspace->repaint();
            }
    };
    for (auto* b : { &learnButton, &clearHardware, &mapButton, &addKnob, &addFader, &addButton, &deleteControl, &resetLayout })
        addAndMakeVisible (*b);
    addAndMakeVisible (patchOnly);
    learnButton.setClickingTogglesState (false);
    learnButton.onClick = [this] { handleControlMenu (selectedControlId, 1); };
    clearHardware.onClick = [this] { handleControlMenu (selectedControlId, 2); };
    mapButton.onClick = [this] { handleControlMenu (selectedControlId, 3); };
    deleteControl.onClick = [this] { handleControlMenu (selectedControlId, 6); };
    patchOnly.setTooltip ("Map this screen control for the current patch only (otherwise for every patch that does not map it)");
    patchOnly.onClick = [this]
    {
        auto* p = ctx.project.concert.findPatch (ctx.project.concert.activePatchId);
        if (p == nullptr || updating)
            return;
        for (auto& sc : ctx.project.concert.controls)
            if (sc.id == selectedControlId)
            {
                if (patchOnly.getToggleState())
                    p->mappings[sc.id] = sc.target;
                else
                    p->mappings.erase (sc.id);
            }
        ctx.project.markDirty();
        refreshInspector();
        workspace->repaint();
    };
    auto addControl = [this] (ScreenControl::Kind kind, juce::String name, float w, float h)
    {
        ScreenControl sc;
        sc.id = Project::newId();
        sc.kind = kind;
        sc.label = name;
        sc.bounds = { 0.4f, 0.3f, w, h };
        sc.value = kind == ScreenControl::Kind::fader ? 0.75f : kind == ScreenControl::Kind::knob ? 0.5f : 0.0f;
        ctx.project.concert.controls.push_back (sc);
        ctx.project.markDirty();
        showControlInspector (sc.id);
        workspace->resized();
        workspace->repaint();
    };
    addKnob.onClick = [addControl] { addControl (ScreenControl::Kind::knob, "Knob", 0.06f, 0.18f); };
    addFader.onClick = [addControl] { addControl (ScreenControl::Kind::fader, "Fader", 0.06f, 0.36f); };
    addButton.onClick = [addControl] { addControl (ScreenControl::Kind::button, "Button", 0.06f, 0.08f); };
    resetLayout.onClick = [this]
    {
        ctx.project.concert.addDefaultControls();
        ctx.project.markDirty();
        updateBlockedControllers();
        workspace->resized();
        workspace->repaint();
    };

    ctx.project.addListener (this);
    refresh();
    setMode (Mode::edit);
}

PerformView::~PerformView()
{
    keyboardState.removeListener (this);
    ctx.project.removeListener (this);
    if (active)
        ctx.engine.setPerformMode (false);
}

void PerformView::ensureConcert()
{
    auto& c = ctx.project.concert;
    if (c.controls.empty())
        c.addDefaultControls();
    if (c.sets.empty())
    {
        PatchSet set;
        set.id = Project::newId();
        set.name = "Set 1";
        c.sets.push_back (set);
    }
    if (c.allPatches().empty())
        ctx.project.addPatch (c.sets.front(), "Grand Piano");
    if (c.findPatch (c.activePatchId) == nullptr)
        c.activePatchId = c.allPatches().front()->id;
}

void PerformView::setActive (bool on)
{
    active = on;
    if (on)
    {
        ensureConcert();
        ctx.engine.setPerformMode (true);
        updateBlockedControllers();
        syncControlsToPatch();
        refresh();
        startTimerHz (30);
        grabKeyboardFocus();
    }
    else
    {
        stopTimer();
        ctx.engine.setPerformMode (false);
        ctx.engine.clearBlockedControllers();
        learningControlId = {};
    }
}

void PerformView::setMode (Mode m)
{
    mode = m;
    layoutButton.setToggleState (m == Mode::layout, juce::dontSendNotification);
    editButton.setToggleState (m == Mode::edit, juce::dontSendNotification);
    performButton.setToggleState (m == Mode::perform, juce::dontSendNotification);
    resized();
    workspace->resized();
    repaint();
    workspace->repaint();
    if (m == Mode::perform)
        grabKeyboardFocus();
    if (auto* parent = getParentComponent())
        parent->resized();   // Perform mode is full screen: the control bar goes
}

void PerformView::addSet()
{
    ctx.project.beginEdit ("New Set");
    PatchSet set;
    set.id = Project::newId();
    set.name = "Set " + juce::String ((int) ctx.project.concert.sets.size() + 1);
    ctx.project.concert.sets.push_back (set);
    auto& p = ctx.project.addPatch (ctx.project.concert.sets.back(), "Patch 1");
    selectPatch (p.id, false);
    ctx.project.changed (true);
}

void PerformView::addPatch()
{
    ensureConcert();
    ctx.project.beginEdit ("New Patch");
    auto& c = ctx.project.concert;
    // Into the set holding the active patch, after it.
    PatchSet* target = &c.sets.back();
    for (auto& s : c.sets)
        for (auto& p : s.patches)
            if (p.id == c.activePatchId)
                target = &s;
    int n = (int) c.allPatches().size() + 1;
    auto& p = ctx.project.addPatch (*target, "Patch " + juce::String (n));
    const auto id = p.id;
    selectPatch (id, false);
    ctx.project.changed (true);
}

void PerformView::selectPatch (const juce::String& patchId, bool runActions)
{
    auto& c = ctx.project.concert;
    auto* p = c.findPatch (patchId);
    if (p == nullptr)
        return;
    if (c.activePatchId != patchId)
        c.releasingPatchId = c.activePatchId;
    c.activePatchId = patchId;
    ctx.engine.setActivePatch (p);
    if (! p->strips.empty())
        ctx.selectedTrackId = p->strips.front();
    if (runActions)
    {
        // Backing tracks: the patch can set the tempo, move the playhead to a
        // marker (the song) and start or stop the tracks.
        if (p->tempo > 0.0 && std::abs (ctx.project.bpm - p->tempo) > 0.001)
        {
            ctx.project.bpm = p->tempo;
            ctx.project.changed (true);
        }
        if (p->playbackMarker >= 0 && p->playbackMarker < (int) ctx.project.markers.size())
            ctx.engine.setPositionBeats (ctx.project.markers[(size_t) p->playbackMarker].beat);
        if (p->startPlayback && ! ctx.engine.isPlaying())
            ctx.engine.play();
        if (p->stopPlayback && ctx.engine.isPlaying())
            ctx.engine.stop();
    }
    updateBlockedControllers();
    syncControlsToPatch();
    refresh();
}

void PerformView::stepPatch (int delta)
{
    auto all = ctx.project.concert.allPatches();
    if (all.empty())
        return;
    int index = 0;
    for (int i = 0; i < (int) all.size(); ++i)
        if (all[(size_t) i]->id == ctx.project.concert.activePatchId)
            index = i;
    index = juce::jlimit (0, (int) all.size() - 1, index + delta);
    selectPatch (all[(size_t) index]->id);
}

ControlTarget PerformView::targetFor (const ScreenControl& sc)
{
    if (auto* p = ctx.project.concert.findPatch (ctx.project.concert.activePatchId))
        if (auto it = p->mappings.find (sc.id); it != p->mappings.end())
            return it->second;
    return sc.target;
}

Track* PerformView::stripAt (int index)
{
    if (auto* p = ctx.project.concert.findPatch (ctx.project.concert.activePatchId))
        if (index >= 0 && index < (int) p->strips.size())
            return ctx.project.findTrack (p->strips[(size_t) index]);
    return nullptr;
}

void PerformView::applyControl (ScreenControl& sc, bool fromHardware)
{
    const auto t = targetFor (sc);
    switch (t.kind)
    {
        case ControlTarget::Kind::none:
            break;
        case ControlTarget::Kind::stripVolume:
            if (auto* tr = stripAt (t.strip))
            {
                tr->volumeDb = faderToDb (sc.value);
                ctx.project.changed (false);
            }
            break;
        case ControlTarget::Kind::stripPan:
            if (auto* tr = stripAt (t.strip))
            {
                tr->pan = sc.value * 2.0f - 1.0f;
                ctx.project.changed (false);
            }
            break;
        case ControlTarget::Kind::pluginParameter:
            if (auto* tr = stripAt (t.strip))
                if (auto* param = parameterFor (*tr, t))
                    param->setValueNotifyingHost (sc.value);
            break;
        case ControlTarget::Kind::masterVolume:
            ctx.project.masterVolumeDb = faderToDb (sc.value);
            ctx.project.changed (false);
            break;
        case ControlTarget::Kind::dmxChannel:
            if (ctx.dmx != nullptr && t.parameter >= 1 && t.parameter <= 512)
                ctx.dmx->setLive (t.parameter, juce::roundToInt (sc.value * 255.0f));
            break;
        case ControlTarget::Kind::playStop:
            if (sc.value > 0.5f)
                ctx.engine.togglePlay();
            break;
        case ControlTarget::Kind::nextPatch:
        case ControlTarget::Kind::previousPatch:
            if (sc.value > 0.5f)
                juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<PerformView> (this),
                                                  d = t.kind == ControlTarget::Kind::nextPatch ? 1 : -1]
                {
                    if (safe != nullptr)
                        safe->stepPatch (d);
                });
            break;
    }
    juce::ignoreUnused (fromHardware);
}

void PerformView::syncControlsToPatch()
{
    // The screen controls show the new patch's values, as in MainStage.
    for (auto& sc : ctx.project.concert.controls)
    {
        const auto t = targetFor (sc);
        switch (t.kind)
        {
            case ControlTarget::Kind::stripVolume: if (auto* tr = stripAt (t.strip)) sc.value = dbToFader (tr->volumeDb); break;
            case ControlTarget::Kind::stripPan:    if (auto* tr = stripAt (t.strip)) sc.value = (tr->pan + 1.0f) * 0.5f; break;
            case ControlTarget::Kind::masterVolume: sc.value = dbToFader (ctx.project.masterVolumeDb); break;
            case ControlTarget::Kind::pluginParameter:
                if (auto* tr = stripAt (t.strip))
                    if (auto* param = parameterFor (*tr, t))
                        sc.value = param->getValue();
                break;
            case ControlTarget::Kind::dmxChannel:
                if (ctx.dmx != nullptr && t.parameter >= 1 && t.parameter <= 512)
                    sc.value = juce::jmax (0, ctx.dmx->getLive (t.parameter)) / 255.0f;
                break;
            default: break;
        }
    }
    workspace->repaint();
}

void PerformView::updateBlockedControllers()
{
    ctx.engine.clearBlockedControllers();
    for (auto& sc : ctx.project.concert.controls)
        if (sc.midiCC >= 0 && targetFor (sc).kind != ControlTarget::Kind::none)
            ctx.engine.setControllerBlocked (sc.midiCC, true);
}

void PerformView::timerCallback()
{
    bool changedAny = false;
    for (auto& m : ctx.engine.takeControlMessages())
    {
        if (m.programChange)
        {
            auto all = ctx.project.concert.allPatches();
            Patch* chosen = nullptr;
            for (auto* p : all)
                if (p->programChange == m.controller)
                    chosen = p;
            if (chosen == nullptr && m.controller < (int) all.size() && all[(size_t) m.controller]->programChange < 0)
                chosen = all[(size_t) m.controller];
            if (chosen != nullptr)
                selectPatch (chosen->id);
            continue;
        }
        if (learningControlId.isNotEmpty())
        {
            for (auto& sc : ctx.project.concert.controls)
                if (sc.id == learningControlId)
                {
                    sc.midiCC = m.controller;
                    sc.midiChannel = 0;
                }
            learningControlId = {};
            ctx.project.markDirty();
            updateBlockedControllers();
            refreshInspector();
            changedAny = true;
            continue;
        }
        for (auto& sc : ctx.project.concert.controls)
            if (sc.midiCC == m.controller && (sc.midiChannel == 0 || sc.midiChannel == m.channel))
            {
                const float v = (float) m.value / 127.0f;
                if (sc.kind == ScreenControl::Kind::button)
                {
                    const bool wasOn = sc.value > 0.5f;
                    sc.value = v >= 0.5f ? 1.0f : 0.0f;
                    if ((sc.value > 0.5f) != wasOn)
                        applyControl (sc, true);
                }
                else
                {
                    sc.value = v;
                    applyControl (sc, true);
                }
                changedAny = true;
            }
    }
    if (changedAny)
        workspace->repaint();
    // The perform header shows the playhead and tempo.
    if (mode == Mode::perform)
        repaint (0, 0, getWidth(), 90);
}

void PerformView::handleNoteOn (juce::MidiKeyboardState*, int channel, int note, float velocity)
{
    // Note-ons from the hardware keyboard reach the layer editor's "next note" learn too.
    ctx.engine.injectMidi (juce::MidiMessage::noteOn (channel, note, velocity));
    juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<PerformView> (this), note]
    {
        if (safe != nullptr)
            safe->strips->layers.notePlayed (note);
    });
}

void PerformView::handleNoteOff (juce::MidiKeyboardState*, int channel, int note, float velocity)
{
    ctx.engine.injectMidi (juce::MidiMessage::noteOff (channel, note, velocity));
}

void PerformView::projectChanged (bool structure)
{
    if (structure)
        refresh();
    else
    {
        strips->layers.repaint();
        workspace->repaint();
    }
}

void PerformView::refresh()
{
    auto& c = ctx.project.concert;
    if (! c.isEmpty() && c.findPatch (c.activePatchId) == nullptr && ! c.allPatches().empty())
        c.activePatchId = c.allPatches().front()->id;
    if (active)
        ctx.engine.setActivePatch (c.findPatch (c.activePatchId));
    patchList->refresh();
    strips->refresh();
    refreshInspector();
    workspace->resized();
    workspace->repaint();
    resized();
    repaint();
}

void PerformView::showControlInspector (const juce::String& controlId)
{
    selectedControlId = controlId;
    refreshInspector();
    workspace->repaint();
}

void PerformView::refreshInspector()
{
    const juce::ScopedValueSetter<bool> svs (updating, true);
    auto* p = ctx.project.concert.findPatch (ctx.project.concert.activePatchId);
    if (p != nullptr)
    {
        if (! patchName.hasKeyboardFocus (true))
            patchName.setText (p->name, false);
        changeTempo.setToggleState (p->tempo > 0.0, juce::dontSendNotification);
        tempo.setValue (p->tempo > 0.0 ? p->tempo : ctx.project.bpm, juce::dontSendNotification);
        tempo.setEnabled (p->tempo > 0.0);
        startPlay.setToggleState (p->startPlayback, juce::dontSendNotification);
        stopPlay.setToggleState (p->stopPlayback, juce::dontSendNotification);
        marker.clear (juce::dontSendNotification);
        marker.addItem ("None", 1);
        for (int i = 0; i < (int) ctx.project.markers.size(); ++i)
            marker.addItem (juce::String (i + 1) + "  " + ctx.project.markers[(size_t) i].name, i + 2);
        marker.setSelectedId (p->playbackMarker >= 0 && p->playbackMarker < (int) ctx.project.markers.size() ? p->playbackMarker + 2 : 1,
                              juce::dontSendNotification);
        program.clear (juce::dontSendNotification);
        program.addItem ("By Position", 1);
        for (int i = 0; i < 128; ++i)
            program.addItem (juce::String (i), i + 2);
        program.setSelectedId (p->programChange + 2, juce::dontSendNotification);
    }

    ScreenControl* sc = nullptr;
    for (auto& c : ctx.project.concert.controls)
        if (c.id == selectedControlId)
            sc = &c;
    const bool hasControl = sc != nullptr;
    controlTitle.setText (hasControl ? "Screen Control: " + sc->label : "Screen Control", juce::dontSendNotification);
    if (hasControl && ! controlLabel.hasKeyboardFocus (true))
        controlLabel.setText (sc->label, false);
    hardwareInfo.setText (! hasControl ? juce::String ("Click a screen control")
                          : learningControlId == selectedControlId ? juce::String ("Move a knob, fader or button...")
                          : sc->midiCC >= 0 ? "CC " + juce::String (sc->midiCC) + (sc->midiChannel > 0 ? ", channel " + juce::String (sc->midiChannel) : ", any channel")
                          : juce::String ("Not assigned"), juce::dontSendNotification);
    mappingInfo.setText (hasControl ? targetFor (*sc).describe() : juce::String(), juce::dontSendNotification);
    patchOnly.setToggleState (hasControl && p != nullptr && p->mappings.count (sc->id) > 0, juce::dontSendNotification);
    for (juce::Component* comp : { (juce::Component*) &controlLabel, (juce::Component*) &learnButton, (juce::Component*) &clearHardware,
                                   (juce::Component*) &mapButton, (juce::Component*) &patchOnly, (juce::Component*) &deleteControl })
        comp->setEnabled (hasControl);
    learnButton.setToggleState (hasControl && learningControlId == selectedControlId, juce::dontSendNotification);
}

void PerformView::handleControlMenu (const juce::String& controlId, int result)
{
    ScreenControl* sc = nullptr;
    for (auto& c : ctx.project.concert.controls)
        if (c.id == controlId)
            sc = &c;
    if (sc == nullptr || result == 0)
        return;
    switch (result)
    {
        case 1:   // learn
            learningControlId = learningControlId == controlId ? juce::String() : controlId;
            break;
        case 2:
            sc->midiCC = -1;
            updateBlockedControllers();
            ctx.project.markDirty();
            break;
        case 3:
            showMappingMenu (controlId);
            return;
        case 4:
            setTarget (controlId, {});
            break;
        case 5:
        {
            auto* w = new juce::AlertWindow ("Rename Screen Control", {}, juce::MessageBoxIconType::NoIcon);
            w->addTextEditor ("name", sc->label);
            w->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
            w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
            juce::Component::SafePointer<PerformView> safe (this);
            w->enterModalState (true, juce::ModalCallbackFunction::create ([safe, w, controlId] (int r)
            {
                if (safe == nullptr || r != 1)
                    return;
                for (auto& c : safe->ctx.project.concert.controls)
                    if (c.id == controlId)
                        c.label = w->getTextEditorContents ("name");
                safe->ctx.project.markDirty();
                safe->refreshInspector();
                safe->workspace->repaint();
            }), true);
            return;
        }
        case 6:
        {
            auto& cs = ctx.project.concert.controls;
            cs.erase (std::remove_if (cs.begin(), cs.end(), [&] (const ScreenControl& c)
                                      { return c.id == controlId && c.kind != ScreenControl::Kind::keyboard; }), cs.end());
            for (auto* p : ctx.project.concert.allPatches())
                p->mappings.erase (controlId);
            selectedControlId = {};
            updateBlockedControllers();
            ctx.project.markDirty();
            workspace->resized();
            break;
        }
        default: break;
    }
    refreshInspector();
    workspace->repaint();
}

void PerformView::setTarget (const juce::String& controlId, const ControlTarget& target)
{
    auto* p = ctx.project.concert.findPatch (ctx.project.concert.activePatchId);
    for (auto& sc : ctx.project.concert.controls)
        if (sc.id == controlId)
        {
            if (p != nullptr && p->mappings.count (controlId) > 0)
                p->mappings[controlId] = target;
            else
                sc.target = target;
        }
    ctx.project.markDirty();
    updateBlockedControllers();
    syncControlsToPatch();
    refreshInspector();
}

void PerformView::showMappingMenu (const juce::String& controlId)
{
    // Every channel strip of the patch: volume, pan, and the parameters of
    // its instrument and effects, as in MainStage's Screen Control mapping.
    juce::PopupMenu m;
    std::map<int, ControlTarget> choices;
    int next = 1;
    auto add = [&] (juce::PopupMenu& menu, const juce::String& text, ControlTarget t)
    {
        choices[next] = t;
        menu.addItem (next++, text);
    };
    add (m, "Unmapped", {});
    m.addSeparator();
    if (auto* p = ctx.project.concert.findPatch (ctx.project.concert.activePatchId))
        for (int i = 0; i < (int) p->strips.size(); ++i)
            if (auto* tr = ctx.project.findTrack (p->strips[(size_t) i]))
            {
                juce::PopupMenu sub;
                ControlTarget t;
                t.strip = i;
                t.kind = ControlTarget::Kind::stripVolume;  add (sub, "Volume", t);
                t.kind = ControlTarget::Kind::stripPan;     add (sub, "Pan", t);
                auto addSlot = [&] (PluginSlot& slot, int slotIndex, const juce::String& title)
                {
                    if (slot.processor == nullptr)
                        return;
                    juce::PopupMenu params;
                    auto& list = slot.processor->getParameters();
                    for (int k = 0; k < juce::jmin (128, list.size()); ++k)
                    {
                        ControlTarget pt;
                        pt.kind = ControlTarget::Kind::pluginParameter;
                        pt.strip = i;
                        pt.slot = slotIndex;
                        pt.parameter = k;
                        add (params, list[k]->getName (40), pt);
                    }
                    sub.addSubMenu (title + ": " + slot.displayName(), params, list.size() > 0);
                };
                addSlot (tr->processors->instrument, -1, "Instrument");
                for (int s = 0; s < TrackProcessors::numInserts; ++s)
                    addSlot (tr->processors->inserts[s], s, "Audio FX " + juce::String (s + 1));
                m.addSubMenu (juce::String (i + 1) + "  " + tr->name, sub);
            }
    m.addSeparator();
    ControlTarget t;
    t.kind = ControlTarget::Kind::masterVolume;   add (m, "Master Volume", t);
    t.kind = ControlTarget::Kind::playStop;       add (m, "Play/Stop (backing tracks)", t);
    t.kind = ControlTarget::Kind::nextPatch;      add (m, "Next Patch", t);
    t.kind = ControlTarget::Kind::previousPatch;  add (m, "Previous Patch", t);
    const int dmxItem = next++;
    m.addItem (dmxItem, "DMX Channel...");
    m.showMenuAsync (juce::PopupMenu::Options(), [this, controlId, choices, dmxItem] (int r)
    {
        if (r == dmxItem)
        {
            auto* w = new juce::AlertWindow ("Map to DMX Channel", "Channel (1-512). The control sends 0-255 live, over the DMX tracks.",
                                             juce::MessageBoxIconType::NoIcon);
            w->addTextEditor ("ch", "1");
            w->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
            w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
            juce::Component::SafePointer<PerformView> safe (this);
            w->enterModalState (true, juce::ModalCallbackFunction::create ([safe, w, controlId] (int res)
            {
                if (safe == nullptr || res != 1)
                    return;
                ControlTarget dt;
                dt.kind = ControlTarget::Kind::dmxChannel;
                dt.parameter = juce::jlimit (1, 512, w->getTextEditorContents ("ch").getIntValue());
                safe->setTarget (controlId, dt);
            }), true);
            return;
        }
        if (auto it = choices.find (r); it != choices.end())
            setTarget (controlId, it->second);
        workspace->repaint();
    });
}

bool PerformView::keyPressed (const juce::KeyPress& key)
{
    // As in MainStage: arrow keys and the space bar step through the patches
    // in Perform mode; Esc leaves full screen.
    if (key == juce::KeyPress::upKey || key == juce::KeyPress::leftKey)   { stepPatch (-1); return true; }
    if (key == juce::KeyPress::downKey || key == juce::KeyPress::rightKey) { stepPatch (1); return true; }
    if (key == juce::KeyPress::escapeKey && mode == Mode::perform)        { setMode (Mode::edit); return true; }
    if (key == juce::KeyPress::escapeKey && learningControlId.isNotEmpty()) { learningControlId = {}; refreshInspector(); workspace->repaint(); return true; }
    return false;
}

//==============================================================================
void PerformView::paint (juce::Graphics& g)
{
    g.fillAll (theme::window);
    g.setColour (theme::controlBar);
    g.fillRect (0, 0, getWidth(), 34);

    if (mode == Mode::perform)
    {
        // The perform header: the patch being played, large, and the next one.
        auto r = getLocalBounds().removeFromTop (90).withTrimmedTop (34).reduced (12, 2);
        auto& c = ctx.project.concert;
        auto all = c.allPatches();
        juce::String setName, current, nextName;
        for (size_t i = 0; i < all.size(); ++i)
            if (all[i]->id == c.activePatchId)
            {
                current = juce::String ((int) i + 1) + "  " + all[i]->name;
                if (i + 1 < all.size())
                    nextName = all[i + 1]->name;
            }
        for (auto& s : c.sets)
            for (auto& p : s.patches)
                if (p.id == c.activePatchId)
                    setName = s.name;
        g.setColour (theme::lcd);
        g.fillRoundedRectangle (r.toFloat(), 6.0f);
        auto inner = r.reduced (12, 0);
        g.setColour (theme::textDim);
        g.setFont (theme::font (12.0f));
        g.drawText (setName, inner.removeFromLeft (160), juce::Justification::centredLeft);
        auto right = inner.removeFromRight (260);
        g.drawText ("Next: " + (nextName.isEmpty() ? juce::String ("-") : nextName), right.removeFromTop (r.getHeight() / 2),
                    juce::Justification::centredRight);
        g.drawText (ctx.project.formatPosition (ctx.engine.getPositionBeats()) + "    "
                    + juce::String (ctx.project.bpm, 1) + " BPM", right, juce::Justification::centredRight);
        g.setColour (theme::lcdText);
        g.setFont (theme::font (34.0f, true));
        g.drawFittedText (current, inner, juce::Justification::centred, 1);
    }
    else
    {
        g.setColour (theme::textDim);
        g.setFont (theme::font (12.0f, true));
        g.drawText ("MainStage", getWidth() / 2 - 100, 0, 200, 34, juce::Justification::centred);
        if (mode == Mode::layout)
        {
            g.setFont (theme::font (11.0f));
            g.drawText ("Drag to move, drag the corner to resize, right-click to assign hardware",
                        workspace->getBounds().withHeight (20).translated (0, -20), juce::Justification::centred);
        }
    }
    // Inspector background.
    if (mode != Mode::perform)
    {
        g.setColour (theme::panel);
        g.fillRect (getWidth() - 250, 34, 250, getHeight() - 34);
    }
}

void PerformView::resized()
{
    auto r = getLocalBounds();
    auto bar = r.removeFromTop (34).reduced (6, 4);
    layoutButton.setBounds (bar.removeFromLeft (70));
    editButton.setBounds (bar.removeFromLeft (70));
    performButton.setBounds (bar.removeFromLeft (80));
    exitButton.setBounds (bar.removeFromRight (80));

    const bool perform = mode == Mode::perform, layout = mode == Mode::layout;
    patchList->setVisible (! layout);
    strips->setVisible (mode == Mode::edit);
    std::vector<juce::Component*> patchInsp { &inspTitle, &patchNameLabel, &patchName, &tempoLabel, &changeTempo, &tempo,
                                              &markerLabel, &marker, &startPlay, &stopPlay, &programLabel, &program };
    std::vector<juce::Component*> controlInsp { &controlTitle, &controlLabelLabel, &controlLabel, &hardwareLabel, &hardwareInfo,
                                                &learnButton, &clearHardware, &mappingLabel, &mappingInfo, &mapButton, &patchOnly };
    std::vector<juce::Component*> layoutInsp { &addKnob, &addFader, &addButton, &deleteControl, &resetLayout };
    for (auto* c : patchInsp)   c->setVisible (mode == Mode::edit);
    for (auto* c : controlInsp) c->setVisible (! perform);
    for (auto* c : layoutInsp)  c->setVisible (layout);

    if (perform)
    {
        r.removeFromTop (56);
        patchList->setBounds (r.removeFromLeft (200));
        workspace->setBounds (r.reduced (6));
        return;
    }

    // Inspector on the right.
    auto insp = r.removeFromRight (250).reduced (10, 8);
    auto row = [&insp] (int h) { auto a = insp.removeFromTop (h); insp.removeFromTop (4); return a; };
    if (mode == Mode::edit)
    {
        inspTitle.setBounds (row (20));
        patchNameLabel.setBounds (row (14));
        patchName.setBounds (row (24));
        tempoLabel.setBounds (row (14));
        changeTempo.setBounds (row (22));
        tempo.setBounds (row (24));
        markerLabel.setBounds (row (14));
        marker.setBounds (row (24));
        startPlay.setBounds (row (22));
        stopPlay.setBounds (row (22));
        programLabel.setBounds (row (14));
        program.setBounds (row (24));
        insp.removeFromTop (14);
    }
    controlTitle.setBounds (row (20));
    controlLabelLabel.setBounds (row (14));
    controlLabel.setBounds (row (24));
    hardwareLabel.setBounds (row (14));
    hardwareInfo.setBounds (row (20));
    {
        auto b = row (24);
        learnButton.setBounds (b.removeFromLeft (b.getWidth() / 2 - 2));
        b.removeFromLeft (4);
        clearHardware.setBounds (b);
    }
    mappingLabel.setBounds (row (14));
    mappingInfo.setBounds (row (20));
    mapButton.setBounds (row (24));
    patchOnly.setBounds (row (22));
    if (layout)
    {
        insp.removeFromTop (14);
        auto b = row (24);
        const int w = (b.getWidth() - 8) / 3;
        addKnob.setBounds (b.removeFromLeft (w));
        b.removeFromLeft (4);
        addFader.setBounds (b.removeFromLeft (w));
        b.removeFromLeft (4);
        addButton.setBounds (b);
        deleteControl.setBounds (row (24));
        resetLayout.setBounds (row (24));
    }

    if (layout)
    {
        r.removeFromTop (20);
        workspace->setBounds (r.reduced (8));
        return;
    }
    patchList->setBounds (r.removeFromLeft (200));
    auto top = r.removeFromTop (juce::jmax (220, r.getHeight() * 45 / 100));
    workspace->setBounds (top.reduced (6));
    strips->setBounds (r);
}

} // namespace thinkin
