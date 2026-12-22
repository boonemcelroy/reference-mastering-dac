#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "Converter.h"

class PluginProcessor : public juce::AudioProcessor
{
public:
    PluginProcessor();

    void prepareToPlay (double sampleRate, int blockSize) override;
    void releaseResources() override {}
    void reset() override;
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    bool supportsDoublePrecisionProcessing() const override { return true; }

    void processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer&) override          { run (b, false); }
    void processBlock (juce::AudioBuffer<double>& b, juce::MidiBuffer&) override         { run (b, false); }
    void processBlockBypassed (juce::AudioBuffer<float>& b, juce::MidiBuffer&) override  { run (b, true); }
    void processBlockBypassed (juce::AudioBuffer<double>& b, juce::MidiBuffer&) override { run (b, true); }

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.01; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    // Off: full resolution. On: the 24-bit dithered word that the hardware's digital input carries
    juce::AudioParameterBool* word24 = nullptr;

    // Read by the front panel's rate lamps
    std::atomic<double> currentRate { 0.0 };

private:
    template <typename Sample> void run (juce::AudioBuffer<Sample>&, bool bypassed);

    da2::Converter converter;
    std::vector<std::array<double, 2>> dry;
    size_t dryIndex = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PluginProcessor)
};
