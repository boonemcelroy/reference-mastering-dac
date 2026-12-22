#pragma once

#include "Plugin.h"

// The front panel. There are two renders of the same panel, one dark and one with every lamp lit;
// a lit lamp is drawn by copying its area from the second. The panel itself does not respond to the
// mouse. The strip below it, which the hardware does not have, holds the input word switch.
class PluginEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit PluginEditor (PluginProcessor&);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;

private:
    void timerCallback() override;
    juce::StringArray lampsFor (double sampleRate) const;
    void refresh();
    void rescale (int pixelWidth);
    void paintSwitch (juce::Graphics&);
    juce::Rectangle<float> panelArea() const;
    juce::Rectangle<float> choiceArea (int index) const;       // 0 is full resolution, 1 is 24-bit

    PluginProcessor& processorRef;
    juce::Image dark, lit, darkScaled, litScaled;
    juce::NamedValueSet lampAreas;
    juce::StringArray lampsOn;
    juce::Typeface::Ptr lettering;
    bool shown24 = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PluginEditor)
};
