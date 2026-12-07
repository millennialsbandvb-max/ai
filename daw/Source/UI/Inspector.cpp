#include "Inspector.h"

namespace thinkin
{

Inspector::Inspector (EditorContext& c) : ctx (c)
{
    for (auto* l : { &regionTitle, &trackTitle })
    {
        l->setFont (theme::font (12.5f, true));
        l->setColour (juce::Label::backgroundColourId, theme::panelLight);
        addAndMakeVisible (*l);
    }
    for (auto* l : { &gainLabel, &fadeInLabel, &fadeOutLabel, &quantizeLabel })
    {
        l->setFont (theme::font (11.5f));
        l->setColour (juce::Label::textColourId, theme::textDim);
        addAndMakeVisible (*l);
    }

    muteToggle.onClick = [this]
    {
        if (! updating)
            applyToRegion ("Mute Region", [this] (Region& r) { r.muted = muteToggle.getToggleState(); });
    };
    addAndMakeVisible (muteToggle);

    auto setupSlider = [this] (juce::Slider& s, double lo, double hi, double step, const juce::String& suffix,
                               const juce::String& what, std::function<void (Region&, double)> set)
    {
        s.setSliderStyle (juce::Slider::LinearBar);
        s.setRange (lo, hi, step);
        s.setTextValueSuffix (suffix);
        s.setColour (juce::Slider::trackColourId, juce::Colour (0xff3d6aa8));
        s.onDragStart = [this, what] { ctx.project.beginEdit (what); };
        s.onValueChange = [this, &s, set]
        {
            if (updating) return;
            if (auto* r = ctx.project.findRegion (shownRegionId))
            {
                set (*r, s.getValue());
                ctx.project.changed (true);
            }
        };
        addAndMakeVisible (s);
    };
    setupSlider (gain, -30.0, 30.0, 0.1, " dB", "Region Gain", [] (Region& r, double v) { r.gainDb = (float) v; });
    setupSlider (fadeIn, 0.0, 5000.0, 1.0, " ms", "Fade In", [] (Region& r, double v) { r.fadeInSeconds = v / 1000.0; });
    setupSlider (fadeOut, 0.0, 5000.0, 1.0, " ms", "Fade Out", [] (Region& r, double v) { r.fadeOutSeconds = v / 1000.0; });
    fadeIn.setSkewFactorFromMidPoint (500.0);
    fadeOut.setSkewFactorFromMidPoint (500.0);

    quantize.addItem ("Off", 1);
    quantize.addItem ("1/4 Note", 2);
    quantize.addItem ("1/8 Note", 3);
    quantize.addItem ("1/16 Note", 4);
    quantize.addItem ("1/32 Note", 5);
    quantize.addItem ("1/8 Triplet", 6);
    quantize.addItem ("1/16 Triplet", 7);
    quantize.setTextWhenNothingSelected ("Choose...");
    quantize.onChange = [this]
    {
        if (updating) return;
        const double grids[] = { 0, 0, 1.0, 0.5, 0.25, 0.125, 1.0 / 3.0, 1.0 / 6.0 };
        const int id = quantize.getSelectedId();
        if (id <= 1) return;
        const double q = grids[id];
        applyToRegion ("Quantize", [q] (Region& r)
        {
            for (auto& n : r.notes)
                n.startBeat = std::round (n.startBeat / q) * q;
        });
        quantize.setSelectedId (0, juce::dontSendNotification);
    };
    addAndMakeVisible (quantize);

    masterStrip = std::make_unique<ChannelStrip> (ctx, juce::String());
    addAndMakeVisible (*masterStrip);

    ctx.project.addListener (this);
    ctx.addChangeListener (this);
    refresh();
}

Inspector::~Inspector()
{
    ctx.removeChangeListener (this);
    ctx.project.removeListener (this);
}

void Inspector::applyToRegion (const juce::String& what, std::function<void (Region&)> change)
{
    if (ctx.selectedRegions.empty())
        return;
    ctx.project.beginEdit (what);
    for (auto& id : ctx.selectedRegions)
        if (auto* r = ctx.project.findRegion (id))
            change (*r);
    ctx.project.changed (true);
}

void Inspector::refresh()
{
    const juce::ScopedValueSetter<bool> svs (updating, true);
    Track* regionTrack = nullptr;
    auto* region = ctx.firstSelectedRegion (&regionTrack);
    shownRegionId = region != nullptr ? region->id : juce::String();

    const bool isAudio = region != nullptr && region->kind == Region::Kind::audio;
    const bool isMidi = region != nullptr && region->kind == Region::Kind::midi;
    regionTitle.setText (region != nullptr ? "  Region: " + region->name
                                           : "  Region: none selected", juce::dontSendNotification);
    muteToggle.setVisible (region != nullptr);
    muteToggle.setToggleState (region != nullptr && region->muted, juce::dontSendNotification);
    for (juce::Component* comp : { (juce::Component*) &gain, (juce::Component*) &gainLabel, (juce::Component*) &fadeIn,
                                   (juce::Component*) &fadeInLabel, (juce::Component*) &fadeOut, (juce::Component*) &fadeOutLabel })
        comp->setVisible (isAudio);
    quantize.setVisible (isMidi);
    quantizeLabel.setVisible (isMidi);
    if (isAudio)
    {
        gain.setValue (region->gainDb, juce::dontSendNotification);
        fadeIn.setValue (region->fadeInSeconds * 1000.0, juce::dontSendNotification);
        fadeOut.setValue (region->fadeOutSeconds * 1000.0, juce::dontSendNotification);
    }

    auto* t = ctx.selectedTrack();
    const auto id = t != nullptr ? t->id : juce::String();
    trackTitle.setText ("  Track: " + (t != nullptr ? t->name : juce::String ("none")), juce::dontSendNotification);
    if (id != shownTrackId || (trackStrip == nullptr && t != nullptr))
    {
        shownTrackId = id;
        trackStrip.reset();
        if (t != nullptr)
        {
            trackStrip = std::make_unique<ChannelStrip> (ctx, id);
            addAndMakeVisible (*trackStrip);
        }
        resized();
    }
    if (trackStrip) trackStrip->refresh();

    // Logic's inspector shows where the track goes: an output strip, the Aux
    // on its bus, or the Stereo Out.
    auto dest = t != nullptr ? t->output : OutputRoute::stereoOut();
    Track* destAux = dest.kind == OutputRoute::Kind::bus ? ctx.project.findAuxForBus (dest.first) : nullptr;
    if (! dest.hasStrip() && destAux == nullptr)
        dest = OutputRoute::stereoOut();
    const auto key = destAux != nullptr ? destAux->id : dest.label();
    if (key != shownDestination)
    {
        shownDestination = key;
        masterStrip = destAux != nullptr ? std::make_unique<ChannelStrip> (ctx, destAux->id)
                    : dest.hasStrip()    ? std::make_unique<ChannelStrip> (ctx, dest)
                                         : std::make_unique<ChannelStrip> (ctx, juce::String());
        addAndMakeVisible (*masterStrip);
        resized();
    }
    masterStrip->refresh();
}

void Inspector::paint (juce::Graphics& g)
{
    g.fillAll (theme::panel);
    g.setColour (theme::outline);
    g.drawVerticalLine (getWidth() - 1, 0.0f, (float) getHeight());
}

void Inspector::resized()
{
    auto r = getLocalBounds().withTrimmedRight (1);
    regionTitle.setBounds (r.removeFromTop (22));
    auto params = r.removeFromTop (100).reduced (8, 4);
    auto row = [&params] { return params.removeFromTop (22); };
    muteToggle.setBounds (row());
    auto gRow = row();
    gainLabel.setBounds (gRow.removeFromLeft (60));
    gain.setBounds (gRow);
    quantizeLabel.setBounds (gainLabel.getBounds());
    quantize.setBounds (gain.getBounds());
    auto fiRow = row();
    fadeInLabel.setBounds (fiRow.removeFromLeft (60));
    fadeIn.setBounds (fiRow);
    auto foRow = row();
    fadeOutLabel.setBounds (foRow.removeFromLeft (60));
    fadeOut.setBounds (foRow);

    trackTitle.setBounds (r.removeFromTop (22));
    r.removeFromTop (4);
    auto strips = r.reduced (4, 0);
    const int w = ChannelStrip::preferredWidth;
    if (trackStrip) trackStrip->setBounds (strips.removeFromLeft (w));
    else strips.removeFromLeft (w);
    strips.removeFromLeft (4);
    masterStrip->setBounds (strips.removeFromLeft (w));
}

} // namespace thinkin
