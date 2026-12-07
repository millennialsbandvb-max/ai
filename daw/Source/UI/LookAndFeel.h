#pragma once

#include "Theme.h"

namespace cadence
{

class CadenceLookAndFeel : public juce::LookAndFeel_V4
{
public:
    CadenceLookAndFeel()
    {
        using namespace theme;
        setColourScheme ({ window, panel, panelLight, textDim, text, panelLight.brighter (0.2f), text,
                           panelLight.brighter (0.3f), text });
        setColour (juce::ResizableWindow::backgroundColourId, window);
        setColour (juce::TextButton::buttonColourId, panelLight);
        setColour (juce::TextButton::buttonOnColourId, panelLight.brighter (0.35f));
        setColour (juce::TextButton::textColourOffId, text);
        setColour (juce::TextButton::textColourOnId, juce::Colours::white);
        setColour (juce::ComboBox::backgroundColourId, panelLight);
        setColour (juce::ComboBox::outlineColourId, outline);
        setColour (juce::PopupMenu::backgroundColourId, juce::Colour (0xf0303034));
        setColour (juce::PopupMenu::highlightedBackgroundColourId, juce::Colour (0xff3a6fc4));
        setColour (juce::PopupMenu::textColourId, text);
        setColour (juce::Label::textColourId, text);
        setColour (juce::Slider::thumbColourId, juce::Colour (0xffd8d8dc));
        setColour (juce::Slider::trackColourId, panelLight.brighter (0.2f));
        setColour (juce::Slider::backgroundColourId, outline);
        setColour (juce::Slider::rotarySliderFillColourId, juce::Colour (0xff7fb2ec));
        setColour (juce::Slider::rotarySliderOutlineColourId, juce::Colour (0xff18181a));
        setColour (juce::TextEditor::backgroundColourId, lcd);
        setColour (juce::TextEditor::outlineColourId, outline);
        setColour (juce::ScrollBar::thumbColourId, juce::Colour (0xff5a5a60));
        setColour (juce::ListBox::backgroundColourId, panel);
        setColour (juce::AlertWindow::backgroundColourId, panel);
        setColour (juce::DocumentWindow::textColourId, text);
    }

    void drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour& background,
                               bool highlighted, bool down) override
    {
        auto r = b.getLocalBounds().toFloat().reduced (0.5f);
        auto c = background;
        if (down)             c = c.brighter (0.25f);
        else if (highlighted) c = c.brighter (0.1f);
        g.setColour (c);
        g.fillRoundedRectangle (r, 3.0f);
        g.setColour (theme::outline);
        g.drawRoundedRectangle (r, 3.0f, 1.0f);
    }

    juce::Font getTextButtonFont (juce::TextButton&, int height) override
    {
        return theme::font (juce::jmin (13.0f, height * 0.6f), true);
    }

    void drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float, float,
                           juce::Slider::SliderStyle style, juce::Slider& s) override
    {
        if (style != juce::Slider::LinearVertical)
        {
            LookAndFeel_V4::drawLinearSlider (g, x, y, w, h, pos, 0, 0, style, s);
            return;
        }
        // Channel strip fader: a slot with a flat cap.
        const float cx = x + w * 0.5f;
        g.setColour (theme::outline);
        g.fillRoundedRectangle (cx - 2.0f, (float) y, 4.0f, (float) h, 2.0f);
        const float capH = 26.0f, capW = juce::jmin (30.0f, (float) w - 2.0f);
        juce::Rectangle<float> cap (cx - capW * 0.5f, pos - capH * 0.5f, capW, capH);
        juce::ColourGradient grad (juce::Colour (0xffe2e2e6), cap.getX(), cap.getY(),
                                   juce::Colour (0xff9c9ca2), cap.getX(), cap.getBottom(), false);
        g.setGradientFill (grad);
        g.fillRoundedRectangle (cap, 3.0f);
        g.setColour (juce::Colour (0xff2a2a2e));
        g.drawHorizontalLine ((int) cap.getCentreY(), cap.getX() + 3, cap.getRight() - 3);
    }

    void drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float start, float end,
                           juce::Slider& s) override
    {
        auto bounds = juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h).reduced (2.0f);
        const float radius = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f;
        const auto centre = bounds.getCentre();
        g.setColour (juce::Colour (0xff18181a));
        g.fillEllipse (juce::Rectangle<float> (radius * 2, radius * 2).withCentre (centre));

        // Arc from the centre (pan) or from the start (other knobs).
        const bool bipolar = s.getMinimum() < 0.0 && s.getMaximum() > 0.0;
        const float from = bipolar ? (start + end) * 0.5f : start;
        const float to = start + pos * (end - start);
        juce::Path arc;
        arc.addCentredArc (centre.x, centre.y, radius - 2.5f, radius - 2.5f, 0.0f, juce::jmin (from, to), juce::jmax (from, to), true);
        g.setColour (s.findColour (juce::Slider::rotarySliderFillColourId));
        g.strokePath (arc, juce::PathStrokeType (2.5f));

        juce::Path pointer;
        pointer.addRectangle (-1.0f, -radius + 3.0f, 2.0f, radius * 0.5f);
        g.setColour (theme::text);
        g.fillPath (pointer, juce::AffineTransform::rotation (to).translated (centre));
    }

    juce::Font getPopupMenuFont() override { return theme::font (14.0f); }
    juce::Font getComboBoxFont (juce::ComboBox&) override { return theme::font (13.0f); }
    juce::Font getLabelFont (juce::Label& l) override { return l.getFont(); }
};

} // namespace cadence
