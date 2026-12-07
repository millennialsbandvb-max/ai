#include "Mixer.h"

namespace cadence
{

Mixer::Mixer (EditorContext& c) : ctx (c)
{
    viewport.setViewedComponent (&strips, false);
    viewport.setScrollBarsShown (false, true);
    addAndMakeVisible (viewport);
    master = std::make_unique<ChannelStrip> (ctx, juce::String());
    addAndMakeVisible (*master);
    ctx.project.addListener (this);
    rebuild();
}

Mixer::~Mixer()
{
    ctx.project.removeListener (this);
}

void Mixer::projectChanged (bool)
{
    bool same = channelStrips.size() == (int) ctx.project.tracks.size();
    for (int i = 0; same && i < channelStrips.size(); ++i)
        same = channelStrips[i]->getTrackId() == ctx.project.tracks[(size_t) i]->id;
    if (! same)
        rebuild();
    else
        for (auto* s : channelStrips)
            s->refresh();
    master->refresh();
}

void Mixer::rebuild()
{
    channelStrips.clear();
    for (auto& t : ctx.project.tracks)
        strips.addAndMakeVisible (channelStrips.add (new ChannelStrip (ctx, t->id)));
    resized();
}

void Mixer::paint (juce::Graphics& g)
{
    g.fillAll (theme::window);
    g.setColour (theme::outline);
    g.drawHorizontalLine (0, 0.0f, (float) getWidth());
}

void Mixer::resized()
{
    auto r = getLocalBounds().withTrimmedTop (1);
    master->setBounds (r.removeFromRight (ChannelStrip::preferredWidth));
    r.removeFromRight (6);
    viewport.setBounds (r);
    const int h = r.getHeight() - viewport.getScrollBarThickness();
    strips.setSize (juce::jmax (r.getWidth(), channelStrips.size() * ChannelStrip::preferredWidth), h);
    for (int i = 0; i < channelStrips.size(); ++i)
        channelStrips[i]->setBounds (i * ChannelStrip::preferredWidth, 0, ChannelStrip::preferredWidth, h);
}

} // namespace cadence
