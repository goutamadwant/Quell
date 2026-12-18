// Offline checks for the DSP core. Build:
//   clang++ -std=c++17 -O2 Tests/engine_test.cpp -o engine_test && ./engine_test

#include "../Source/dsp/ResonanceEngine.h"

#include <chrono>
#include <cstdio>
#include <random>

using namespace quell;

static const double sr = 48000.0;
static const double twoPi = 6.283185307179586;
static int failures = 0;

static void check (bool ok, const char* what)
{
    std::printf ("  [%s] %s\n", ok ? "PASS" : "FAIL", what);
    if (! ok) ++failures;
}

// amplitude (dB) of a sinusoid at f, measured over the last `len` samples
static double toneDb (const std::vector<float>& x, double f, int len)
{
    double re = 0, im = 0;
    const size_t start = x.size() - (size_t) len;
    for (int i = 0; i < len; ++i)
    {
        const double w = 0.5 - 0.5 * std::cos (twoPi * i / len);
        re += w * x[start + (size_t) i] * std::cos (twoPi * f * i / sr);
        im += w * x[start + (size_t) i] * std::sin (twoPi * f * i / sr);
    }
    return 20.0 * std::log10 (std::sqrt (re * re + im * im) * 4.0 / len + 1e-12);
}

// power (dB) in a band, via a brute-force DFT over the last `len` samples
static double bandDb (const std::vector<float>& x, double f0, double f1, int len)
{
    double sum = 0;
    int count = 0;
    const size_t start = x.size() - (size_t) len;
    for (double f = f0; f <= f1; f += sr / len, ++count)
    {
        double re = 0, im = 0;
        for (int i = 0; i < len; ++i)
        {
            const double w = 0.5 - 0.5 * std::cos (twoPi * i / len);
            re += w * x[start + (size_t) i] * std::cos (twoPi * f * i / sr);
            im += w * x[start + (size_t) i] * std::sin (twoPi * f * i / sr);
        }
        sum += re * re + im * im;
    }
    return 10.0 * std::log10 (sum / std::max (1, count) + 1e-20);
}

static std::vector<float> noise (int n, float amp, unsigned seed)
{
    std::mt19937 rng (seed);
    std::normal_distribution<float> d (0.0f, amp);
    std::vector<float> x ((size_t) n);
    for (auto& v : x) v = d (rng);
    return x;
}

// two-pole resonator
static std::vector<float> resonate (const std::vector<float>& in, double f, double r)
{
    std::vector<float> out (in.size());
    double y1 = 0, y2 = 0;
    const double a1 = 2 * r * std::cos (twoPi * f / sr), a2 = -r * r;
    for (size_t i = 0; i < in.size(); ++i)
    {
        const double y = in[i] + a1 * y1 + a2 * y2;
        y2 = y1; y1 = y;
        out[i] = (float) (y * (1 - r));
    }
    return out;
}

static void run (ResonanceEngine& e, std::vector<float>& l, std::vector<float>& r, int block = 256)
{
    for (size_t p = 0; p < l.size(); p += (size_t) block)
    {
        const int n = (int) std::min ((size_t) block, l.size() - p);
        float* io[2] = { l.data() + p, r.data() + p };
        e.process (io, 2, n);
    }
}

int main()
{
    const int len = 48000 * 3;
    const int win = 32768;

    //--------------------------------------------------------------------------
    std::printf ("1. Transparency (depth 0 must be a pure delay)\n");
    {
        ResonanceEngine e; e.prepare (sr, 2);
        Params p; p.depth = 0.0f; e.setParams (p); e.reset();

        auto in = noise (len, 0.2f, 1);
        auto l = in, r = in;
        run (e, l, r, 173);

        double maxErr = 0;
        const int lat = e.latency();
        for (int i = lat; i < len; ++i)
            maxErr = std::max (maxErr, (double) std::fabs (l[(size_t) i] - in[(size_t) (i - lat)]));

        std::printf ("  latency %d samples, max error %.2e\n", lat, maxErr);
        check (maxErr < 1e-4, "bit-transparent within float tolerance");
    }

    //--------------------------------------------------------------------------
    std::printf ("2. Noise with a ringing 3 kHz resonance\n");
    {
        ResonanceEngine e; e.prepare (sr, 2);
        Params p; e.setParams (p); e.reset();

        auto base = noise (len, 0.05f, 2);
        auto ring = resonate (noise (len, 1.0f, 3), 3000.0, 0.997);
        std::vector<float> in ((size_t) len);
        for (int i = 0; i < len; ++i) in[(size_t) i] = base[(size_t) i] + ring[(size_t) i];

        auto l = in, r = in;
        run (e, l, r);

        const double peakIn = bandDb (in, 2960, 3040, win), peakOut = bandDb (l, 2960, 3040, win);
        const double refIn = bandDb (in, 900, 1100, win),   refOut = bandDb (l, 900, 1100, win);
        const double hiIn = bandDb (in, 9000, 9300, win),   hiOut = bandDb (l, 9000, 9300, win);

        std::printf ("  resonance above 1 kHz floor: in %.1f dB, out %.1f dB\n", peakIn - refIn, peakOut - refOut);
        std::printf ("  change at 3 kHz %.1f dB, at 1 kHz %.1f dB, at 9 kHz %.1f dB\n",
                     peakOut - peakIn, refOut - refIn, hiOut - hiIn);

        check (peakOut - peakIn < -6.0, "resonance reduced by more than 6 dB");
        check (std::fabs (refOut - refIn) < 2.0 && std::fabs (hiOut - hiIn) < 2.0, "rest of the spectrum within 2 dB");
    }

    //--------------------------------------------------------------------------
    std::printf ("3. Tonal source: 220 Hz saw, flat vs. with one resonant harmonic\n");
    {
        auto makeSaw = [&] (double boostDb, int boostHarm)
        {
            std::vector<float> x ((size_t) len, 0.0f);
            for (int h = 1; h * 220.0 < 16000.0; ++h)
            {
                double a = 0.2 / h;
                if (h == boostHarm) a *= std::pow (10.0, boostDb / 20.0);
                for (int i = 0; i < len; ++i)
                    x[(size_t) i] += (float) (a * std::sin (twoPi * 220.0 * h * i / sr));
            }
            return x;
        };

        double worstFlat = 0;
        {
            ResonanceEngine e; e.prepare (sr, 2);
            Params p; e.setParams (p); e.reset();
            auto in = makeSaw (0, 0);
            auto l = in, r = in;
            run (e, l, r);
            for (int h = 1; h <= 40; ++h)
                worstFlat = std::min (worstFlat, toneDb (l, 220.0 * h, win) - toneDb (in, 220.0 * h, win));
            std::printf ("  flat saw: largest reduction on any of 40 harmonics %.1f dB\n", worstFlat);
        }

        for (double f0 : { 110.0, 440.0, 1000.0, 2000.0 })      // informational
        {
            ResonanceEngine e; e.prepare (sr, 2);
            Params p; e.setParams (p); e.reset();
            std::vector<float> in ((size_t) len, 0.0f);
            for (int h = 1; h * f0 < 16000.0; ++h)
                for (int i = 0; i < len; ++i)
                    in[(size_t) i] += (float) (0.2 / h * std::sin (twoPi * f0 * h * i / sr));
            auto l = in, r = in;
            run (e, l, r);
            std::printf ("  flat saw %.0f Hz: harmonics 1..4 change %.1f / %.1f / %.1f / %.1f dB\n", f0,
                         toneDb (l, f0, win) - toneDb (in, f0, win), toneDb (l, f0 * 2, win) - toneDb (in, f0 * 2, win),
                         toneDb (l, f0 * 3, win) - toneDb (in, f0 * 3, win), toneDb (l, f0 * 4, win) - toneDb (in, f0 * 4, win));
        }

        ResonanceEngine e; e.prepare (sr, 2);
        Params p; e.setParams (p); e.reset();
        auto in = makeSaw (15.0, 11);    // 2420 Hz sticks out by 15 dB
        auto l = in, r = in;
        run (e, l, r);

        const double dRes = toneDb (l, 220.0 * 11, win) - toneDb (in, 220.0 * 11, win);
        const double dLow = toneDb (l, 220.0 * 3, win) - toneDb (in, 220.0 * 3, win);
        const double dHigh = toneDb (l, 220.0 * 30, win) - toneDb (in, 220.0 * 30, win);
        std::printf ("  resonant harmonic %.1f dB, 3rd harmonic %.1f dB, 30th harmonic %.1f dB\n", dRes, dLow, dHigh);

        check (worstFlat > -4.0, "flat harmonic series is left mostly alone");
        check (dRes < -6.0, "resonant harmonic reduced by more than 6 dB");
        check (dRes < dLow - 4.0 && dRes < dHigh - 4.0, "reduction is targeted at the resonance");
    }

    //--------------------------------------------------------------------------
    std::printf ("4. Mid/side: resonance only in the side channel\n");
    {
        auto mid = noise (len, 0.05f, 5);
        auto side = resonate (noise (len, 1.0f, 6), 5000.0, 0.997);
        for (auto& v : side) v *= 0.5f;
        auto midTone = mid;
        for (int i = 0; i < len; ++i)                       // a mid-only tone at the same frequency
            midTone[(size_t) i] += (float) (0.0 * i);

        std::vector<float> l ((size_t) len), r ((size_t) len);
        for (int i = 0; i < len; ++i)
        {
            l[(size_t) i] = mid[(size_t) i] + side[(size_t) i];
            r[(size_t) i] = mid[(size_t) i] - side[(size_t) i];
        }

        ResonanceEngine e; e.prepare (sr, 2);
        Params p; p.midSide = true; p.link = 0.0f; e.setParams (p); e.reset();
        auto lo = l, ro = r;
        run (e, lo, ro);

        std::vector<float> mIn ((size_t) len), sIn ((size_t) len), mOut ((size_t) len), sOut ((size_t) len);
        for (int i = 0; i < len; ++i)
        {
            mIn[(size_t) i] = 0.5f * (l[(size_t) i] + r[(size_t) i]);   sIn[(size_t) i] = 0.5f * (l[(size_t) i] - r[(size_t) i]);
            mOut[(size_t) i] = 0.5f * (lo[(size_t) i] + ro[(size_t) i]); sOut[(size_t) i] = 0.5f * (lo[(size_t) i] - ro[(size_t) i]);
        }

        const double dSide = bandDb (sOut, 4960, 5040, win) - bandDb (sIn, 4960, 5040, win);
        const double dMid = bandDb (mOut, 4960, 5040, win) - bandDb (mIn, 4960, 5040, win);
        std::printf ("  5 kHz change: side %.1f dB, mid %.1f dB\n", dSide, dMid);

        check (dSide < -6.0, "side resonance reduced");
        check (std::fabs (dMid) < 2.0, "mid left alone when unlinked");
    }

    //--------------------------------------------------------------------------
    std::printf ("5. Delta + bypass\n");
    {
        auto in = noise (len, 0.1f, 7);
        auto ring = resonate (noise (len, 1.0f, 8), 3000.0, 0.997);
        for (int i = 0; i < len; ++i) in[(size_t) i] += ring[(size_t) i];

        ResonanceEngine e; e.prepare (sr, 2);
        Params p; e.setParams (p); e.reset();
        auto wet = in, wetR = in;
        run (e, wet, wetR);

        ResonanceEngine d; d.prepare (sr, 2);
        p.delta = true; d.setParams (p); d.reset();
        auto del = in, delR = in;
        run (d, del, delR);

        double maxErr = 0;
        const int lat = e.latency();
        for (int i = lat; i < len; ++i)
            maxErr = std::max (maxErr, (double) std::fabs (wet[(size_t) i] + del[(size_t) i] - in[(size_t) (i - lat)]));
        check (maxErr < 1e-4, "processed + delta reconstructs the input");

        ResonanceEngine b; b.prepare (sr, 2);
        p.delta = false; p.bypass = true; b.setParams (p); b.reset();
        auto byp = in, bypR = in;
        run (b, byp, bypR);
        maxErr = 0;
        for (int i = lat; i < len; ++i)
            maxErr = std::max (maxErr, (double) std::fabs (byp[(size_t) i] - in[(size_t) (i - lat)]));
        check (maxErr < 1e-4, "bypass is a latency-matched pass-through");
    }

    //--------------------------------------------------------------------------
    std::printf ("6. Hard vs. soft mode (same material at -6 dB and at -46 dB)\n");
    {
        auto base = noise (len, 0.1f, 11);
        auto ring = resonate (noise (len, 1.0f, 12), 3000.0, 0.997);
        std::vector<float> loud ((size_t) len);
        for (int i = 0; i < len; ++i) loud[(size_t) i] = 2.0f * (base[(size_t) i] + ring[(size_t) i]);
        auto quiet = loud;
        for (auto& v : quiet) v *= 0.01f;

        auto reductionAt3k = [&] (const std::vector<float>& in, bool hardMode)
        {
            ResonanceEngine e; e.prepare (sr, 2);
            Params p; p.hard = hardMode; e.setParams (p); e.reset();
            auto l = in, r = in;
            run (e, l, r);
            return bandDb (l, 2960, 3040, win) - bandDb (in, 2960, 3040, win);
        };

        const double softLoud = reductionAt3k (loud, false), softQuiet = reductionAt3k (quiet, false);
        const double hardLoud = reductionAt3k (loud, true),  hardQuiet = reductionAt3k (quiet, true);
        std::printf ("  soft: loud %.1f dB, quiet %.1f dB    hard: loud %.1f dB, quiet %.1f dB\n",
                     softLoud, softQuiet, hardLoud, hardQuiet);

        check (std::fabs (softLoud - softQuiet) < 0.5, "soft mode is level independent");
        check (hardLoud < softLoud - 1.5, "hard mode reduces loud material more than soft mode");
        check (hardQuiet > -1.0, "hard mode leaves quiet material alone");
    }

    //--------------------------------------------------------------------------
    std::printf ("7. External sidechain\n");
    {
        auto in = noise (len, 0.1f, 13);                                  // main: flat noise
        auto key = resonate (noise (len, 1.0f, 14), 3000.0, 0.997);       // sidechain: 3 kHz resonance
        auto keyNoise = noise (len, 0.05f, 15);
        for (int i = 0; i < len; ++i) key[(size_t) i] += keyNoise[(size_t) i];

        auto runSc = [&] (bool enabled, bool feed)
        {
            ResonanceEngine e; e.prepare (sr, 2);
            Params p; p.sidechain = enabled; e.setParams (p); e.reset();
            auto l = in, r = in;
            for (size_t pos = 0; pos < l.size(); pos += 256)
            {
                const int n = (int) std::min ((size_t) 256, l.size() - pos);
                float* io[2] = { l.data() + pos, r.data() + pos };
                const float* sc[1] = { key.data() + pos };                // mono sidechain feeding both channels
                e.process (io, 2, n, feed ? sc : nullptr, feed ? 1 : 0);
            }
            return l;
        };

        auto on = runSc (true, true), off = runSc (false, true), unfed = runSc (true, false);
        const double dOn = bandDb (on, 2960, 3040, win) - bandDb (in, 2960, 3040, win);
        const double dOn1k = bandDb (on, 900, 1100, win) - bandDb (in, 900, 1100, win);
        const double dOff = bandDb (off, 2960, 3040, win) - bandDb (in, 2960, 3040, win);
        const double dUnfed = bandDb (unfed, 2960, 3040, win) - bandDb (in, 2960, 3040, win);
        std::printf ("  3 kHz change in the main signal: sidechain on %.1f dB (1 kHz %.1f dB), off %.1f dB, on but not connected %.1f dB\n",
                     dOn, dOn1k, dOff, dUnfed);

        check (dOn < -6.0, "sidechain resonance is carved out of the main signal");
        check (std::fabs (dOn1k) < 2.0, "main signal untouched away from the sidechain resonance");
        check (std::fabs (dOff) < 1.5, "sidechain ignored while switched off");
        check (std::fabs (dOff - dUnfed) < 0.2, "falls back to the input when nothing is connected");
    }

    //--------------------------------------------------------------------------
    std::printf ("8. CPU\n");
    for (double rate : { 48000.0, 96000.0, 192000.0 })
    {
        ResonanceEngine e; e.prepare (rate, 2);
        Params p; e.setParams (p); e.reset();
        const int n = (int) rate * 10;
        auto l = noise (n, 0.1f, 9), r = noise (n, 0.1f, 10);

        const auto t0 = std::chrono::steady_clock::now();
        run (e, l, r, 512);
        const double sec = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
        std::printf ("  %.0f Hz stereo: %.2f %% of real time (FFT %d)\n", rate, 100.0 * sec / 10.0, e.latency());
        if (rate == 48000.0) check (sec / 10.0 < 0.05, "under 5 % of one core at 48 kHz");
    }

    std::printf ("\n%s (%d failure%s)\n", failures == 0 ? "ALL PASSED" : "FAILED", failures, failures == 1 ? "" : "s");
    return failures == 0 ? 0 : 1;
}
