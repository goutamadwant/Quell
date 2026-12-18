// Renders the plugin editor to a PNG after running some test audio through the processor.
// Usage: QuellSnapshot out.png [ms|sc]   (ms = mid/side, sc = sidechain + hard mode)

#include "../Source/PluginEditor.h"

#include <random>

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;

    const juce::File out = juce::File::getCurrentWorkingDirectory().getChildFile (argc > 1 ? argv[1] : "quell.png");
    const juce::String option (argc > 2 ? argv[2] : "");
    const bool midSide = option == "ms", useSc = option == "sc";

    QuellProcessor proc;
    const double sr = 48000.0;
    const int block = 512;
    if (useSc)
    {
        auto layout = proc.getBusesLayout();
        layout.inputBuses.set (1, juce::AudioChannelSet::stereo());
        if (! proc.setBusesLayout (layout))
            std::printf ("sidechain layout rejected\n");
    }

    proc.setRateAndBufferSizeDetails (sr, block);
    proc.prepareToPlay (sr, block);

    auto set = [&proc] (const juce::String& id, float v)
    {
        auto* p = proc.apvts.getParameter (id);
        p->setValueNotifyingHost (p->convertTo0to1 (v));
    };

    set (ids::bandGain (2), 6.0f);
    set (ids::bandGain (0), -8.0f);
    set (ids::lowCut, 60.0f);
    if (midSide) set (ids::mode, 1.0f);
    if (useSc) { set (ids::sidechain, 1.0f); set (ids::character, 1.0f); }

    // pink-ish noise with ringing resonances at 450 Hz, 2.6 kHz and 6.2 kHz
    std::mt19937 rng (1);
    std::normal_distribution<float> dist (0.0f, 1.0f);
    const double freqs[3] = { 450.0, 2600.0, 6200.0 };
    double y1[3] {}, y2[3] {}, lp = 0.0;

    juce::AudioBuffer<float> buffer (useSc ? 4 : 2, block);
    juce::MidiBuffer midi;

    for (int b = 0; b < 200; ++b)
    {
        for (int i = 0; i < block; ++i)
        {
            const double n = dist (rng);
            lp += 0.06 * (n - lp);
            double s = 0.25 * lp + 0.02 * n;

            for (int k = 0; k < 3; ++k)
            {
                const double r = 0.997;
                const double y = n + 2.0 * r * std::cos (juce::MathConstants<double>::twoPi * freqs[k] / sr) * y1[k] - r * r * y2[k];
                y2[k] = y1[k];
                y1[k] = y;
                s += y * (1.0 - r) * 0.5;
            }

            if (useSc)
            {
                // main: plain noise. sidechain: the resonant signal
                const float m = 0.1f * dist (rng);
                buffer.setSample (0, i, m);
                buffer.setSample (1, i, m);
                buffer.setSample (2, i, (float) s);
                buffer.setSample (3, i, (float) s);
            }
            else
            {
                buffer.setSample (0, i, (float) s);
                buffer.setSample (1, i, (float) s);
            }
        }

        proc.processBlock (buffer, midi);
    }

    std::unique_ptr<juce::AudioProcessorEditor> editor (proc.createEditor());

    if (auto* quellEditor = dynamic_cast<QuellEditor*> (editor.get()))
        for (int i = 0; i < 4; ++i)
            quellEditor->display.tick();

    const auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, 2.0f);

    out.deleteFile();
    juce::FileOutputStream stream (out);
    const bool ok = stream.openedOk() && juce::PNGImageFormat().writeImageToStream (image, stream);

    std::printf ("%s %s (%d x %d)\n", ok ? "wrote" : "FAILED to write", out.getFullPathName().toRawUTF8(),
                 image.getWidth(), image.getHeight());
    return ok ? 0 : 1;
}
