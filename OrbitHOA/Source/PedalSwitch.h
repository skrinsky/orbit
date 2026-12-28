/*
  ==============================================================================
    PedalSwitch.h
    A two-way toggle switch drawn like the bat switch on a guitar pedal: a chrome
    lever on a hex nut, flipping left (toggle on) or right (toggle off), with a
    label on each side. Click anywhere on it to flip.
  ==============================================================================
*/
#pragma once
#include <JuceHeader.h>

class PedalSwitch : public juce::Button
{
public:
    PedalSwitch (const juce::String& leftText, const juce::String& rightText)
        : juce::Button (leftText + "/" + rightText), leftLabel (leftText), rightLabel (rightText)
    {
        setClickingTogglesState (true);
        setWantsKeyboardFocus (false);
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
    }

    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        auto b = getLocalBounds().toFloat();
        const bool left = getToggleState();
        const auto accent = juce::Colour (0xff3a9fd0);

        const float d = juce::jmin (b.getHeight(), 34.0f);          // switch area
        auto sw = juce::Rectangle<float> (d, d).withCentre (b.getCentre());
        const auto c = sw.getCentre();
        const float r = d * 0.5f;

        // labels: small caps, the selected one brighter with an indicator dot under it
        auto lText = b.withRight (sw.getX() - 6.0f);
        auto rText = b.withLeft  (sw.getRight() + 6.0f);
        g.setFont (juce::FontOptions (11.5f).withKerningFactor (0.08f));
        auto label = [&] (const juce::String& t, juce::Rectangle<float> area, bool on, juce::Justification j)
        {
            g.setColour (juce::Colours::white.withAlpha (on ? 0.88f : 0.32f));
            g.drawText (t, area, j);
            if (on)
            {
                const float w = juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), t);
                const float x = j == juce::Justification::centredRight ? area.getRight() - w * 0.5f
                                                                        : area.getX() + w * 0.5f;
                g.setColour (accent);
                g.fillEllipse (juce::Rectangle<float> (4.0f, 4.0f).withCentre ({ x, c.y + 10.0f }));
            }
        };
        label (leftLabel,  lText, left,   juce::Justification::centredRight);
        label (rightLabel, rText, ! left, juce::Justification::centredLeft);

        // bezel: a dark recessed ring
        const float br = r * 0.62f;
        auto bez = juce::Rectangle<float> (br * 2, br * 2).withCentre (c);
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff0c0d0f), c.x, c.y - br,
                                                 juce::Colour (0xff2a2d32), c.x, c.y + br, false));
        g.fillEllipse (bez);
        g.setColour (juce::Colours::white.withAlpha (over ? 0.22f : 0.12f));
        g.drawEllipse (bez.reduced (0.5f), 1.0f);

        // collar: brushed metal, lit from above
        const float cr = r * 0.34f;
        auto col = juce::Rectangle<float> (cr * 2, cr * 2).withCentre (c);
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff9aa0a7), c.x, c.y - cr,
                                                 juce::Colour (0xff3b3f45), c.x, c.y + cr, false));
        g.fillEllipse (col);

        // lever: a straight metal rod toward the selected side (even width, softly
        // rounded end), with a soft shadow
        const float dir   = left ? -1.0f : 1.0f;
        const float reach = (down ? 0.66f : 0.78f) * r;
        const juce::Point<float> tip (c.x + dir * reach, c.y - r * 0.08f);
        const float w = r * 0.22f;
        juce::Path rodLine;
        rodLine.startNewSubPath (c);
        rodLine.lineTo (tip);
        juce::Path rod;
        juce::PathStrokeType (w, juce::PathStrokeType::curved, juce::PathStrokeType::rounded)
            .createStrokedPath (rod, rodLine);

        // knob on the end, a little wider than the rod
        const float kr = w * 0.72f;
        auto knob = juce::Rectangle<float> (kr * 2, kr * 2).withCentre (tip);

        // light shadow under rod and knob
        g.setColour (juce::Colours::black.withAlpha (0.16f));
        g.fillPath (rod, juce::AffineTransform::translation (dir * 0.8f, 1.6f));
        g.fillEllipse (knob.translated (dir * 0.8f, 1.6f));

        g.setGradientFill (juce::ColourGradient (juce::Colour (0xffd3d7dc), c.x, tip.y - w * 0.5f,
                                                 juce::Colour (0xff80868d), c.x, tip.y + w * 0.5f, false));
        g.fillPath (rod);

        // knob: lit from the top left, no dark rim
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xffeef0f3), knob.getX() + kr * 0.6f, knob.getY() + kr * 0.5f,
                                                 juce::Colour (0xff8a9097), knob.getRight(), knob.getBottom(), true));
        g.fillEllipse (knob);
    }

private:
    juce::String leftLabel, rightLabel;
};
