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
        const auto lit = juce::Colour (0xff3a9fd0);

        // the switch in the middle, labels at the sides
        const float d = juce::jmin (b.getHeight(), 44.0f);
        auto sw = juce::Rectangle<float> (d, d).withCentre (b.getCentre());
        auto lText = b.withRight (sw.getX() - d * 0.2f);   // clear of the lever's tip
        auto rText = b.withLeft  (sw.getRight() + d * 0.2f);

        g.setFont (juce::FontOptions (13.0f, juce::Font::bold));
        g.setColour (left ? lit.brighter (0.3f) : juce::Colours::white.withAlpha (0.35f));
        g.drawText (leftLabel, lText, juce::Justification::centredRight);
        g.setColour (! left ? lit.brighter (0.3f) : juce::Colours::white.withAlpha (0.35f));
        g.drawText (rightLabel, rText, juce::Justification::centredLeft);

        const auto c = sw.getCentre();
        const float r = d * 0.5f;

        // hex nut
        juce::Path hex;
        for (int i = 0; i < 6; ++i)
        {
            const float a = juce::MathConstants<float>::pi / 3.0f * (float) i + juce::MathConstants<float>::pi / 6.0f;
            const juce::Point<float> p (c.x + r * 0.82f * std::cos (a), c.y + r * 0.82f * std::sin (a));
            if (i == 0) hex.startNewSubPath (p); else hex.lineTo (p);
        }
        hex.closeSubPath();
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xffb8bcc2), c.x - r, c.y - r,
                                                 juce::Colour (0xff4a4e55), c.x + r, c.y + r, false));
        g.fillPath (hex);
        g.setColour (juce::Colours::black.withAlpha (0.6f));
        g.strokePath (hex, juce::PathStrokeType (1.0f));

        // threaded collar
        const float cr = r * 0.46f;
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff2a2d31), c.x - cr, c.y - cr,
                                                 juce::Colour (0xff8d939a), c.x + cr, c.y + cr, false));
        g.fillEllipse (juce::Rectangle<float> (cr * 2, cr * 2).withCentre (c));
        g.setColour (juce::Colours::black.withAlpha (0.7f));
        g.drawEllipse (juce::Rectangle<float> (cr * 2, cr * 2).withCentre (c), 1.0f);

        // lever: tapered chrome bat from the centre toward the selected side, with a shadow
        const float dir = left ? -1.0f : 1.0f;
        const float tilt = down ? 0.75f : 0.95f;            // pressed: a little less far
        const juce::Point<float> tip (c.x + dir * r * 1.05f * tilt, c.y - r * 0.18f);
        auto lever = [&] (juce::Point<float> from, juce::Point<float> to, float w0, float w1)
        {
            const auto v = (to - from);
            const float len = std::hypot (v.x, v.y);
            const juce::Point<float> n (-v.y / len, v.x / len);
            juce::Path p;
            p.startNewSubPath (from + n * w0);
            p.lineTo (to + n * w1);
            p.lineTo (to - n * w1);
            p.lineTo (from - n * w0);
            p.closeSubPath();
            return p;
        };
        g.setColour (juce::Colours::black.withAlpha (0.45f));                 // shadow
        g.fillPath (lever (c + juce::Point<float> (0, 3), tip + juce::Point<float> (dir * 2, 5), r * 0.14f, r * 0.22f));
        g.fillEllipse (juce::Rectangle<float> (r * 0.5f, r * 0.5f).withCentre (tip + juce::Point<float> (dir * 2, 5)));

        auto bat = lever (c, tip, r * 0.14f, r * 0.22f);
        g.setGradientFill (juce::ColourGradient (juce::Colours::white, c.x, c.y - r * 0.3f,
                                                 juce::Colour (0xff6f757c), c.x, c.y + r * 0.3f, false));
        g.fillPath (bat);
        g.setColour (juce::Colours::black.withAlpha (0.5f));
        g.strokePath (bat, juce::PathStrokeType (0.8f));

        auto ball = juce::Rectangle<float> (r * 0.5f, r * 0.5f).withCentre (tip);   // rounded end
        g.setGradientFill (juce::ColourGradient (juce::Colours::white, ball.getX(), ball.getY(),
                                                 juce::Colour (0xff60666d), ball.getRight(), ball.getBottom(), true));
        g.fillEllipse (ball);
        g.setColour (juce::Colours::black.withAlpha (0.5f));
        g.drawEllipse (ball, 0.8f);

        if (over)
        {
            g.setColour (juce::Colours::white.withAlpha (0.06f));
            g.fillRoundedRectangle (b, 6.0f);
        }
    }

private:
    juce::String leftLabel, rightLabel;
};
