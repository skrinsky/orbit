#include "SphereVisualizer.h"
#include <cmath>

namespace
{
    const juce::Colour kSideColour    { 0xffff9f43 };  // orange: sidechain (control)
    const juce::Colour kMainInColour  { 0xff8fa3bf };  // grey-blue: main scene before Orbit
    const juce::Colour kMainOutColour { 0xff34d6e8 };  // cyan: main scene after Orbit
    const juce::Colour kTargetColour  { 0xffffd166 };  // yellow: where Orbit is steering to

    constexpr float kMinMag = 0.02f;   // below this the direction is meaningless (silent/diffuse)

    OrbitAudioProcessor::Vec3 normalised (const OrbitAudioProcessor::Vec3& v)
    {
        const float m = v.norm();
        return m > 1e-6f ? v.scaled (1.0f / m) : OrbitAudioProcessor::Vec3 { 0, 1, 0 };
    }

    // "L 90° +30°" style readout. Internal x = left, y = front, z = up.
    juce::String azElText (const OrbitAudioProcessor::Vec3& v)
    {
        const float az = juce::radiansToDegrees (std::atan2 (v.x, v.y));            // + = left
        const float el = juce::radiansToDegrees (std::atan2 (v.z, std::sqrt (v.x * v.x + v.y * v.y)));
        const int   a  = juce::roundToInt (std::abs (az)), e = juce::roundToInt (el);
        const auto  deg = juce::String (juce::CharPointer_UTF8 ("\xc2\xb0"));
        if (std::abs (el) >= 88.0f)                       // azimuth is meaningless at the poles
            return juce::String (e > 0 ? "up  +" : "down  ") + juce::String (e) + deg;
        const juce::String side = (a == 0 || a == 180) ? juce::String() : (az > 0 ? "L " : "R ");
        return side + juce::String (a) + deg + "  " + (e > 0 ? "+" : "") + juce::String (e) + deg;
    }

    // Spherical interpolation between two unit vectors
    OrbitAudioProcessor::Vec3 slerp (const OrbitAudioProcessor::Vec3& a, const OrbitAudioProcessor::Vec3& b, float t)
    {
        const float d = juce::jlimit (-1.0f, 1.0f, a.x * b.x + a.y * b.y + a.z * b.z);
        const float th = std::acos (d);
        if (th < 1e-4f) return a;
        const float s = std::sin (th);
        const float wa = std::sin ((1.0f - t) * th) / s, wb = std::sin (t * th) / s;
        return { wa * a.x + wb * b.x, wa * a.y + wb * b.y, wa * a.z + wb * b.z };
    }
}

//==============================================================================
SphereVisualizer::SphereVisualizer (OrbitAudioProcessor& p) : processor (p)
{
    setOpaque (true);
    setMouseCursor (juce::MouseCursor::DraggingHandCursor);
    setTooltip ("Where things are, seen from behind and just above the listener (centre dot). "
                "Orange = sidechain, ring = main scene before Orbit, cyan = main scene after Orbit, "
                "crosshair = where Orbit is steering to. Dashed lines drop to the horizon to show height. "
                "SC meter: sidechain level; white tick = threshold, shaded zone = Range (steering ramps up "
                "across it, full at the faint tick). Steer = resulting steering amount. "
                "Drag to rotate, double-click to reset.");
    startTimerHz (30);
}

void SphereVisualizer::Track::update (const Vec3& dir, bool show)
{
    if (show)
    {
        // light display smoothing (the DSP energy vectors are already ~20 ms smoothed)
        const Vec3 d = normalised (dir);
        current = visible ? normalised ({ current.x + 0.5f * (d.x - current.x),
                                          current.y + 0.5f * (d.y - current.y),
                                          current.z + 0.5f * (d.z - current.z) })
                          : d;
    }
    visible = show;

    head = (head + 1) % kTrailLen;
    trail[(size_t) head]      = current;
    trailValid[(size_t) head] = show;
}

void SphereVisualizer::timerCallback()
{
    processor.getVizState (state);

    const bool sideOn = state.sideMag > kMinMag;
    const bool mainOn = state.mainMag > kMinMag;

    side   .update (state.side,    sideOn);
    target .update (state.target,  sideOn);
    mainIn .update (state.mainIn,  mainOn);
    mainOut.update (state.mainOut, mainOn);

    repaint();
}

//==============================================================================
// Internal axes: x = left, y = front, z = up. The camera sits behind and above
// the listener (pitch), so the front of the sphere appears higher on screen.
SphereVisualizer::Projected SphereVisualizer::project (const Vec3& v) const
{
    const float r = -v.x, f = v.y, u = v.z;                    // right, front, up

    const float cy = std::cos (viewYaw), sy = std::sin (viewYaw);
    const float r1 = r * cy - f * sy;
    const float f1 = r * sy + f * cy;

    const float cp = std::cos (viewPitch), sp = std::sin (viewPitch);
    const float screenUp  = u * cp + f1 * sp;
    const float depthAway = f1 * cp - u * sp;

    const auto c = sphereArea.getCentre();
    return { { c.x + r1 * radius, c.y - screenUp * radius }, depthAway };
}

void SphereVisualizer::drawGreatCircle (juce::Graphics& g, const Vec3& a, const Vec3& b, bool backHalf, float alpha) const
{
    // circle spanned by orthonormal a, b
    constexpr int kSegs = 120;
    g.setColour (juce::Colours::white.withAlpha (backHalf ? alpha * 0.35f : alpha));
    for (int i = 0; i < kSegs; ++i)
    {
        const float t0 = juce::MathConstants<float>::twoPi * (float) i       / kSegs;
        const float t1 = juce::MathConstants<float>::twoPi * (float) (i + 1) / kSegs;
        const Vec3 p0 { a.x * std::cos (t0) + b.x * std::sin (t0), a.y * std::cos (t0) + b.y * std::sin (t0), a.z * std::cos (t0) + b.z * std::sin (t0) };
        const Vec3 p1 { a.x * std::cos (t1) + b.x * std::sin (t1), a.y * std::cos (t1) + b.y * std::sin (t1), a.z * std::cos (t1) + b.z * std::sin (t1) };
        const auto q0 = project (p0), q1 = project (p1);
        if (((q0.depth + q1.depth) > 0.0f) != backHalf) continue;
        g.drawLine ({ q0.pt, q1.pt }, backHalf ? 0.8f : 1.2f);
    }
}

void SphereVisualizer::drawTrail (juce::Graphics& g, const Track& t, juce::Colour col, bool backHalf) const
{
    for (int k = 1; k < Track::kTrailLen; ++k)
    {
        const int i0 = (t.head + k)     % Track::kTrailLen;   // oldest -> newest
        const int i1 = (t.head + k + 1) % Track::kTrailLen;
        if (! t.trailValid[(size_t) i0] || ! t.trailValid[(size_t) i1]) continue;

        const auto q0 = project (t.trail[(size_t) i0]), q1 = project (t.trail[(size_t) i1]);
        if (((q0.depth + q1.depth) > 0.0f) != backHalf) continue;

        const float age = (float) k / (float) Track::kTrailLen;  // 0 old .. 1 new
        g.setColour (col.withAlpha (age * (backHalf ? 0.3f : 0.7f)));
        g.drawLine ({ q0.pt, q1.pt }, 1.0f + 1.5f * age);
    }
}

void SphereVisualizer::drawArc (juce::Graphics& g, const Vec3& from, const Vec3& to, juce::Colour col, bool backHalf) const
{
    constexpr int kSegs = 32;
    for (int i = 0; i < kSegs; ++i)
    {
        if (i % 2 == 1) continue; // dashed
        const auto q0 = project (slerp (from, to, (float) i / kSegs));
        const auto q1 = project (slerp (from, to, (float) (i + 1) / kSegs));
        if (((q0.depth + q1.depth) > 0.0f) != backHalf) continue;
        g.setColour (col.withAlpha (backHalf ? 0.35f : 0.8f));
        g.drawLine ({ q0.pt, q1.pt }, 1.5f);
    }
}

// Height cue: dashed drop-line from the marker to the horizon plane, plus its
// shadow on the plane back to the listener. Reads as elevation from any view angle.
void SphereVisualizer::drawStem (juce::Graphics& g, const Track& t, juce::Colour col, bool backHalf) const
{
    if (! t.visible) return;
    const auto top  = project (t.current);
    if ((top.depth > 0.0f) != backHalf) return;

    const auto foot = project ({ t.current.x, t.current.y, 0.0f });
    const auto c    = sphereArea.getCentre();
    const float a   = backHalf ? 0.35f : 0.75f;

    g.setColour (col.withAlpha (a * 0.5f));
    g.drawLine ({ c, foot.pt }, 1.0f);                       // shadow on the horizon plane

    juce::Path stem; stem.startNewSubPath (top.pt); stem.lineTo (foot.pt);
    juce::Path dashed; const float dashes[] = { 3.0f, 3.0f };
    juce::PathStrokeType (1.2f).createDashedStroke (dashed, stem, dashes, 2);
    g.setColour (col.withAlpha (a));
    g.fillPath (dashed);
    g.fillEllipse (juce::Rectangle<float> (4, 4).withCentre (foot.pt));
}

// style: 0 = filled dot, 1 = hollow ring, 2 = crosshair ring
void SphereVisualizer::drawMarker (juce::Graphics& g, const Track& t, juce::Colour col, float mag, int style, bool backHalf) const
{
    if (! t.visible) return;

    const auto q = project (t.current);
    if ((q.depth > 0.0f) != backHalf) return;

    const float a  = backHalf ? 0.45f : 1.0f;
    const auto  c  = sphereArea.getCentre();
    const float sz = 5.0f + 7.0f * juce::jlimit (0.0f, 1.0f, mag / 0.4f);   // bigger = more focused
    const auto  box = juce::Rectangle<float> (sz * 2, sz * 2).withCentre (q.pt);

    // spoke from the listener
    g.setColour (col.withAlpha (0.25f * a));
    g.drawLine ({ c, q.pt }, 1.0f);

    switch (style)
    {
        case 0:
            g.setColour (col.withAlpha (0.25f * a));
            g.fillEllipse (box.expanded (4));
            g.setColour (col.withAlpha (a));
            g.fillEllipse (box);
            break;
        case 1:
            g.setColour (col.withAlpha (a));
            g.drawEllipse (box, 2.0f);
            break;
        default:
        {
            const float s = 7.0f;
            g.setColour (col.withAlpha (a));
            g.drawEllipse (juce::Rectangle<float> (s * 2, s * 2).withCentre (q.pt), 1.5f);
            g.drawLine (q.pt.x - s - 3, q.pt.y, q.pt.x - s + 3, q.pt.y, 1.5f);
            g.drawLine (q.pt.x + s - 3, q.pt.y, q.pt.x + s + 3, q.pt.y, 1.5f);
            g.drawLine (q.pt.x, q.pt.y - s - 3, q.pt.x, q.pt.y - s + 3, 1.5f);
            g.drawLine (q.pt.x, q.pt.y + s - 3, q.pt.x, q.pt.y + s + 3, 1.5f);
            break;
        }
    }
}

//==============================================================================
void SphereVisualizer::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();
    g.fillAll (juce::Colour (0xff0d1117));
    g.setColour (juce::Colours::white.withAlpha (0.08f));
    g.drawRoundedRectangle (bounds.reduced (0.5f), 10.0f, 1.0f);

    auto inner = bounds.reduced (10.0f);

    // --- Top: sidechain level meter with threshold tick ---
    {
        auto row = inner.removeFromTop (18.0f);
        g.setFont (juce::FontOptions (12.0f));
        g.setColour (juce::Colours::white.withAlpha (0.7f));
        g.drawText ("SC", row.removeFromLeft (40.0f), juce::Justification::centredLeft);
        const float db = juce::jlimit (-100.0f, 0.0f, state.sideLevelDb);
        g.drawText (db <= -99.0f ? juce::String ("-inf dB") : juce::String (juce::roundToInt (db)) + " dB",
                    row.removeFromRight (50.0f), juce::Justification::centredRight);
        auto bar = row.reduced (6.0f, 5.0f);
        auto toX = [&bar] (float d) { return bar.getX() + bar.getWidth() * juce::jlimit (0.0f, 1.0f, (d + 60.0f) / 60.0f); }; // -60..0 dB
        // track, with the Range zone (threshold -> full steering) shaded
        const float tx = toX (state.threshDb), fx = toX (state.threshDb + state.rangeDb);
        g.setColour (juce::Colours::white.withAlpha (0.1f));
        g.fillRoundedRectangle (bar, 3.0f);
        g.setColour (kSideColour.withAlpha (0.18f));
        g.fillRect (juce::Rectangle<float> (tx, bar.getY(), juce::jmax (1.0f, fx - tx), bar.getHeight()));

        // level: dim below threshold (no effect), bright once it is steering
        g.setColour (db > state.threshDb ? kSideColour : kSideColour.withAlpha (0.4f));
        g.fillRoundedRectangle (bar.withRight (juce::jmax (bar.getX(), toX (db))), 3.0f);

        // threshold tick (solid) and full-steering tick (faint)
        g.setColour (juce::Colours::white);
        g.fillRect (juce::Rectangle<float> (2.0f, bar.getHeight() + 6.0f).withCentre ({ tx, bar.getCentreY() }));
        g.setColour (juce::Colours::white.withAlpha (0.4f));
        g.fillRect (juce::Rectangle<float> (1.0f, bar.getHeight() + 4.0f).withCentre ({ fx, bar.getCentreY() }));
    }

    // --- Steering meter + mode ---
    auto top = inner.removeFromTop (20.0f);
    g.setFont (juce::FontOptions (12.0f));
    g.setColour (juce::Colours::white.withAlpha (0.7f));
    g.drawText (state.push ? "PUSH" : "PULL", top.removeFromRight (40.0f), juce::Justification::centredRight);
    g.drawText ("Steer", top.removeFromLeft (40.0f), juce::Justification::centredLeft);
    auto bar = top.reduced (6.0f, 6.0f);
    g.setColour (juce::Colours::white.withAlpha (0.1f));
    g.fillRoundedRectangle (bar, 3.0f);
    g.setColour (kMainOutColour);
    g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * juce::jlimit (0.0f, 1.0f, state.scale)), 3.0f);

    // --- Bottom: legend + hint ---
    auto hint = inner.removeFromBottom (14.0f);
    auto legend = inner.removeFromBottom (40.0f);
    g.setFont (juce::FontOptions (11.0f));
    g.setColour (juce::Colours::white.withAlpha (0.35f));
    g.drawText ("drag to rotate view, double-click to reset", hint, juce::Justification::centred);

    struct Item { const char* name; juce::Colour col; int style; const Track* track; };
    const Item items[] = { { "Sidechain", kSideColour, 0, &side },   { "Main in", kMainInColour, 1, &mainIn },
                           { "Main out", kMainOutColour, 0, &mainOut }, { "Target", kTargetColour, 2, &target } };
    for (int i = 0; i < 4; ++i)
    {
        const auto& it = items[i];
        auto row  = juce::Rectangle<float> (legend.getX() + (i % 2) * legend.getWidth() * 0.5f,
                                            legend.getY() + (float) (i / 2) * 20.0f,
                                            legend.getWidth() * 0.5f, 20.0f);
        auto dot  = row.removeFromLeft (14.0f).withSizeKeepingCentre (9.0f, 9.0f);
        g.setColour (it.col);
        if (it.style == 1)      g.drawEllipse (dot, 1.5f);
        else if (it.style == 2) { g.drawEllipse (dot, 1.2f); g.fillEllipse (dot.withSizeKeepingCentre (3, 3)); }
        else                    g.fillEllipse (dot);

        auto nameArea = row.removeFromLeft (64.0f).reduced (3.0f, 0.0f);
        g.setColour (juce::Colours::white.withAlpha (0.75f));
        g.drawText (it.name, nameArea, juce::Justification::centredLeft);
        g.setColour (juce::Colours::white.withAlpha (it.track->visible ? 0.9f : 0.3f));
        g.drawText (it.track->visible ? azElText (it.track->current) : juce::String ("--"),
                    row, juce::Justification::centredLeft);
    }

    // --- Sphere ---
    const float d = juce::jmin (inner.getWidth(), inner.getHeight()) - 28.0f; // room for labels
    sphereArea = juce::Rectangle<float> (d, d).withCentre (inner.getCentre());
    radius = d * 0.5f;

    const auto c = sphereArea.getCentre();
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff1b2433), c.x - radius * 0.3f, c.y - radius * 0.4f,
                                             juce::Colour (0xff0f141c), c.x + radius, c.y + radius, true));
    g.fillEllipse (sphereArea);

    const Vec3 X { 1, 0, 0 }, Y { 0, 1, 0 }, Z { 0, 0, 1 };

    auto drawGrid = [&] (bool backHalf)
    {
        drawGreatCircle (g, X, Y, backHalf, 0.30f);   // horizon (equator)
        drawGreatCircle (g, Y, Z, backHalf, 0.12f);   // front-up-back
        drawGreatCircle (g, X, Z, backHalf, 0.12f);   // left-up-right
    };

    auto drawSignals = [&] (bool backHalf)
    {
        drawTrail (g, side,    kSideColour,    backHalf);
        drawTrail (g, mainOut, kMainOutColour, backHalf);
        if (mainIn.visible && mainOut.visible)
            drawArc (g, mainIn.current, mainOut.current, kMainOutColour, backHalf);

        drawStem (g, side,    kSideColour,    backHalf);
        drawStem (g, mainIn,  kMainInColour,  backHalf);
        drawStem (g, mainOut, kMainOutColour, backHalf);

        drawMarker (g, target,  kTargetColour,  0.0f,          2, backHalf);
        drawMarker (g, mainIn,  kMainInColour,  state.mainMag, 1, backHalf);
        drawMarker (g, side,    kSideColour,    state.sideMag, 0, backHalf);
        drawMarker (g, mainOut, kMainOutColour, state.mainMag, 0, backHalf);
    };

    // back half first, then the listener, then the front half on top
    drawGrid (true);
    drawSignals (true);

    // listener head with a nose pointing front
    {
        const auto nose = project ({ 0, 0.14f, 0 }).pt;
        g.setColour (juce::Colours::white.withAlpha (0.6f));
        g.drawLine ({ c, nose }, 2.0f);
        g.fillEllipse (juce::Rectangle<float> (10, 10).withCentre (c));
    }

    g.setColour (juce::Colours::white.withAlpha (0.25f));
    g.drawEllipse (sphereArea, 1.0f);   // silhouette

    drawGrid (false);

    // direction labels (before the front-half signals so they never cover a marker)
    g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
    struct Lbl { const char* t; Vec3 v; float dy; };   // dy: nudge so labels don't sit on markers
    const Lbl labels[] = { { "Front", { 0, 1, 0 }, -16.0f }, { "Back", { 0, -1, 0 }, 16.0f }, { "L", { 1, 0, 0 }, 0.0f },
                           { "R", { -1, 0, 0 }, 0.0f }, { "Up", { 0, 0, 1 }, 0.0f }, { "Down", { 0, 0, -1 }, 0.0f } };
    for (auto& l : labels)
    {
        auto q = project (l.v.scaled (1.13f));
        q.pt.y += l.dy;
        g.setColour (juce::Colours::white.withAlpha (q.depth > 0.0f ? 0.25f : 0.6f));
        g.drawText (l.t, juce::Rectangle<float> (44, 14).withCentre (q.pt), juce::Justification::centred);
    }

    drawSignals (false);
}

//==============================================================================
void SphereVisualizer::mouseDown (const juce::MouseEvent&)
{
    dragStartYaw   = viewYaw;
    dragStartPitch = viewPitch;
}

void SphereVisualizer::mouseDrag (const juce::MouseEvent& e)
{
    viewYaw   = dragStartYaw   + 0.01f * (float) e.getDistanceFromDragStartX();
    viewPitch = juce::jlimit (-1.5f, 1.5f, dragStartPitch + 0.01f * (float) e.getDistanceFromDragStartY());
    repaint();
}

void SphereVisualizer::mouseDoubleClick (const juce::MouseEvent&)
{
    viewYaw   = kDefaultYaw;
    viewPitch = kDefaultPitch;
    repaint();
}
