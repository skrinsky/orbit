/*
  ==============================================================================

    SphereVisualizer: 3D view of the sidechain, main-in, main-out and target
    directions on a unit sphere around the listener. Drag to orbit the view,
    double-click to reset.

  ==============================================================================
*/
#pragma once

#include <JuceHeader.h>
#include <array>

#include "PluginProcessor.h"

class SphereVisualizer : public juce::Component,
                         public  juce::SettableTooltipClient,
                         private juce::Timer
{
public:
    explicit SphereVisualizer (OrbitAudioProcessor& p);
    ~SphereVisualizer() override = default;

    void paint (juce::Graphics&) override;

    void mouseDown        (const juce::MouseEvent&) override;
    void mouseDrag        (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;

private:
    using Vec3 = OrbitAudioProcessor::Vec3;

    void timerCallback() override;

    struct Projected { juce::Point<float> pt; float depth; }; // depth > 0 = behind the sphere centre
    Projected project (const Vec3& v) const;

    // One tracked direction with display smoothing and a fading trail
    struct Track
    {
        static constexpr int kTrailLen = 36;
        Vec3 current { 0, 1, 0 };
        bool visible = false;
        std::array<Vec3, kTrailLen> trail {};
        std::array<bool, kTrailLen> trailValid {};
        int head = 0;

        void update (const Vec3& dir, bool show);
    };

    void drawGreatCircle (juce::Graphics&, const Vec3& a, const Vec3& b, bool backHalf, float alpha) const;
    void drawTrail  (juce::Graphics&, const Track&, juce::Colour, bool backHalf) const;
    void drawMarker (juce::Graphics&, const Track&, juce::Colour, float mag, int style, bool backHalf) const;
    void drawArc    (juce::Graphics&, const Vec3& from, const Vec3& to, juce::Colour, bool backHalf) const;
    void drawStem   (juce::Graphics&, const Track&, juce::Colour, bool backHalf) const;

    OrbitAudioProcessor& processor;
    OrbitAudioProcessor::VizState state;

    Track side, mainIn, mainOut, target;

    // View: yaw around vertical axis, pitch = how far above the listener we look from
    static constexpr float kDefaultYaw = 0.0f, kDefaultPitch = 0.25f;   // low camera: screen height ~ elevation
    float viewYaw = kDefaultYaw, viewPitch = kDefaultPitch;
    float dragStartYaw = 0, dragStartPitch = 0;

    juce::Rectangle<float> sphereArea;
    float radius = 1.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SphereVisualizer)
};
