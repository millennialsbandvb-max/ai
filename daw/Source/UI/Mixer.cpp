#include "Mixer.h"

namespace thinkin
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
    std::vector<Track*> withStrips;
    for (auto& t : ctx.project.tracks)
        if (t->hasChannelStrip())
            withStrips.push_back (t.get());
    bool same = channelStrips.size() == (int) withStrips.size();
    for (int i = 0; same && i < channelStrips.size(); ++i)
        same = channelStrips[i]->getTrackId() == withStrips[(size_t) i]->id;
    same = same && auxStrips.size() == (int) ctx.project.auxes.size();
    for (int i = 0; same && i < auxStrips.size(); ++i)
        same = auxStrips[i]->getTrackId() == ctx.project.auxes[(size_t) i]->id;
    const auto used = ctx.project.usedOutputs();
    same = same && (int) used.size() == outputStrips.size();
    for (int i = 0; same && i < outputStrips.size(); ++i)
        same = outputStrips[i]->getOutputRoute() == used[(size_t) i];
    if (! same)
        rebuild();
    else
    {
        for (auto* s : channelStrips)
            s->refresh();
        for (auto* s : auxStrips)
            s->refresh();
        for (auto* s : outputStrips)
            s->refresh();
    }
    master->refresh();
}

void Mixer::rebuild()
{
    channelStrips.clear();
    for (auto& t : ctx.project.tracks)
        if (t->hasChannelStrip())   // DMX and video tracks have no channel strip
            strips.addAndMakeVisible (channelStrips.add (new ChannelStrip (ctx, t->id)));
    auxStrips.clear();
    for (auto& a : ctx.project.auxes)
        strips.addAndMakeVisible (auxStrips.add (new ChannelStrip (ctx, a->id)));
    outputStrips.clear();
    for (auto& route : ctx.project.usedOutputs())
        strips.addAndMakeVisible (outputStrips.add (new ChannelStrip (ctx, route)));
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
    const int w = ChannelStrip::preferredWidth;
    const int gap = outputStrips.isEmpty() ? 0 : 6;
    const int auxGap = auxStrips.isEmpty() ? 0 : 6;
    const int total = (channelStrips.size() + auxStrips.size() + outputStrips.size()) * w + gap + auxGap;
    strips.setSize (juce::jmax (r.getWidth(), total), h);
    for (int i = 0; i < channelStrips.size(); ++i)
        channelStrips[i]->setBounds (i * w, 0, w, h);
    // Auxes follow the tracks, as in Logic's mixer.
    for (int i = 0; i < auxStrips.size(); ++i)
        auxStrips[i]->setBounds ((channelStrips.size() + i) * w + auxGap, 0, w, h);
    // Output strips sit at the right-hand end, next to the Stereo Out.
    for (int i = 0; i < outputStrips.size(); ++i)
        outputStrips[i]->setBounds (strips.getWidth() - (outputStrips.size() - i) * w, 0, w, h);
}

} // namespace thinkin
