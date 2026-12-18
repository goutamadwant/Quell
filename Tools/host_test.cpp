// Loads the built Quell.vst3 through JUCE's VST3 host, the way a DAW would, and exercises it.
// Usage: QuellHostTest /path/to/Quell.vst3

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

static int failures = 0;

static void check (bool ok, const juce::String& what)
{
    std::printf ("  [%s] %s\n", ok ? "PASS" : "FAIL", what.toRawUTF8());
    if (! ok) ++failures;
}

static juce::AudioProcessorParameter* findParam (juce::AudioPluginInstance& p, const juce::String& name)
{
    for (auto* param : p.getParameters())
        if (param->getName (64) == name)
            return param;
    return nullptr;
}

// energy of a tone at `freq` in the last `len` samples of channel 0
static double toneDb (const std::vector<float>& x, double freq, double sr, int len)
{
    double re = 0, im = 0;
    const size_t start = x.size() - (size_t) len;
    for (int i = 0; i < len; ++i)
    {
        const double w = 0.5 - 0.5 * std::cos (juce::MathConstants<double>::twoPi * i / len);
        const double ph = juce::MathConstants<double>::twoPi * freq * i / sr;
        re += w * x[start + (size_t) i] * std::cos (ph);
        im += w * x[start + (size_t) i] * std::sin (ph);
    }
    return 20.0 * std::log10 (std::sqrt (re * re + im * im) * 4.0 / len + 1e-12);
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;

    if (argc < 2) { std::printf ("usage: QuellHostTest <Quell.vst3>\n"); return 2; }

    const double sr = 48000.0;
    const int block = 512;

    juce::VST3PluginFormat format;
    juce::OwnedArray<juce::PluginDescription> found;
    format.findAllTypesForFile (found, argv[1]);

    std::printf ("1. Scan\n");
    check (found.size() == 1, "host finds exactly one plug-in in the bundle");
    if (found.isEmpty()) return 1;

    const auto& desc = *found[0];
    std::printf ("  %s by %s, v%s, category %s, %d in / %d out\n", desc.name.toRawUTF8(), desc.manufacturerName.toRawUTF8(),
                 desc.version.toRawUTF8(), desc.category.toRawUTF8(), desc.numInputChannels, desc.numOutputChannels);
    check (desc.name == "Quell" && ! desc.isInstrument, "identifies as the Quell effect");

    juce::String error;
    auto plugin = format.createInstanceFromDescription (desc, sr, block, error);

    std::printf ("2. Instantiate\n");
    check (plugin != nullptr, "instance created" + (error.isEmpty() ? juce::String() : " (" + error + ")"));
    if (plugin == nullptr) return 1;

    std::printf ("  %d parameters, %d input buses, %d output buses\n", plugin->getParameters().size(),
                 plugin->getBusCount (true), plugin->getBusCount (false));
    check (plugin->getBusCount (true) == 2, "exposes a second (sidechain) input bus");
    check (findParam (*plugin, "Depth") && findParam (*plugin, "Mode") && findParam (*plugin, "External Sidechain")
           && findParam (*plugin, "Stereo Mode") && findParam (*plugin, "Band 3 Sensitivity"),
           "host sees the expected parameters");

    std::printf ("3. Sidechain layout\n");
    auto layout = plugin->getBusesLayout();
    layout.inputBuses.set (1, juce::AudioChannelSet::stereo());
    check (plugin->setBusesLayout (layout), "host can enable a stereo sidechain bus");
    std::printf ("  channels in buffer: %d in, %d out\n", plugin->getTotalNumInputChannels(), plugin->getTotalNumOutputChannels());

    plugin->setRateAndBufferSizeDetails (sr, block);
    plugin->prepareToPlay (sr, block);
    std::printf ("  reported latency: %d samples\n", plugin->getLatencySamples());
    check (plugin->getLatencySamples() == 2048, "latency reported to the host");

    // main = noise + a strong 3 kHz tone ; sidechain = strong 6 kHz tone + a little noise
    juce::Random rng (7);
    const int numBlocks = 300;
    auto run = [&] (bool useSidechainSignal)
    {
        std::vector<float> out;
        juce::AudioBuffer<float> buffer (juce::jmax (plugin->getTotalNumInputChannels(), plugin->getTotalNumOutputChannels()), block);
        juce::MidiBuffer midi;
        juce::int64 n = 0;

        for (int b = 0; b < numBlocks; ++b)
        {
            for (int i = 0; i < block; ++i, ++n)
            {
                const float noise = 0.05f * (rng.nextFloat() * 2.0f - 1.0f);
                const float main = noise + 0.25f * (float) std::sin (juce::MathConstants<double>::twoPi * 3000.0 * (double) n / sr)
                                         + 0.02f * (float) std::sin (juce::MathConstants<double>::twoPi * 6000.0 * (double) n / sr);
                const float sc = 0.01f * (rng.nextFloat() * 2.0f - 1.0f)
                                 + (useSidechainSignal ? 0.25f * (float) std::sin (juce::MathConstants<double>::twoPi * 6000.0 * (double) n / sr) : 0.0f);

                buffer.setSample (0, i, main);
                buffer.setSample (1, i, main);
                for (int c = 2; c < buffer.getNumChannels(); ++c)
                    buffer.setSample (c, i, sc);
            }

            plugin->processBlock (buffer, midi);

            for (int i = 0; i < block; ++i)
                out.push_back (buffer.getSample (0, i));
        }

        return out;
    };

    auto setParam = [&] (const juce::String& name, float normalised)
    {
        if (auto* p = findParam (*plugin, name))
            p->setValueNotifyingHost (normalised);
    };

    std::printf ("4. Audio through the host\n");
    setParam ("Depth", 0.0f);
    const auto dry = run (false);
    setParam ("Depth", 0.5f);
    const auto wet = run (false);

    bool finite = true;
    for (float v : wet) finite = finite && std::isfinite (v);
    check (finite, "output is finite");

    const double d3k = toneDb (wet, 3000.0, sr, 32768) - toneDb (dry, 3000.0, sr, 32768);
    const double d6kSelf = toneDb (wet, 6000.0, sr, 32768) - toneDb (dry, 6000.0, sr, 32768);
    std::printf ("  sidechain off: 3 kHz tone %.1f dB, 6 kHz tone %.1f dB\n", d3k, d6kSelf);
    check (d3k < -4.0, "resonant 3 kHz tone is reduced");

    setParam ("External Sidechain", 1.0f);
    const auto keyed = run (true);
    const double k3k = toneDb (keyed, 3000.0, sr, 32768) - toneDb (dry, 3000.0, sr, 32768);
    const double k6k = toneDb (keyed, 6000.0, sr, 32768) - toneDb (dry, 6000.0, sr, 32768);
    std::printf ("  sidechain on (6 kHz key): 3 kHz tone %.1f dB, 6 kHz tone %.1f dB\n", k3k, k6k);
    check (k6k < -4.0 && k3k > -1.5, "with the sidechain on, the key's frequency is removed instead");
    setParam ("External Sidechain", 0.0f);

    std::printf ("5. State save / restore\n");
    setParam ("Depth", 0.83f);
    setParam ("Mode", 1.0f);
    setParam ("Stereo Mode", 1.0f);
    juce::MemoryBlock state;
    plugin->getStateInformation (state);
    setParam ("Depth", 0.1f);
    setParam ("Mode", 0.0f);
    setParam ("Stereo Mode", 0.0f);
    plugin->setStateInformation (state.getData(), (int) state.getSize());
    juce::MessageManager::getInstance()->runDispatchLoopUntil (200);

    const float depthBack = findParam (*plugin, "Depth")->getValue();
    std::printf ("  state is %d bytes; depth restored to %.2f, mode '%s', stereo mode '%s'\n", (int) state.getSize(), depthBack,
                 findParam (*plugin, "Mode")->getCurrentValueAsText().toRawUTF8(),
                 findParam (*plugin, "Stereo Mode")->getCurrentValueAsText().toRawUTF8());
    check (std::abs (depthBack - 0.83f) < 0.01f && findParam (*plugin, "Mode")->getValue() > 0.5f
           && findParam (*plugin, "Stereo Mode")->getValue() > 0.5f, "parameters survive a save / restore");

    std::printf ("6. Editor\n");
    check (plugin->hasEditor(), "plug-in reports an editor");
    {
        std::unique_ptr<juce::AudioProcessorEditor> editor (plugin->createEditorIfNeeded());
        check (editor != nullptr, "editor opens in the host");

        if (editor != nullptr)
        {
            editor->addToDesktop (0);
            editor->setVisible (true);
            juce::MessageManager::getInstance()->runDispatchLoopUntil (500);
            std::printf ("  editor size %d x %d\n", editor->getWidth(), editor->getHeight());
            check (editor->getWidth() >= 900 && editor->getHeight() >= 500, "editor has its expected size");
        }
    }

    plugin->releaseResources();
    plugin.reset();

    std::printf ("\n%s (%d failure%s)\n", failures == 0 ? "ALL PASSED" : "FAILED", failures, failures == 1 ? "" : "s");
    return failures == 0 ? 0 : 1;
}
