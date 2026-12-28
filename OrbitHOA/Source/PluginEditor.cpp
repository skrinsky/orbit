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
                "64 is plenty for 1st to 4th order; at 5th order and up, use about 2 x (order + 1)^2 "
                "(72 at 5th, 128 at 7th). More costs CPU.");

    // Detect mode
    styleLabel (detectL, "Detect");
    addAndMakeVisible (detectL);
    detectBox.addItemList ({ "Average", "Loudest" }, 1);
    addAndMakeVisible (detectBox);
    if (auto* det = findParam ("detect"))
        detectA = std::make_unique<juce::ComboBoxParameterAttachment> (*det, detectBox);
    {
        const juce::String tip = "How Orbit finds where each scene's sound is coming from. "
            "Average: the overall balance of the scene. Smooth, but with two sources it points between them. "
            "Loudest: follows the strongest source and only switches when another is clearly louder (about 2 dB). "
            "Higher-order input (2nd order and up) makes both more precise.";
        detectBox.setTooltip (tip);
        detectL.setTooltip (tip);
    }

    // ---- More timing: Hold and Tempo Sync (collapsed by default) ----
    addAndMakeVisible (moreButton);
    moreButton.setColour (juce::TextButton::buttonColourId, juce::Colours::transparentBlack);
    moreButton.setColour (juce::ComboBox::outlineColourId, juce::Colours::transparentBlack);
    moreButton.onClick = [this]
    {
        audioProcessor.showMoreTiming = ! audioProcessor.showMoreTiming;
        updateMoreTiming();
        resized();
        repaint();
    };
    moreButton.setTooltip ("Extra timing settings: Hold, and Tempo Sync for Angle Rel and Hold.");

    initSlider (holdS, holdL, "Hold (ms)", findParam ("hold"), holdA,
                "After the sidechain peaks, keep the steering fully out this long (for example while the "
                "sidechain decays), then swing back with the release times. 0 = no hold: the steering "
                "follows the sidechain's level down.");
    holdS.setTextValueSuffix (" ms");

    addChildComponent (syncButton);
    syncButton.setWantsKeyboardFocus (false);
    if (auto* sp = findParam ("sync"))
        syncA = std::make_unique<juce::ButtonParameterAttachment> (*sp, syncButton);
    syncButton.onClick = [this] { updateMoreTiming(); };
    syncButton.setTooltip ("Set Angle Rel and Hold as note values of the project tempo instead of ms. "
                           "Angle Rel = the time to swing (almost all the way) back: at 1/4 the scene is back "
                           "one beat after the sidechain lets go. Bars follow the time signature.");

    addChildComponent (tempoL);
    tempoL.setFont (juce::FontOptions (12.0f));
    tempoL.setColour (juce::Label::textColourId, juce::Colours::white.withAlpha (0.6f));

    aRelNoteBox.addItemList (OrbitAudioProcessor::noteNames(), 1);
    {
        auto holdNames = OrbitAudioProcessor::noteNames();
        holdNames.insert (0, "Off");
        holdNoteBox.addItemList (holdNames, 1);
    }
    addChildComponent (aRelNoteBox);
    addChildComponent (holdNoteBox);
    if (auto* an = findParam ("aRelNote")) aRelNoteA = std::make_unique<juce::ComboBoxParameterAttachment> (*an, aRelNoteBox);
    if (auto* hn = findParam ("holdNote")) holdNoteA = std::make_unique<juce::ComboBoxParameterAttachment> (*hn, holdNoteBox);
    aRelNoteBox.setTooltip ("Tempo Sync is on: how long the scene takes to swing back, as a note value.");
    holdNoteBox.setTooltip ("Tempo Sync is on: how long the steering stays fully out after the sidechain peaks.");
    startTimerHz (10);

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
    for (auto* s : { &gAtkS, &gRelS, &aAtkS, &aRelS, &ptsS, &holdS })             setDecimals (*s, 0);
    updateMoreTiming();

    setSize (920, 470);   // last, so resized() sees every child
}


void OrbitAudioProcessorEditor::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colours::black);
    g.setColour (juce::Colours::white.withAlpha (0.1f));
    g.drawRoundedRectangle (getLocalBounds().reduced (8).toFloat(), 12.0f, 2.0f);

    // --- Title block ---
    const float x0 = 28.0f, cy = 42.0f;

    // little glyph: a sphere with two crossing orbit paths. The trail runs along
    // the orange dot's orbit to where the two orbits cross, then along the cyan
    // dot's orbit to the cyan dot (orange = sidechain, cyan = main scene).
    {
        const auto  c = juce::Point<float> (x0 + 16.0f, cy);
        const float r = 15.0f, k = 0.36f;                       // orbit = ellipse r x (k * r)
        const float tilt[2] = { -0.55f, 0.55f };
        const juce::Colour col[2] = { juce::Colour (0xffff9f43), juce::Colour (0xff34d6e8) };

        auto onOrbit = [&] (int i, float t)                     // point on orbit i at parameter t
        {
            const float x = r * std::cos (t), y = k * r * std::sin (t);
            const float cs = std::cos (tilt[i]), sn = std::sin (tilt[i]);
            return juce::Point<float> (c.x + x * cs - y * sn, c.y + x * sn + y * cs);
        };
        auto paramOn = [&] (int i, juce::Point<float> p)        // parameter of a point on orbit i
        {
            const float dx = p.x - c.x, dy = p.y - c.y, cs = std::cos (tilt[i]), sn = std::sin (tilt[i]);
            return std::atan2 ((-dx * sn + dy * cs) / (k * r), (dx * cs + dy * sn) / r);
        };
        auto inside1 = [&] (juce::Point<float> p)               // implicit equation of orbit 1
        {
            const float dx = p.x - c.x, dy = p.y - c.y, cs = std::cos (tilt[1]), sn = std::sin (tilt[1]);
            const float lx = (dx * cs + dy * sn) / r, ly = (-dx * sn + dy * cs) / (k * r);
            return lx * lx + ly * ly - 1.0f;
        };

        // where the orbits cross: the top crossing point
        float tCross0 = 0.0f, bestY = 1e9f;
        constexpr int N = 720;
        for (int j = 0; j < N; ++j)
        {
            const float ta = juce::MathConstants<float>::twoPi * (float) j / N, tb = juce::MathConstants<float>::twoPi * (float) (j + 1) / N;
            if ((inside1 (onOrbit (0, ta)) > 0.0f) != (inside1 (onOrbit (0, tb)) > 0.0f))
            {
                const float tm = 0.5f * (ta + tb);
                if (onOrbit (0, tm).y < bestY) { bestY = onOrbit (0, tm).y; tCross0 = tm; }
            }
        }
        const auto  cross   = onOrbit (0, tCross0);
        const float tCross1 = paramOn (1, cross);

        // dots sit a little way out along each orbit, orange to the left, cyan to the right
        const float span = 1.25f;
        const float d0 = onOrbit (0, tCross0 + 0.1f).x < cross.x ? 1.0f : -1.0f;
        const float d1 = onOrbit (1, tCross1 + 0.1f).x > cross.x ? 1.0f : -1.0f;
        const float tDot0 = tCross0 + d0 * span, tDot1 = tCross1 + d1 * span;

        // sphere + orbits (quiet)
        g.setColour (juce::Colours::white.withAlpha (0.2f));
        g.drawEllipse (juce::Rectangle<float> (2 * r, 2 * r).withCentre (c), 1.0f);
        for (int i = 0; i < 2; ++i)
        {
            juce::Path p;
            for (int j = 0; j <= 96; ++j)
            {
                const auto q = onOrbit (i, juce::MathConstants<float>::twoPi * (float) j / 96.0f);
                if (j == 0) p.startNewSubPath (q); else p.lineTo (q);
            }
            g.setColour (juce::Colours::white.withAlpha (0.35f));
            g.strokePath (p, juce::PathStrokeType (1.0f));
        }

        // the trail: orange dot -> crossing along orbit 0, crossing -> cyan dot along orbit 1
        juce::Path trail;
        constexpr int S = 28;
        for (int j = 0; j <= S; ++j)
        {
            const auto q = onOrbit (0, tDot0 + (tCross0 - tDot0) * (float) j / S);
            if (j == 0) trail.startNewSubPath (q); else trail.lineTo (q);
        }
        for (int j = 1; j <= S; ++j)
            trail.lineTo (onOrbit (1, tCross1 + (tDot1 - tCross1) * (float) j / S));

        const auto dot0 = onOrbit (0, tDot0), dot1 = onOrbit (1, tDot1);
        juce::ColourGradient grad (col[0], dot0, col[1], dot1, false);
        grad.multiplyOpacity (0.22f);
        g.setGradientFill (grad);
        g.strokePath (trail, juce::PathStrokeType (3.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        grad.multiplyOpacity (1.0f / 0.22f * 0.95f);
        g.setGradientFill (grad);
        g.strokePath (trail, juce::PathStrokeType (1.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        // crossing node, then the two dots
        g.setColour (juce::Colours::white.withAlpha (0.9f));
        g.fillEllipse (juce::Rectangle<float> (2.6f, 2.6f).withCentre (cross));
        g.setColour (col[0]); g.fillEllipse (juce::Rectangle<float> (5.5f, 5.5f).withCentre (dot0));
        g.setColour (col[1]); g.fillEllipse (juce::Rectangle<float> (5.5f, 5.5f).withCentre (dot1));
    }

    g.setColour (juce::Colours::white);
    g.setFont (juce::FontOptions (32.0f, juce::Font::bold).withKerningFactor (0.06f));
    g.drawText ("Orbit", juce::Rectangle<float> (x0 + 42.0f, cy - 20.0f, 160.0f, 40.0f), juce::Justification::centredLeft);

    g.setColour (juce::Colours::white.withAlpha (0.45f));
    g.setFont (juce::FontOptions (13.0f).withKerningFactor (0.04f));
    g.drawText ("dynamic spatial sidechain", juce::Rectangle<float> (x0 + 150.0f, cy - 7.0f, 260.0f, 20.0f),
                juce::Justification::centredLeft);

    // "More timing" section frame (when open)
    if (audioProcessor.showMoreTiming && ! moreSection.isEmpty())
    {
        g.setColour (juce::Colours::white.withAlpha (0.07f));
        g.drawRoundedRectangle (moreSection.toFloat(), 8.0f, 1.0f);
    }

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

    // Push toggle directly under the left column, lined up with the sliders
    left.removeFromTop (6);
    pushButton.setBounds (left.removeFromTop (28).withTrimmedLeft (110).reduced (4, 2));

    // Right column
    placeRow (right, aAtkL,   aAtkS);
    placeRow (right, aRelL,   aRelS);
    placeRow (right, maxAzL,  maxAzS);
    placeRow (right, maxElL,  maxElS);
    placeRow (right, ptsL,    ptsS);
    placeRow (right, detectL, detectBox);

    // When synced, the Angle Rel note menu sits where its slider is
    aRelNoteBox.setBounds (aRelS.getBounds().withWidth (juce::jmin (140, aRelS.getWidth())));

    // "More timing" toggle, and the section under it
    auto moreArea = getLocalBounds().reduced (12).withTrimmedTop (76 + 14 + 7 * 34)
                                    .withTrimmedRight (360).reduced (8, 0);
    moreButton.setBounds (moreArea.removeFromTop (24).withWidth (140));
    moreButton.setButtonText (juce::String (juce::CharPointer_UTF8 (audioProcessor.showMoreTiming ? "\xe2\x96\xbe More timing"
                                                                                                 : "\xe2\x96\xb8 More timing")));
    moreSection = moreArea.removeFromTop (2 * 34 + 8);
    auto sec = moreSection.reduced (4, 4);
    auto half = sec.getWidth() / 2;
    auto holdRow = sec.removeFromTop (28).withWidth (half);
    holdL.setBounds (holdRow.removeFromLeft (110));
    holdS.setBounds (holdRow.reduced (4, 2));
    holdNoteBox.setBounds (holdS.getBounds().withWidth (juce::jmin (140, holdS.getWidth())));
    sec.removeFromTop (6);
    auto syncRow = sec.removeFromTop (28);
    syncRow.removeFromLeft (110);
    syncButton.setBounds (syncRow.removeFromLeft (120));
    tempoL.setBounds (syncRow);
}

void OrbitAudioProcessorEditor::updateMoreTiming()
{
    const bool more = audioProcessor.showMoreTiming;
    const bool sync = syncButton.getToggleState();

    holdL.setVisible (more);
    holdS.setVisible (more && ! sync);
    holdNoteBox.setVisible (more && sync);
    syncButton.setVisible (more);
    tempoL.setVisible (more);

    aRelL.setText (sync ? "Angle Rel (sync)" : "Angle Rel (ms)", juce::dontSendNotification);
    aRelS.setVisible (! sync);          // in the main view: slider in ms, or the note menu
    aRelNoteBox.setVisible (sync);
}

void OrbitAudioProcessorEditor::timerCallback()
{
    // Tempo Sync can be switched by the host (automation), so keep the view in step
    const bool sync = syncButton.getToggleState();
    if (aRelNoteBox.isVisible() != sync)
        updateMoreTiming();

    if (tempoL.isVisible())
    {
        OrbitAudioProcessor::VizState v;
        audioProcessor.getVizState (v);
        juce::String t = juce::String (v.bpm, 1) + " BPM " + juce::String (v.tsNum) + "/" + juce::String (v.tsDen);
        if (! v.tempoFromHost) t << " (no tempo from the host)";
        if (sync)
            t << ": Angle Rel " << juce::String (v.angRelMsInUse, 0) << " ms, Hold "
              << juce::String (v.holdMsInUse, 0) << " ms";
        if (tempoL.getText() != t)
            tempoL.setText (t, juce::dontSendNotification);
    }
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


