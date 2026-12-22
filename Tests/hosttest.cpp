// Loads the built VST3 the way a DAW does, runs audio through it and photographs its window.
//   hosttest <plugin.vst3> <screenshot.png> [24]   the last word photographs the 24-bit setting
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
    juce::AudioProcessorParameter* word = nullptr;
    for (auto* q : p->getParameters())
        if (q->getName (50) == "24-bit dithered input") word = q;
    check (word != nullptr && automatable <= 2, "the input word switch is the only parameter beyond the host's own bypass");
    if (word == nullptr) return 1;
    check (word->getValue() < 0.5f, "opens at full resolution");
    check (p->supportsDoublePrecisionProcessing(), "accepts 64-bit samples");

    // A tone far below the last bit of a 24-bit word, on top of identical plugin noise
    auto faintTone = [&] (bool cut)
    {
        std::vector<double> run[2];
        for (int pass = 0; pass < 2; ++pass)
        {
            auto q = formats.createPluginInstance (*found[0], 48000.0, 512, error);
            q->enableAllBuses();
            for (auto* r : q->getParameters())
                if (r->getName (50) == "24-bit dithered input") r->setValueNotifyingHost (cut ? 1.0f : 0.0f);
            q->setProcessingPrecision (juce::AudioProcessor::doublePrecision);
            q->prepareToPlay (48000.0, 512);
            juce::AudioBuffer<double> d (2, 512);
            juce::MidiBuffer none;
            for (int n = 0; n < 96; ++n)
            {
                for (int i = 0; i < 512; ++i)
                    for (int c = 0; c < 2; ++c)
                        d.setSample (c, i, pass * 1.0e-9 * std::sin (juce::MathConstants<double>::twoPi * 1000.0 * (n * 512 + i) / 48000.0));
                q->processBlock (d, none);
                if (n >= 48) for (int i = 0; i < 512; ++i) run[pass].push_back (d.getSample (0, i));
            }
        }
        double re = 0.0, im = 0.0, error2 = 0.0;
        const auto count = run[0].size();
        for (size_t i = 0; i < count; ++i)
        {
            const double a = juce::MathConstants<double>::twoPi * 1000.0 * (double) i / 48000.0;
            const double v = run[1][i] - run[0][i];
            re += v * std::cos (a) * 2.0 / (double) count;
            im += v * std::sin (a) * 2.0 / (double) count;
        }
        for (size_t i = 0; i < count; ++i)
        {
            const double a = juce::MathConstants<double>::twoPi * 1000.0 * (double) i / 48000.0;
            const double e = run[1][i] - run[0][i] - re * std::cos (a) - im * std::sin (a);
            error2 += e * e / (double) count;
        }
        std::cout << "tone at -180 dBFS, 24-bit " << (cut ? "on" : "off") << ": level " << std::hypot (re, im) << " error " << std::sqrt (error2) << "\n";
        return std::make_pair (std::hypot (re, im), std::sqrt (error2));
    };
    const auto full = faintTone (false);
    check (std::abs (full.first - 1.0e-9) < 1.0e-11 && full.second < 1.0e-11, "full resolution carries a -180 dBFS tone intact");
    check (faintTone (true).second > 1.0e-9, "the 24-bit setting limits the word");

    word->setValueNotifyingHost (1.0f);
    pump (100);
    juce::MemoryBlock saved;
    p->getStateInformation (saved);
    word->setValueNotifyingHost (0.0f);
    pump (100);
    p->setStateInformation (saved.getData(), (int) saved.getSize());
    pump (100);
    check (word->getValue() > 0.5f, "the switch is saved with the session");
    word->setValueNotifyingHost (argc > 3 ? 1.0f : 0.0f);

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
