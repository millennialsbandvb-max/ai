#pragma once

#include "../Engine/AudioEngine.h"
#include "Theme.h"
#include <set>

namespace thinkin
{

class DmxOutput;
class VideoEngine;

// Waveform overviews for audio regions, one per file.
class WaveformCache : private juce::ChangeListener
{
public:
    explicit WaveformCache (juce::AudioFormatManager& fm) : formats (fm) {}
    ~WaveformCache() override { thumbs.clear(); }

    juce::AudioThumbnail* get (const juce::File& file)
    {
        const auto key = file.getFullPathName();
        if (auto it = thumbs.find (key); it != thumbs.end())
            return it->second.get();
        if (! file.existsAsFile())
            return nullptr;
        auto t = std::make_unique<juce::AudioThumbnail> (256, formats, cache);
        t->setSource (new juce::FileInputSource (file));
        t->addChangeListener (this);
        auto* raw = t.get();
        thumbs[key] = std::move (t);
        return raw;
    }

    std::function<void()> onUpdate;

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override { if (onUpdate) onUpdate(); }

    juce::AudioFormatManager& formats;
    juce::AudioThumbnailCache cache { 128 };
    std::map<juce::String, std::unique_ptr<juce::AudioThumbnail>> thumbs;
};

// A window holding a plugin's editor.
class PluginWindow : public juce::DocumentWindow
{
public:
    PluginWindow (juce::AudioProcessor& p, const juce::String& title, std::function<void (PluginWindow*)> closed)
        : DocumentWindow (title, theme::panel, DocumentWindow::closeButton), processor (p), onClosed (std::move (closed))
    {
        setUsingNativeTitleBar (true);
        juce::AudioProcessorEditor* editor = p.hasEditor() ? p.createEditorIfNeeded() : nullptr;
        if (editor == nullptr)
            editor = new juce::GenericAudioProcessorEditor (p);
        setContentOwned (editor, true);
        setResizable (editor->isResizable(), false);
        centreWithSize (getWidth(), getHeight());
        setVisible (true);
    }
    ~PluginWindow() override { clearContentComponent(); }

    void closeButtonPressed() override { if (onClosed) onClosed (this); }
    juce::AudioProcessor& processor;

private:
    std::function<void (PluginWindow*)> onClosed;
};

// State shared by the editors: selection, tool, zoom and helpers.
class EditorContext : public juce::ChangeBroadcaster
{
public:
    EditorContext (Project& p, AudioEngine& e)
        : project (p), engine (e), waveforms (e.getFileCache().getFormatManager()) {}

    Project& project;
    AudioEngine& engine;
    WaveformCache waveforms;

    enum class Tool { pointer, pencil, scissors, eraser };
    Tool tool = Tool::pointer;
    double snapBeats = 1.0;           // 0 = off
    double snapBeforeOff = 1.0;       // restored by Toggle Snap (Ctrl+G)
    bool catchPlayhead = true;        // the view follows the playhead (` toggles)
    double pixelsPerBeat = 28.0;
    int trackHeight = 58;
    double waveformZoom = 1.0;                       // Logic's waveform vertical zoom
    std::map<juce::String, double> trackZoom;        // individual track zoom, by track id

    static constexpr int minTrackHeight = 24, maxTrackHeight = 1200;
    int heightOfTrack (const Track& t) const
    {
        const auto it = trackZoom.find (t.id);
        const double z = it != trackZoom.end() ? it->second : 1.0;
        return juce::jlimit (minTrackHeight, maxTrackHeight, juce::roundToInt (trackHeight * z));
    }

    juce::String selectedTrackId;
    std::set<juce::String> selectedRegions;
    juce::String pianoRollRegionId;
    juce::String dmxRegionId;          // region shown in the DMX editor
    DmxOutput* dmx = nullptr;    // set by the main component
    VideoEngine* video = nullptr;

    Track* selectedTrack() { return project.findTrack (selectedTrackId); }

    void selectTrack (Track* t)
    {
        selectedTrackId = t != nullptr ? t->id : juce::String();
        engine.setSelectedTrack (t);
        if (onSelectedTrackChanged) onSelectedTrackChanged (t);
        sendChangeMessage();
    }

    void selectRegion (const juce::String& id, bool additive)
    {
        if (! additive)
            selectedRegions.clear();
        if (additive && selectedRegions.count (id) > 0)
            selectedRegions.erase (id);
        else
            selectedRegions.insert (id);
        Track* owner = nullptr;
        if (project.findRegion (id, &owner) != nullptr && owner != nullptr)
        {
            selectedTrackId = owner->id;
            engine.setSelectedTrack (owner);
            if (onSelectedTrackChanged) onSelectedTrackChanged (owner);
        }
        sendChangeMessage();
    }

    void clearRegionSelection()
    {
        selectedRegions.clear();
        sendChangeMessage();
    }

    Region* firstSelectedRegion (Track** owner = nullptr)
    {
        for (auto& id : selectedRegions)
            if (auto* r = project.findRegion (id, owner))
                return r;
        return nullptr;
    }

    double snap (double beat) const
    {
        if (snapBeats <= 0.0)
            return beat;
        return std::round (beat / snapBeats) * snapBeats;
    }

    // ---- plugin windows
    void openPluginWindow (juce::AudioProcessor& p, const juce::String& title)
    {
        for (auto* w : pluginWindows)
            if (&w->processor == &p)
            {
                w->toFront (true);
                return;
            }
        pluginWindows.add (new PluginWindow (p, title, [this] (PluginWindow* w) { pluginWindows.removeObject (w); }));
    }

    void closePluginWindows (juce::AudioProcessor* p)
    {
        for (int i = pluginWindows.size(); --i >= 0;)
            if (p == nullptr || &pluginWindows[i]->processor == p)
                pluginWindows.remove (i);
    }

    void closeWindowsForTrack (Track& t)
    {
        closePluginWindows (t.processors->instrument.processor.get());
        for (auto& s : t.processors->inserts)
            if (s.processor != nullptr)
                closePluginWindows (s.processor.get());
    }

    // Set by the main component.
    std::function<void (Track*)> onSelectedTrackChanged;
    std::function<void()> openPianoRoll;
    std::function<void()> openDmxEditor;
    std::function<void (const juce::String& trackId)> showMovieWindowForTrack;
    std::function<void()> showDmxSettings;
    std::function<void (const juce::String&)> showMessage;
    std::function<void()> scanPlugins;
    std::function<void()> showAudioSettings;
    // Imports dropped or chosen files; target may be null (new tracks).
    std::function<void (const juce::StringArray& files, double atBeat, Track* target)> importFiles;

private:
    juce::OwnedArray<PluginWindow> pluginWindows;
};

// A flat toolbar button that draws an icon.
class IconButton : public juce::Button
{
public:
    enum class Icon { inspector, mixer, pianoRoll, goToStart, rewind, forward, stop, play, record, cycle,
                      metronome, plus, pointer, pencil, scissors, eraser };

    IconButton (const juce::String& name, Icon i, juce::Colour onColour = theme::text)
        : Button (name), icon (i), on (onColour)
    {
        setTooltip (name);
    }

    // Right-click (or Ctrl-click) opens a settings menu instead of clicking.
    std::function<void()> onRightClick;
    void mouseDown (const juce::MouseEvent& e) override
    {
        if (onRightClick && e.mods.isPopupMenu())
            onRightClick();
        else
            Button::mouseDown (e);
    }
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (! (onRightClick && e.mods.isPopupMenu()))
            Button::mouseUp (e);
    }

    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        auto r = getLocalBounds().toFloat().reduced (1.0f);
        auto bg = getToggleState() ? theme::panelLight.brighter (0.15f) : theme::panelLight;
        if (down) bg = bg.brighter (0.2f); else if (over) bg = bg.brighter (0.08f);
        g.setColour (bg);
        g.fillRoundedRectangle (r, 4.0f);
        g.setColour (theme::outline);
        g.drawRoundedRectangle (r, 4.0f, 1.0f);

        const auto colour = getToggleState() ? on : theme::text;
        g.setColour (colour);
        auto a = r.reduced (r.getHeight() * 0.28f);
        const float s = juce::jmin (a.getWidth(), a.getHeight());
        a = a.withSizeKeepingCentre (s, s);
        juce::Path p;
        switch (icon)
        {
            case Icon::play:   p.addTriangle (a.getX() + s * 0.15f, a.getY(), a.getX() + s * 0.15f, a.getBottom(), a.getRight(), a.getCentreY()); break;
            case Icon::stop:   p.addRectangle (a.reduced (s * 0.05f)); break;
            case Icon::record: p.addEllipse (a.reduced (s * 0.05f)); break;
            case Icon::rewind:
                p.addTriangle (a.getCentreX(), a.getY(), a.getCentreX(), a.getBottom(), a.getX(), a.getCentreY());
                p.addTriangle (a.getRight(), a.getY(), a.getRight(), a.getBottom(), a.getCentreX(), a.getCentreY());
                break;
            case Icon::forward:
                p.addTriangle (a.getX(), a.getY(), a.getX(), a.getBottom(), a.getCentreX(), a.getCentreY());
                p.addTriangle (a.getCentreX(), a.getY(), a.getCentreX(), a.getBottom(), a.getRight(), a.getCentreY());
                break;
            case Icon::goToStart:
                p.addRectangle (a.getX(), a.getY(), s * 0.15f, s);
                p.addTriangle (a.getRight(), a.getY(), a.getRight(), a.getBottom(), a.getX() + s * 0.2f, a.getCentreY());
                break;
            case Icon::cycle:
            {
                juce::Path arcs;
                arcs.addCentredArc (a.getCentreX(), a.getCentreY(), s * 0.45f, s * 0.32f, 0, 0.3f, 2.85f, true);
                arcs.startNewSubPath (a.getCentreX() - s * 0.45f, a.getCentreY());
                arcs.addCentredArc (a.getCentreX(), a.getCentreY(), s * 0.45f, s * 0.32f, 0, 3.45f, 6.0f, true);
                g.strokePath (arcs, juce::PathStrokeType (1.8f));
                p.addTriangle (a.getRight() - s * 0.2f, a.getCentreY() - s * 0.15f, a.getRight() + s * 0.1f, a.getCentreY() - s * 0.15f, a.getRight() - s * 0.05f, a.getCentreY() + s * 0.1f);
                p.addTriangle (a.getX() + s * 0.2f, a.getCentreY() + s * 0.15f, a.getX() - s * 0.1f, a.getCentreY() + s * 0.15f, a.getX() + s * 0.05f, a.getCentreY() - s * 0.1f);
                break;
            }
            case Icon::metronome:
                p.addTriangle (a.getCentreX(), a.getY(), a.getX() + s * 0.1f, a.getBottom(), a.getRight() - s * 0.1f, a.getBottom());
                g.fillPath (p);
                g.setColour (theme::panelLight);
                g.drawLine (a.getCentreX(), a.getBottom() - s * 0.1f, a.getRight(), a.getY() + s * 0.1f, 1.6f);
                p.clear();
                break;
            case Icon::inspector:
                g.drawRoundedRectangle (a, 2.0f, 1.4f);
                p.addEllipse (a.getCentreX() - 1.2f, a.getY() + s * 0.2f, 2.4f, 2.4f);
                p.addRectangle (a.getCentreX() - 1.0f, a.getY() + s * 0.42f, 2.0f, s * 0.4f);
                break;
            case Icon::mixer:
                for (int i = 0; i < 3; ++i)
                {
                    const float x = a.getX() + s * (0.15f + 0.35f * (float) i);
                    g.drawLine (x, a.getY(), x, a.getBottom(), 1.4f);
                    p.addRectangle (x - 2.5f, a.getY() + s * (0.25f + 0.2f * (float) ((i + 1) % 3)), 5.0f, 3.0f);
                }
                break;
            case Icon::pianoRoll:
                g.drawRect (a, 1.4f);
                for (int i = 1; i < 4; ++i)
                    g.drawVerticalLine ((int) (a.getX() + s * 0.25f * (float) i), a.getY(), a.getBottom());
                for (int i : { 1, 2 })
                    p.addRectangle (a.getX() + s * 0.25f * (float) i - 2.0f, a.getY(), 4.0f, s * 0.55f);
                break;
            case Icon::plus:
                p.addRectangle (a.getCentreX() - 1.0f, a.getY(), 2.0f, s);
                p.addRectangle (a.getX(), a.getCentreY() - 1.0f, s, 2.0f);
                break;
            case Icon::pointer:
                p.addTriangle (a.getX() + s * 0.2f, a.getY(), a.getX() + s * 0.2f, a.getBottom() - s * 0.15f, a.getRight() - s * 0.1f, a.getCentreY() + s * 0.15f);
                break;
            case Icon::pencil:
                p.startNewSubPath (a.getX(), a.getBottom());
                p.lineTo (a.getX() + s * 0.1f, a.getBottom() - s * 0.35f);
                p.lineTo (a.getRight() - s * 0.25f, a.getY());
                p.lineTo (a.getRight(), a.getY() + s * 0.25f);
                p.lineTo (a.getX() + s * 0.35f, a.getBottom() - s * 0.1f);
                p.closeSubPath();
                break;
            case Icon::scissors:
                g.drawEllipse (a.getX(), a.getBottom() - s * 0.35f, s * 0.35f, s * 0.35f, 1.4f);
                g.drawEllipse (a.getRight() - s * 0.35f, a.getBottom() - s * 0.35f, s * 0.35f, s * 0.35f, 1.4f);
                g.drawLine (a.getX() + s * 0.3f, a.getBottom() - s * 0.35f, a.getRight() - s * 0.15f, a.getY(), 1.4f);
                g.drawLine (a.getRight() - s * 0.3f, a.getBottom() - s * 0.35f, a.getX() + s * 0.15f, a.getY(), 1.4f);
                break;
            case Icon::eraser:
                p.addRoundedRectangle (a.getX(), a.getY() + s * 0.3f, s, s * 0.45f, 2.0f);
                p.applyTransform (juce::AffineTransform::rotation (-0.6f, a.getCentreX(), a.getCentreY()));
                break;
        }
        g.fillPath (p);
    }

private:
    Icon icon;
    juce::Colour on;
};

} // namespace thinkin
