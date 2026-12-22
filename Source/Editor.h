#pragma once

#include "Plugin.h"

// The front panel. There are two renders of the same panel, one dark and one with every lamp lit;
// a lit lamp is drawn by copying its area from the second. Nothing on it responds to the mouse.
class PluginEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit PluginEditor (PluginProcessor&);
    void paint (juce::Graphics&) override;

private:
    void timerCallback() override;
    juce::StringArray lampsFor (double sampleRate) const;
    void rescale (int pixelWidth);

    PluginProcessor& processorRef;
    juce::Image dark, lit, darkScaled, litScaled;
    juce::NamedValueSet lampAreas;
    juce::StringArray lampsOn;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PluginEditor)
};
