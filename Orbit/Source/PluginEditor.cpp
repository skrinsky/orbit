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
    setSize (560, 360);

    // Toggle
addAndMakeVisible (pushButton);
pushButton.setButtonText ("Push (away)");
pushButton.setClickingTogglesState (true);
pushButton.setWantsKeyboardFocus (false);
pushButton.toFront (false);  // keep it above the labels

if (auto* push = findParam ("push"))
    pushA = std::make_unique<juce::ButtonParameterAttachment> (*push, pushButton);

// Debug labels
for (auto* L : { &dbg1, &dbg2, &dbg3 })
{
    addAndMakeVisible (*L);
    L->setJustificationType (juce::Justification::centredLeft);
    L->setColour (juce::Label::textColourId, juce::Colours::limegreen);
    L->setFont (14.0f);
    L->setInterceptsMouseClicks (false, false); // <<< important: don’t block the toggle
}
startTimerHz (20);

    // Sliders
    initSlider (threshS, threshL, "Threshold",  findParam ("thresh"), threshA);
    initSlider (ratioS,  ratioL,  "Ratio",      findParam ("ratio"),  ratioA);
    initSlider (depthS,  depthL,  "Depth",      findParam ("depth"),  depthA);
    initSlider (driveS,  driveL,  "Drive (dB)",  findParam ("drive"),  driveA);

    initSlider (gAtkS,   gAtkL,   "Gain Atk (ms)", findParam ("gAtk"), gAtkA);
    initSlider (gRelS,   gRelL,   "Gain Rel (ms)", findParam ("gRel"), gRelA);
    initSlider (aAtkS,   aAtkL,   "Angle Atk (ms)", findParam ("aAtk"), aAtkA);
    initSlider (aRelS,   aRelL,   "Angle Rel (ms)", findParam ("aRel"), aRelA);

    initSlider (maxAzS,  maxAzL,  "Max Az (deg)", findParam ("maxAz"), maxAzA);
    initSlider (maxElS,  maxElL,  "Max El (deg)", findParam ("maxEl"), maxElA);
    initSlider (ptsS,    ptsL,    "Virtual Points", findParam ("pts"), ptsA);
    // Sliders (add this one first in the left column)



    // Nice-to-have suffixes
    gAtkS.setTextValueSuffix (" ms");
    gRelS.setTextValueSuffix (" ms");
    aAtkS.setTextValueSuffix (" ms");
    aRelS.setTextValueSuffix (" ms");
    maxAzS.setTextValueSuffix (" °");
    maxElS.setTextValueSuffix (" °");
    driveS.setTextValueSuffix (" dB");   // <<< add this
}


void OrbitAudioProcessorEditor::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colours::black);
    g.setColour (juce::Colours::white.withAlpha (0.1f));
    g.drawRoundedRectangle (getLocalBounds().reduced (8).toFloat(), 12.0f, 2.0f);

    g.setColour (juce::Colours::white);
    g.setFont (16.0f);
    g.drawText ("Orbit", 12, 10, getWidth() - 24, 24, juce::Justification::centredLeft);
}

void OrbitAudioProcessorEditor::resized()
{
    auto area = getLocalBounds().reduced (12);
    area.removeFromTop (28);                       // header text (drawn in paint)

    // Bottom-up: debug HUD, then the push toggle on its own row, then the controls
    auto hud = area.removeFromBottom (54);
    dbg1.setBounds (hud.removeFromTop (18));
    dbg2.setBounds (hud.removeFromTop (18));
    dbg3.setBounds (hud.removeFromTop (18));

    auto toggleRow = area.removeFromBottom (32);
    pushButton.setBounds (toggleRow.removeFromLeft (200).reduced (4, 2));

    // Two columns of controls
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
    placeRow (left,  driveL,  driveS);
    placeRow (left,  threshL, threshS);
    placeRow (left,  ratioL,  ratioS);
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
void OrbitAudioProcessorEditor::timerCallback()
{
    OrbitAudioProcessor::DebugState s{};
    audioProcessor.getDebugState (s);
    dbg1.setText (juce::String::formatted ("Eraw: %.3f   Scale: %.3f", s.eRaw, s.scale), juce::dontSendNotification);
    dbg2.setText (juce::String::formatted ("Az: %.1f°   El: %.1f°", s.azDeg, s.elDeg), juce::dontSendNotification);
    dbg3.setText (juce::String::formatted ("Side|Main mag: %.3f | %.3f", s.sideMag, s.mainMag), juce::dontSendNotification);
}

void OrbitAudioProcessorEditor::initSlider (juce::Slider& s, juce::Label& lbl,
                                                 const juce::String& name,
                                                 juce::RangedAudioParameter* p,
                                                 std::unique_ptr<juce::SliderParameterAttachment>& attach)
{
    styleLabel (lbl, name);
    addAndMakeVisible (lbl);

    s.setSliderStyle (juce::Slider::LinearHorizontal);
    s.setTextBoxStyle (juce::Slider::TextBoxRight, false, 70, 20);
    addAndMakeVisible (s);

    if (p != nullptr)
    {
        // Match slider range to the parameter's range
        auto r = p->getNormalisableRange();
       #if JUCE_MAJOR_VERSION >= 7
        s.setRange (r.start, r.end);
       #else
        // Fallback if fields differ in older JUCE versions
        s.setRange (r.start, r.end);
       #endif
        attach = std::make_unique<juce::SliderParameterAttachment> (*p, s);
    }
}


