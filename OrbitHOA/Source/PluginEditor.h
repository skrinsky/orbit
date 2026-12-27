/*
  ==============================================================================

    Orbit editor: parameter sliders + 3D sphere visualizer.

  ==============================================================================
*/
#pragma once

#include <JuceHeader.h>

#include "PluginProcessor.h"
#include "SphereVisualizer.h"

class OrbitAudioProcessorEditor : public juce::AudioProcessorEditor,
                                  private juce::Timer
{
public:
    explicit OrbitAudioProcessorEditor (OrbitAudioProcessor& p);
    ~OrbitAudioProcessorEditor() override = default;

    void paint (juce::Graphics&) override;
    void resized() override;
    void timerCallback() override;   // Learn button state + timing status line
    
    
private:
    // Convenience: find a parameter by ID from the processor
    juce::RangedAudioParameter* findParam (const juce::String& paramID);

    // Helper to initialise a slider + label pair
    void initSlider (juce::Slider& s, juce::Label& lbl, const juce::String& name, juce::RangedAudioParameter* p,
                     std::unique_ptr<juce::SliderParameterAttachment>& attach, const juce::String& tooltip);

    // Processor ref
    OrbitAudioProcessor& audioProcessor;

    SphereVisualizer sphere { audioProcessor };   // declared after audioProcessor

    // Controls
    juce::ToggleButton pushButton {"Push (away)"};

    juce::Slider threshS, rangeS, depthS;
    juce::Slider gAtkS, gRelS, holdS, aAtkS, aRelS;
    juce::Slider maxAzS, maxElS, ptsS;


    juce::Label  threshL, rangeL, depthL;
    juce::Label  gAtkL, gRelL, holdL, aAtkL, aRelL;
    juce::Label  maxAzL, maxElL, ptsL;

    juce::ComboBox detectBox;   // Average / Loudest
    juce::Label    detectL;
    std::unique_ptr<juce::ComboBoxParameterAttachment> detectA;

    // Timing: Learn (one-shot) and Auto (continuous)
    juce::TextButton   learnButton { "Learn" };
    juce::ToggleButton autoButton  { "On" };
    juce::Label        timingStatus;
    juce::Rectangle<int> autoSection;   // framed "Auto Envelope" section (drawn in paint)
    std::unique_ptr<juce::ButtonParameterAttachment> autoA;

    // Attachments
    std::unique_ptr<juce::ButtonParameterAttachment> pushA;
    std::unique_ptr<juce::SliderParameterAttachment> threshA, rangeA, depthA;
    std::unique_ptr<juce::SliderParameterAttachment> gAtkA, gRelA, holdA, aAtkA, aRelA;
    std::unique_ptr<juce::SliderParameterAttachment> maxAzA, maxElA, ptsA;

    // Shows the hover explanations (setTooltip on each control)
    juce::TooltipWindow tooltipWindow { this, 600 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (OrbitAudioProcessorEditor)
};
