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

        // lever: a slim tapered rod toward the selected side, with a soft shadow
        const float dir  = left ? -1.0f : 1.0f;
        const float reach = (down ? 0.68f : 0.8f) * r;
        const juce::Point<float> tip (c.x + dir * reach, c.y - r * 0.12f);
        auto rod = [&] (juce::Point<float> from, juce::Point<float> to, float w0, float w1)
        {
            const auto v = to - from;
            const float len = std::hypot (v.x, v.y);
            const juce::Point<float> n (-v.y / len, v.x / len);
            juce::Path p;
            p.startNewSubPath (from + n * w0);
            p.lineTo (to + n * w1);
            p.lineTo (to - n * w1);
            p.lineTo (from - n * w0);
            p.closeSubPath();
            p.addEllipse (juce::Rectangle<float> (w1 * 2, w1 * 2).withCentre (to));   // rounded end
            p.setUsingNonZeroWinding (true);
            return p;
        };
        const float w0 = r * 0.10f, w1 = r * 0.15f;
        g.setColour (juce::Colours::black.withAlpha (0.35f));
        g.fillPath (rod (c + juce::Point<float> (0, 2), tip + juce::Point<float> (dir * 1.5f, 3.0f), w0, w1));

        auto lever = rod (c, tip, w0, w1);
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xffd9dde2), c.x, tip.y - w1,
                                                 juce::Colour (0xff6d737a), c.x, tip.y + w1, false));
        g.fillPath (lever);
        g.setColour (juce::Colours::white.withAlpha (0.25f));                 // highlight along the top
        g.drawLine (juce::Line<float> (c.translated (0, -w0 * 0.5f), tip.translated (-dir * w1, -w1 * 0.6f)), 0.7f);
    }

private:
    juce::String leftLabel, rightLabel;
};
