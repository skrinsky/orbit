/*
  ==============================================================================

    Basic UI for the FOA sidechain rotator.

  ==============================================================================
*/
#pragma once

#include <JuceHeader.h>

#include "PluginProcessor.h"

class NewProjectAudioProcessorEditor : public juce::AudioProcessorEditor,
private juce::Timer
{
public:
    explicit NewProjectAudioProcessorEditor (NewProjectAudioProcessor& p);
    ~NewProjectAudioProcessorEditor() override = default;

    void paint (juce::Graphics&) override;
    void resized() override;
    
    
private:
    juce::Label dbg1, dbg2, dbg3;
    void timerCallback() override;
    
    // Convenience: find a parameter by ID from the processor
    juce::RangedAudioParameter* findParam (const juce::String& paramID);

    // Helper to initialise a slider + label pair
    void initSlider (juce::Slider& s, juce::Label& lbl, const juce::String& name, juce::RangedAudioParameter* p,
                     std::unique_ptr<juce::SliderParameterAttachment>& attach);

    // Processor ref
    NewProjectAudioProcessor& audioProcessor;

    // Controls
    juce::ToggleButton pushButton {"Push (away)"};

    juce::Slider threshS, ratioS, depthS;
    juce::Slider gAtkS, gRelS, aAtkS, aRelS;
    juce::Slider maxAzS, maxElS, ptsS;
    juce::Slider driveS;  juce::Label driveL;
    std::unique_ptr<juce::SliderParameterAttachment> driveA;


    juce::Label  threshL, ratioL, depthL;
    juce::Label  gAtkL, gRelL, aAtkL, aRelL;
    juce::Label  maxAzL, maxElL, ptsL;

    // Attachments
    std::unique_ptr<juce::ButtonParameterAttachment> pushA;
    std::unique_ptr<juce::SliderParameterAttachment> threshA, ratioA, depthA;
    std::unique_ptr<juce::SliderParameterAttachment> gAtkA, gRelA, aAtkA, aRelA;
    std::unique_ptr<juce::SliderParameterAttachment> maxAzA, maxElA, ptsA;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (NewProjectAudioProcessorEditor)
};
