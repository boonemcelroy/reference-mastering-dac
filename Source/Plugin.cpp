#include "Plugin.h"
#include "Editor.h"

PluginProcessor::PluginProcessor()
    : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo())
                                       .withOutput ("Output", juce::AudioChannelSet::stereo()))
{
    addParameter (word24 = new juce::AudioParameterBool (juce::ParameterID { "word24", 1 }, "24-bit dithered input", false));
}

void PluginProcessor::getStateInformation (juce::MemoryBlock& data)
{
    juce::XmlElement state ("DA2");
    state.setAttribute ("word24", word24->get());
    copyXmlToBinary (state, data);
}

void PluginProcessor::setStateInformation (const void* data, int size)
{
    // Sessions saved with 1.0 hold nothing here and open at full resolution
    const auto state = getXmlFromBinary (data, size);
    *word24 = state != nullptr && state->hasTagName ("DA2") && state->getBoolAttribute ("word24", false);
}

bool PluginProcessor::isBusesLayoutSupported (const BusesLayout& layout) const
{
    const auto in = layout.getMainInputChannelSet();
    return in == layout.getMainOutputChannelSet()
        && (in == juce::AudioChannelSet::stereo() || in == juce::AudioChannelSet::mono());
}

void PluginProcessor::prepareToPlay (double sampleRate, int)
{
    converter.prepare (sampleRate);
    dry.assign ((size_t) std::max (1, converter.latencySamples()), { 0.0, 0.0 });
    dryIndex = 0;
    currentRate = sampleRate;
    setLatencySamples (converter.latencySamples());
}

void PluginProcessor::reset()
{
    converter.reset();
    std::fill (dry.begin(), dry.end(), std::array<double, 2> { 0.0, 0.0 });
}

template <typename Sample>
void PluginProcessor::run (juce::AudioBuffer<Sample>& buffer, bool bypassed)
{
    juce::ScopedNoDenormals noDenormals;
    const int channels = buffer.getNumChannels();
    if (channels == 0 || dry.empty()) return;

    converter.setInputWord (word24->get() ? da2::InputWord::Dithered24 : da2::InputWord::Full);

    auto* left = buffer.getWritePointer (0);
    auto* right = channels > 1 ? buffer.getWritePointer (1) : left;

    for (int i = 0; i < buffer.getNumSamples(); ++i)
    {
        double l = std::isfinite (left[i]) ? (double) left[i] : 0.0;
        double r = std::isfinite (right[i]) ? (double) right[i] : 0.0;

        // The converter keeps running while bypassed, so switching back is seamless
        const auto delayed = dry[dryIndex];
        dry[dryIndex] = { l, r };
        dryIndex = dryIndex + 1 == dry.size() ? 0 : dryIndex + 1;
        converter.process (l, r);

        left[i] = (Sample) (bypassed ? delayed[0] : l);
        if (channels > 1) right[i] = (Sample) (bypassed ? delayed[1] : r);
    }
}

juce::AudioProcessorEditor* PluginProcessor::createEditor() { return new PluginEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new PluginProcessor(); }
