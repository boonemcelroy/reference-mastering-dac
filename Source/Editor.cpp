#include "Editor.h"
#include <BinaryData.h>

PluginEditor::PluginEditor (PluginProcessor& p) : AudioProcessorEditor (p), processorRef (p)
{
    dark = juce::ImageFileFormat::loadFrom (Assets::faceplate_off_png, (size_t) Assets::faceplate_off_pngSize);
    lit  = juce::ImageFileFormat::loadFrom (Assets::faceplate_on_png, (size_t) Assets::faceplate_on_pngSize);

    const auto layout = juce::JSON::parse (juce::String::fromUTF8 (Assets::layout_json, Assets::layout_jsonSize));
    if (auto* lamps = layout["lamps"].getDynamicObject())
        lampAreas = lamps->getProperties();

    lampsOn = lampsFor (processorRef.currentRate);
    setOpaque (true);

    // The window can be resized, always in the panel's own proportions
    const double aspect = (double) dark.getWidth() / dark.getHeight();
    setResizable (true, false);
    setResizeLimits (700, juce::roundToInt (700 / aspect), 2400, juce::roundToInt (2400 / aspect));
    getConstrainer()->setFixedAspectRatio (aspect);
    setSize (1300, juce::roundToInt (1300 / aspect));
    startTimerHz (10);
}

juce::StringArray PluginEditor::lampsFor (double rate) const
{
    if (rate <= 0.0) return {};

    // Input 1 is always the source. The rate lamps show the family, plus x2 for doubled rates.
    juce::StringArray on { "input1" };
    double base = rate;
    while (base > 50000.0) base *= 0.5;
    on.add (base > 46000.0 ? "48k" : base > 38000.0 ? "44k1" : "32k");
    if (rate > 50000.0) on.add ("x2");
    return on;
}

void PluginEditor::timerCallback()
{
    const auto now = lampsFor (processorRef.currentRate);
    if (now != lampsOn)
    {
        lampsOn = now;
        repaint();
    }
}

void PluginEditor::rescale (int width)
{
    if (darkScaled.getWidth() == width) return;
    const int height = juce::jmax (1, juce::roundToInt ((double) width * dark.getHeight() / dark.getWidth()));

    // Halve in steps before the final resize, so that small lettering stays clean
    auto shrink = [&] (juce::Image image)
    {
        while (image.getWidth() >= width * 2)
            image = image.rescaled (image.getWidth() / 2, juce::jmax (1, image.getHeight() / 2), juce::Graphics::highResamplingQuality);
        return image.rescaled (width, height, juce::Graphics::highResamplingQuality);
    };
    darkScaled = shrink (dark);
    litScaled = shrink (lit);
}

void PluginEditor::paint (juce::Graphics& g)
{
    // Work in physical pixels so that the panel is sharp on high-density displays
    const auto pixelScale = g.getInternalContext().getPhysicalPixelScaleFactor();
    rescale (juce::jlimit (1, dark.getWidth(), juce::roundToInt ((float) getWidth() * pixelScale)));

    const auto fit = juce::AffineTransform::scale ((float) getWidth() / (float) darkScaled.getWidth(),
                                                   (float) getHeight() / (float) darkScaled.getHeight());
    g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
    g.drawImageTransformed (darkScaled, fit);

    const float perPixel = (float) getWidth() / (float) dark.getWidth();
    for (const auto& name : lampsOn)
        if (const auto* area = lampAreas[juce::Identifier (name)].getArray())
            if (area->size() == 4)
            {
                juce::Graphics::ScopedSaveState state (g);
                g.reduceClipRegion ((juce::Rectangle<float> ((float) (*area)[0], (float) (*area)[1], (float) (*area)[2], (float) (*area)[3])
                                     * perPixel).getSmallestIntegerContainer());
                g.drawImageTransformed (litScaled, fit);
            }
}
