#include "Editor.h"
#include <BinaryData.h>

// Height of the switch strip, in the pixels of the 3600-wide panel render
static constexpr int stripHeight = 104;

PluginEditor::PluginEditor (PluginProcessor& p) : AudioProcessorEditor (p), processorRef (p)
{
    dark = juce::ImageFileFormat::loadFrom (Assets::faceplate_off_png, (size_t) Assets::faceplate_off_pngSize);
    lit  = juce::ImageFileFormat::loadFrom (Assets::faceplate_on_png, (size_t) Assets::faceplate_on_pngSize);

    const auto layout = juce::JSON::parse (juce::String::fromUTF8 (Assets::layout_json, Assets::layout_jsonSize));
    if (auto* lamps = layout["lamps"].getDynamicObject())
        lampAreas = lamps->getProperties();

    lettering = juce::Typeface::createSystemTypefaceFor (Assets::BarlowCondensedMedium_ttf, (size_t) Assets::BarlowCondensedMedium_ttfSize);
    lampsOn = lampsFor (processorRef.currentRate);
    shown24 = processorRef.word24->get();
    setOpaque (true);

    // The window can be resized, always in its own proportions
    const double aspect = (double) dark.getWidth() / (dark.getHeight() + stripHeight);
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
    const bool now24 = processorRef.word24->get();
    if (now != lampsOn || now24 != shown24)
    {
        lampsOn = now;
        shown24 = now24;
        refresh();
    }
}

juce::Rectangle<float> PluginEditor::panelArea() const
{
    return getLocalBounds().toFloat().withHeight ((float) getWidth() * (float) dark.getHeight() / (float) dark.getWidth());
}

juce::Rectangle<float> PluginEditor::choiceArea (int index) const
{
    const float unit = (float) getWidth() / (float) dark.getWidth();
    return { (1500.0f + 500.0f * (float) index) * unit, panelArea().getBottom() + 14.0f * unit, 480.0f * unit, 76.0f * unit };
}

void PluginEditor::mouseDown (const juce::MouseEvent& e)
{
    for (int i = 0; i < 2; ++i)
        if (choiceArea (i).contains (e.position) && processorRef.word24->get() != (i == 1))
        {
            processorRef.word24->beginChangeGesture();
            *processorRef.word24 = i == 1;
            processorRef.word24->endChangeGesture();
            shown24 = i == 1;
            refresh();
        }
}

void PluginEditor::mouseMove (const juce::MouseEvent& e)
{
    const bool over = choiceArea (0).contains (e.position) || choiceArea (1).contains (e.position);
    setMouseCursor (over ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
}

void PluginEditor::paintSwitch (juce::Graphics& g)
{
    const float unit = (float) getWidth() / (float) dark.getWidth();
    const auto strip = getLocalBounds().toFloat().withTop (panelArea().getBottom());
    g.setColour (juce::Colour (0xff0b0c0e));
    g.fillRect (strip);
    g.setFont (juce::Font (lettering).withHeight (54.0f * unit));

    g.setColour (juce::Colour (0xffa9b4bb));
    g.drawText ("INPUT WORD", juce::Rectangle<float> (1000.0f * unit, strip.getY(), 460.0f * unit, strip.getHeight()),
                juce::Justification::centredRight, false);

    const juce::String names[] { "FULL RESOLUTION", "24-BIT DITHERED" };
    for (int i = 0; i < 2; ++i)
    {
        const bool on = shown24 == (i == 1);
        const auto key = choiceArea (i);
        g.setColour (juce::Colour (on ? 0xff2b3035 : 0xff17191c));
        g.fillRoundedRectangle (key, 8.0f * unit);
        g.setColour (juce::Colour (on ? 0xff7f8b93 : 0xff3a4046));
        g.drawRoundedRectangle (key.reduced (1.5f * unit), 8.0f * unit, 3.0f * unit);
        g.setColour (juce::Colour (on ? 0xffc8f53c : 0xff1f3a2c));
        g.fillEllipse (juce::Rectangle<float> (24.0f * unit, 24.0f * unit).withCentre ({ key.getX() + 44.0f * unit, key.getCentreY() }));
        g.setColour (juce::Colour (on ? 0xfff2f5f7 : 0xff8c969d));
        g.drawText (names[i], key.withTrimmedLeft (72.0f * unit), juce::Justification::centredLeft, false);
    }
}

// Draws at once. Windows otherwise waits for the display's refresh signal, which virtual displays may never send
void PluginEditor::refresh()
{
    repaint();
    if (auto* peer = getPeer()) peer->performAnyPendingRepaintsNow();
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

    const auto fit = juce::AffineTransform::scale (panelArea().getWidth() / (float) darkScaled.getWidth(),
                                                   panelArea().getHeight() / (float) darkScaled.getHeight());
    g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
    g.drawImageTransformed (darkScaled, fit);
    paintSwitch (g);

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
