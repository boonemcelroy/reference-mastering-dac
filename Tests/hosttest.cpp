// Loads the built VST3 the way a DAW does, runs audio through it and photographs its window.
//   hosttest <plugin.vst3> <screenshot.png>
#include <JuceHeader.h>
#include <iostream>

static void pump (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); }

int main (int argc, char** argv)
{
    if (argc < 3) return 1;
    juce::ScopedJuceInitialiser_GUI gui;
    juce::AudioPluginFormatManager formats;
    formats.addDefaultFormats();
    juce::OwnedArray<juce::PluginDescription> found;
    juce::KnownPluginList list;
    list.scanAndAddDragAndDroppedFiles (formats, juce::StringArray (argv[1]), found);
    if (found.isEmpty()) { std::cout << "FAIL no plugin found\n"; return 1; }

    juce::String error;
    int failures = 0;
    auto check = [&] (bool ok, const juce::String& what) { std::cout << (ok ? "ok   " : "FAIL ") << what << "\n"; failures += ok ? 0 : 1; };

    for (double rate : { 44100.0, 48000.0, 88200.0, 96000.0, 176400.0, 192000.0, 352800.0, 384000.0 })
        for (int block : { 1, 64, 333, 2048, 8192 })
        {
            auto p = formats.createPluginInstance (*found[0], rate, block, error);
            if (p == nullptr) { std::cout << "FAIL " << error << "\n"; return 1; }
            p->enableAllBuses();
            p->prepareToPlay (rate, block);
            const int latency = p->getLatencySamples();
            const int total = std::max ((int) (rate * 0.25), 4 * block);
            double worst = 0.0;
            juce::MidiBuffer midi;
            juce::AudioBuffer<float> b (2, block);
            for (int n = 0; n + block <= total; n += block)
            {
                for (int i = 0; i < block; ++i)
                    for (int c = 0; c < 2; ++c)
                        b.setSample (c, i, 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * 1000.0 * (n + i) / rate));
                p->processBlock (b, midi);
                for (int i = 0; i < block; ++i)
                    if (n + i > latency + rate * 0.1)
                        for (int c = 0; c < 2; ++c)
                            worst = std::max (worst, std::abs (b.getSample (c, i)
                                - 0.5 * std::sin (juce::MathConstants<double>::twoPi * 1000.0 * (n + i - latency) / rate)));
            }
            check (worst < 0.02 && worst > 0.0, "rate " + juce::String (rate) + " block " + juce::String (block)
                   + " latency " + juce::String (latency) + " worst difference from the delayed input " + juce::String (worst, 6));
            p->releaseResources();
        }

    auto p = formats.createPluginInstance (*found[0], 48000.0, 512, error);
    p->enableAllBuses();
    p->prepareToPlay (48000.0, 512);
    int automatable = 0;
    for (auto* q : p->getParameters())
        if (q->isAutomatable()) { ++automatable; std::cout << "parameter: " << q->getName (50) << "\n"; }
    check (automatable <= 1, "no user parameters beyond the host's own bypass");

    std::unique_ptr<juce::AudioProcessorEditor> editor (p->createEditorIfNeeded());
    check (editor != nullptr, "editor opens");
    if (editor == nullptr) return 1;
    editor->setOpaque (true);
    editor->addToDesktop (juce::ComponentPeer::windowAppearsOnTaskbar | juce::ComponentPeer::windowHasTitleBar);
    editor->setTopLeftPosition (0, 0);
    editor->setVisible (true);
    juce::AudioBuffer<float> b (2, 512);
    juce::MidiBuffer midi;
    for (int n = 0; n < 200; ++n)
    {
        for (int i = 0; i < 512; ++i)
        {
            const double t = (n * 512 + i) / 48000.0;
            b.setSample (0, i, (float) (0.40 * std::sin (2765.0 * t)));
            b.setSample (1, i, (float) (0.16 * std::sin (2765.0 * t)));
        }
        p->processBlock (b, midi);
        pump (10);
    }
    std::cout << "editor " << editor->getWidth() << " x " << editor->getHeight() << "\n";
    juce::ChildProcess shot;
    shot.start (juce::StringArray { "import", "-window", "root", argv[2] });
    while (shot.isRunning())
    {
        p->processBlock (b, midi);
        pump (10);
    }
    editor.reset();
    p.reset();
    std::cout << (failures == 0 ? "all passed\n" : "FAILURES\n");
    return failures == 0 ? 0 : 1;
}
