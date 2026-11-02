#include "PluginEditor.h"

// Small helper to style labels uniformly
static void styleLabel (juce::Label& l, const juce::String& text)
{
    l.setText (text, juce::dontSendNotification);
    l.setJustificationType (juce::Justification::centredRight);
    l.setMinimumHorizontalScale (0.7f);
}

OrbitAudioProcessorEditor::OrbitAudioProcessorEditor (OrbitAudioProcessor& p)
    : AudioProcessorEditor (&p), audioProcessor (p)
{
    addAndMakeVisible (sphere);

    // Toggle
    addAndMakeVisible (pushButton);
    pushButton.setButtonText ("Push (away)");
    pushButton.setClickingTogglesState (true);
    pushButton.setWantsKeyboardFocus (false);

    if (auto* push = findParam ("push"))
        pushA = std::make_unique<juce::ButtonParameterAttachment> (*push, pushButton);
    pushButton.setTooltip ("On: move the main scene AWAY from the sidechain. "
                           "Off: pull it TOWARD the sidechain.");

    // Sliders (the last argument is the hover explanation)
    initSlider (threshS, threshL, "Threshold (dB)", findParam ("threshDb"), threshA,
                "Sidechain level where steering starts. Below this, Orbit leaves the main scene alone. "
                "The sidechain's current level is shown above the sphere.");
    initSlider (rangeS,  rangeL,  "Range (dB)",     findParam ("rangeDb"),  rangeA,
                "How many dB above the threshold it takes to reach full steering. "
                "Small = switch-like, large = gradual.");
    initSlider (depthS,  depthL,  "Depth",          findParam ("depth"),    depthA,
                "How far the main scene travels at full steering. 1 = all the way to the target "
                "(within Max Az / Max El), 0.5 = halfway, 0 = off.");

    initSlider (gAtkS,   gAtkL,   "Gain Atk (ms)",  findParam ("gAtk"), gAtkA,
                "How quickly the steering amount rises when the sidechain gets louder.");
    initSlider (gRelS,   gRelL,   "Gain Rel (ms)",  findParam ("gRel"), gRelA,
                "How quickly the steering amount falls back when the sidechain gets quieter.");
    initSlider (aAtkS,   aAtkL,   "Angle Atk (ms)", findParam ("aAtk"), aAtkA,
                "How quickly the main scene physically swings toward its new position. "
                "Smooths the motion on top of Gain Atk.");
    initSlider (aRelS,   aRelL,   "Angle Rel (ms)", findParam ("aRel"), aRelA,
                "How quickly the main scene swings back to where it was.");

    initSlider (maxAzS,  maxAzL,  "Max Az (deg)",   findParam ("maxAz"), maxAzA,
                "Limit on the turning (left/right) part of a move.");
    initSlider (maxElS,  maxElL,  "Max El (deg)",   findParam ("maxEl"), maxElA,
                "Limit on the tilting (up/down) part of a move.");
    initSlider (ptsS,    ptsL,    "Virtual Points", findParam ("pts"), ptsA,
                "How many directions Orbit listens in to find where each scene's sound is coming from. "
                "64 is plenty; more costs CPU for very little.");

    // Nice-to-have suffixes
    gAtkS.setTextValueSuffix (" ms");
    gRelS.setTextValueSuffix (" ms");
    aAtkS.setTextValueSuffix (" ms");
    aRelS.setTextValueSuffix (" ms");
    const auto deg = juce::String (juce::CharPointer_UTF8 (" \xc2\xb0"));  // " °"
    maxAzS.setTextValueSuffix (deg);
    maxElS.setTextValueSuffix (deg);
    threshS.setTextValueSuffix (" dB");
    rangeS.setTextValueSuffix (" dB");

    // Readable value boxes. The parameter attachment installs its own text formatter
    // (full float precision), so replace it after the attachments exist.
    auto setDecimals = [] (juce::Slider& s, int places)
    {
        s.textFromValueFunction = [places] (double v) { return juce::String (v, places); };
        s.updateText();
    };
    setDecimals (depthS, 2);
    for (auto* s : { &threshS, &rangeS, &maxAzS, &maxElS })                       setDecimals (*s, 1);
    for (auto* s : { &gAtkS, &gRelS, &aAtkS, &aRelS, &ptsS })                     setDecimals (*s, 0);

    setSize (920, 470);   // last, so resized() sees every child
}


void OrbitAudioProcessorEditor::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colours::black);
    g.setColour (juce::Colours::white.withAlpha (0.1f));
    g.drawRoundedRectangle (getLocalBounds().reduced (8).toFloat(), 12.0f, 2.0f);

    // --- Title block ---
    const float x0 = 28.0f, cy = 42.0f;

    // little orbit glyph: a tilted ring with a dot on it, around a centre dot
    {
        const juce::Colour ring (0xff34d6e8);
        const auto c = juce::Point<float> (x0 + 16.0f, cy);
        g.setColour (ring.withAlpha (0.55f));
        g.drawEllipse (juce::Rectangle<float> (32.0f, 14.0f).withCentre (c), 1.6f);
        g.setColour (juce::Colours::white.withAlpha (0.85f));
        g.fillEllipse (juce::Rectangle<float> (7.0f, 7.0f).withCentre (c));
        g.setColour (juce::Colour (0xffff9f43));
        g.fillEllipse (juce::Rectangle<float> (6.0f, 6.0f).withCentre ({ c.x + 13.0f, c.y - 3.5f }));
    }

    g.setColour (juce::Colours::white);
    g.setFont (juce::FontOptions (32.0f, juce::Font::bold).withKerningFactor (0.06f));
    g.drawText ("Orbit", juce::Rectangle<float> (x0 + 42.0f, cy - 20.0f, 160.0f, 40.0f), juce::Justification::centredLeft);

    g.setColour (juce::Colours::white.withAlpha (0.45f));
    g.setFont (juce::FontOptions (13.0f).withKerningFactor (0.04f));
    g.drawText ("dynamic spatial sidechain", juce::Rectangle<float> (x0 + 150.0f, cy - 7.0f, 260.0f, 20.0f),
                juce::Justification::centredLeft);

    // divider under the title
    g.setColour (juce::Colours::white.withAlpha (0.08f));
    g.fillRect (juce::Rectangle<float> (20.0f, 74.0f, (float) getWidth() - 40.0f, 1.0f));
}

void OrbitAudioProcessorEditor::resized()
{
    auto area = getLocalBounds().reduced (12);
    area.removeFromTop (76);                       // title block (drawn in paint)

    // Visualizer on the right
    sphere.setBounds (area.removeFromRight (360).withTrimmedLeft (8));

    // Push toggle under the slider columns
    auto toggleRow = area.removeFromBottom (32);
    pushButton.setBounds (toggleRow.removeFromLeft (200).reduced (4, 2));

    // Two columns of controls, with some breathing room under the title
    area.removeFromTop (14);
    auto left  = area.removeFromLeft (area.getWidth() / 2).reduced (4);
    auto right = area.reduced (4);

    const int rowH = 28;
    auto placeRow = [rowH] (juce::Rectangle<int>& col, juce::Component& label, juce::Component& comp)
    {
        auto row = col.removeFromTop (rowH);
        label.setBounds (row.removeFromLeft (110));
        comp.setBounds (row.reduced (4, 2));
        col.removeFromTop (6); // gap
    };

    // Left column
    placeRow (left,  threshL, threshS);
    placeRow (left,  rangeL,  rangeS);
    placeRow (left,  depthL,  depthS);
    placeRow (left,  gAtkL,   gAtkS);
    placeRow (left,  gRelL,   gRelS);

    // Right column
    placeRow (right, aAtkL,   aAtkS);
    placeRow (right, aRelL,   aRelS);
    placeRow (right, maxAzL,  maxAzS);
    placeRow (right, maxElL,  maxElS);
    placeRow (right, ptsL,    ptsS);
}

juce::RangedAudioParameter* OrbitAudioProcessorEditor::findParam (const juce::String& paramID)
{
    for (auto* ap : audioProcessor.getParameters())
        if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (ap))
            if (rp->getParameterID() == paramID)
                return rp;

    jassertfalse; // param ID not found
    return nullptr;
}
void OrbitAudioProcessorEditor::initSlider (juce::Slider& s, juce::Label& lbl,
                                                 const juce::String& name,
                                                 juce::RangedAudioParameter* p,
                                                 std::unique_ptr<juce::SliderParameterAttachment>& attach,
                                                 const juce::String& tooltip)
{
    styleLabel (lbl, name);
    addAndMakeVisible (lbl);
    lbl.setTooltip (tooltip);   // hover either the name or the slider
    s.setTooltip (tooltip);

    s.setSliderStyle (juce::Slider::LinearHorizontal);
    s.setTextBoxStyle (juce::Slider::TextBoxRight, false, 70, 20);
    addAndMakeVisible (s);

    if (p != nullptr)
    {
        // Match slider range to the parameter's range
        auto r = p->getNormalisableRange();
        s.setRange (r.start, r.end, r.interval);   // interval > 0 snaps (e.g. whole ms)
        attach = std::make_unique<juce::SliderParameterAttachment> (*p, s);
    }
}


