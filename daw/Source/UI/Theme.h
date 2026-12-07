#pragma once

#include <juce_gui_extra/juce_gui_extra.h>

namespace thinkin::theme
{
    // A dark grey studio palette laid out the way Logic users expect.
    const juce::Colour window      { 0xff1c1c1e };
    const juce::Colour panel       { 0xff2a2a2d };
    const juce::Colour panelLight  { 0xff353539 };
    const juce::Colour controlBar  { 0xff2f2f33 };
    const juce::Colour lcd         { 0xff121214 };
    const juce::Colour lcdText     { 0xffe7e7ea };
    const juce::Colour laneA       { 0xff252527 };
    const juce::Colour laneB       { 0xff29292c };
    const juce::Colour laneSelected{ 0xff313136 };
    const juce::Colour gridBeat    { 0xff323236 };
    const juce::Colour gridBar     { 0xff45454a };
    const juce::Colour text        { 0xffdcdce0 };
    const juce::Colour textDim     { 0xff8e8e94 };
    const juce::Colour outline     { 0xff101012 };
    const juce::Colour cycleOn     { 0xffd4b13a };
    const juce::Colour cycleOff    { 0xff5a5a5e };
    const juce::Colour playhead    { 0xfff4f4f4 };
    const juce::Colour record      { 0xffe2453f };
    const juce::Colour play        { 0xff5cc463 };
    const juce::Colour mute        { 0xff3f92dc };
    const juce::Colour solo        { 0xffe6c23f };
    const juce::Colour monitor     { 0xffe58a2e };
    const juce::Colour marker      { 0xffd9773a };
    const juce::Colour selection   { 0xfff2f2f2 };

    inline juce::Font font (float size, bool bold = false)
    {
        return juce::Font (juce::FontOptions (size, bold ? juce::Font::bold : juce::Font::plain));
    }
}
