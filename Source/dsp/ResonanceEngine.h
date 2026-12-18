// Quell - adaptive resonance suppressor
// Framework-independent DSP core (no JUCE dependency, header-only).
//
// Algorithm overview (per STFT frame, per channel):
//   1. Power spectrum P[k] from a Hann-windowed FFT (75 % overlap).
//   2. F[k]  = constant-Q (fractional-octave) smoothing of P     -> "detail" spectrum.
//   3. M[k]  = constant-Q running maximum of F                   -> bridges harmonic gaps so
//              evenly-spaced partials of a tonal sound are not mistaken for resonances.
//   4. E[k]  = wide (1.5 oct) mean of M, re-estimated twice with peaks clamped
//              -> the "expected" spectral envelope, robust against the peaks themselves.
//   5. excess[k] = 10*log10(F/E). Whatever sticks out above the envelope by more than the
//              selectivity threshold is a resonance. The measure is level independent.
//   6. reduction[k] = slope(f) * softKnee(excess - threshold), where slope(f) combines
//              depth, the user sensitivity curve (4 bells), the range filters and balance.
//      Soft mode is level independent; Hard mode scales the reduction with input level.
//      With the sidechain enabled, steps 1-6 run on the sidechain signal instead.
//   7. Stereo link, per-bin attack/release ballistics, light smoothing across frequency.
//   8. The resulting zero-phase gain curve is applied to the spectrum and the signal is
//      resynthesised with weighted overlap-add. Latency = FFT size.

#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <vector>

namespace quell
{

//==============================================================================
class FFT
{
public:
    void init (int order)
    {
        n = 1 << order;
        rev.resize ((size_t) n);
        tw.resize ((size_t) n / 2);

        for (int i = 0; i < n; ++i)
        {
            int r = 0;
            for (int b = 0; b < order; ++b)
                if (i & (1 << b))
                    r |= 1 << (order - 1 - b);
            rev[(size_t) i] = r;
        }

        const double twoPi = 6.283185307179586476925;
        for (int k = 0; k < n / 2; ++k)
            tw[(size_t) k] = std::complex<float> ((float) std::cos (twoPi * k / n),
                                                  (float) -std::sin (twoPi * k / n));
    }

    // In-place complex FFT. The inverse is unscaled.
    void transform (std::complex<float>* d, bool inverse) const
    {
        for (int i = 0; i < n; ++i)
        {
            const int j = rev[(size_t) i];
            if (j > i)
                std::swap (d[i], d[j]);
        }

        for (int len = 2; len <= n; len <<= 1)
        {
            const int halfLen = len >> 1;
            const int step = n / len;

            for (int i = 0; i < n; i += len)
            {
                for (int j = 0; j < halfLen; ++j)
                {
                    const auto w = tw[(size_t) (j * step)];
                    const float wr = w.real();
                    const float wi = inverse ? -w.imag() : w.imag();

                    auto& a = d[i + j];
                    auto& b = d[i + j + halfLen];
                    const float br = b.real() * wr - b.imag() * wi;
                    const float bi = b.real() * wi + b.imag() * wr;
                    const float ar = a.real(), ai = a.imag();

                    a = { ar + br, ai + bi };
                    b = { ar - br, ai - bi };
                }
            }
        }
    }

    int size() const { return n; }

private:
    int n = 0;
    std::vector<int> rev;
    std::vector<std::complex<float>> tw;
};

//==============================================================================
struct Band
{
    float freq = 1000.0f;   // Hz
    float gainDb = 0.0f;    // sensitivity offset, +/- 12 dB
    float q = 1.0f;         // 0.3 .. 6
};

struct Params
{
    static constexpr int numBands = 4;

    float depth = 0.5f;         // 0..1
    float sharpness = 0.5f;     // 0..1  (broad .. surgical)
    float selectivity = 0.3f;   // 0..1  (everything .. only the worst offenders)
    float attackMs = 8.0f;
    float releaseMs = 80.0f;
    float lowCutHz = 20.0f;     // processing range
    float highCutHz = 20000.0f;
    std::array<Band, numBands> bands {};
    float link = 0.5f;          // 0..1 stereo link of the reduction
    float balance = 0.0f;       // -1 (channel 1 only) .. +1 (channel 2 only)
    float mix = 1.0f;           // 0..1
    float trimDb = 0.0f;
    bool delta = false;         // listen to what is being removed
    bool midSide = false;       // process mid/side instead of left/right
    bool bypass = false;        // latency-compensated soft bypass
    bool hard = false;          // false: level independent (soft). true: louder input = more reduction
    bool sidechain = false;     // detect resonances on the external sidechain instead of the input
};

//==============================================================================
// Curves shared by the DSP and the UI.
inline float sensitivityDb (const std::array<Band, Params::numBands>& bands, float freqHz)
{
    float s = 0.0f;
    for (const auto& b : bands)
    {
        if (b.gainDb == 0.0f)
            continue;

        const float sigma = 0.6f / std::max (0.05f, b.q);   // octaves
        const float d = std::log2 (std::max (1.0f, freqHz) / std::max (1.0f, b.freq)) / sigma;
        s += b.gainDb * std::exp (-0.5f * d * d);
    }
    return s;
}

inline float rangeMask (float freqHz, float lowCutHz, float highCutHz)
{
    const float f = std::max (1.0f, freqHz);
    const float lo = std::pow (f / std::max (1.0f, lowCutHz), 6.0f);
    const float hi = std::pow (f / std::max (1.0f, highCutHz), 6.0f);
    return (lo / (1.0f + lo)) * (1.0f / (1.0f + hi));
}

//==============================================================================
class ResonanceEngine
{
public:
    static constexpr int maxChannels = 2;
    static constexpr float maxReductionDb = 36.0f;

    void prepare (double newSampleRate, int newNumChannels)
    {
        sampleRate = newSampleRate;
        numChannels = std::clamp (newNumChannels, 1, maxChannels);

        int order = 11;                          // 2048 @ 44.1/48 kHz
        if (sampleRate > 50000.0)  order = 12;
        if (sampleRate > 100000.0) order = 13;

        fft.init (order);
        N = fft.size();
        half = N / 2;
        hop = N / 4;

        window.resize ((size_t) N);
        for (int i = 0; i < N; ++i)
            window[(size_t) i] = 0.5f - 0.5f * (float) std::cos (6.283185307179586476925 * i / N);

        const auto bins = (size_t) half + 1;

        for (int c = 0; c < maxChannels; ++c)
        {
            inFifo[c].assign ((size_t) N, 0.0f);
            outAcc[c].assign ((size_t) N, 0.0f);
            spec[c].assign ((size_t) N, {});
            scFifo[c].assign ((size_t) N, 0.0f);
            scSpec[c].assign ((size_t) N, {});
            target[c].assign (bins, 0.0f);
            red[c].assign (bins, 0.0f);
        }

        P.assign (bins, 0.0f);
        F.assign (bins, 0.0f);
        M.assign (bins, 0.0f);
        E.assign (bins, 0.0f);
        E0.assign (bins, 0.0f);
        tmp.assign (bins, 0.0f);
        cum.assign (bins + 1, 0.0);
        dq.assign (bins + 1, 0);
        slopeCurve.assign (bins, 1.0f);
        visIn.assign (bins, -140.0f);
        visRed.assign (bins, 0.0f);
        visSc.assign (bins, -140.0f);

        for (auto* v : { &fLo, &fHi, &mLo, &mHi, &eLo, &eHi })
            v->assign (bins, 0);

        binHz = (float) (sampleRate / N);
        smoothCoef = 1.0f - std::exp (-1.0f / (0.02f * (float) sampleRate));

        curvesDirty = rangesDirty = true;
        updateDerived();
        reset();
    }

    void reset()
    {
        for (int c = 0; c < maxChannels; ++c)
        {
            std::fill (inFifo[c].begin(), inFifo[c].end(), 0.0f);
            std::fill (scFifo[c].begin(), scFifo[c].end(), 0.0f);
            std::fill (outAcc[c].begin(), outAcc[c].end(), 0.0f);
            std::fill (red[c].begin(), red[c].end(), 0.0f);
        }

        std::fill (visIn.begin(), visIn.end(), -140.0f);
        std::fill (visRed.begin(), visRed.end(), 0.0f);
        std::fill (visSc.begin(), visSc.end(), -140.0f);
        pos = hopCount = 0;

        mixS = params.bypass ? 0.0f : params.mix;
        deltaS = (params.delta && ! params.bypass) ? 1.0f : 0.0f;
        trimS = params.bypass ? 1.0f : std::pow (10.0f, params.trimDb / 20.0f);
    }

    void setParams (const Params& p)
    {
        if (p.sharpness != params.sharpness)
            rangesDirty = true;

        if (p.lowCutHz != params.lowCutHz || p.highCutHz != params.highCutHz)
            curvesDirty = true;

        for (size_t i = 0; i < p.bands.size(); ++i)
            if (p.bands[i].freq != params.bands[i].freq
                || p.bands[i].gainDb != params.bands[i].gainDb
                || p.bands[i].q != params.bands[i].q)
                curvesDirty = true;

        params = p;
        updateDerived();
    }

    int latency() const         { return N; }
    int numBins() const         { return half + 1; }
    double getSampleRate() const { return sampleRate; }

    // Analyser data, valid on the audio thread right after process().
    const float* visInputDb() const     { return visIn.data(); }
    const float* visReductionDb() const { return visRed.data(); }
    const float* visSidechainDb() const { return visSc.data(); }   // -140 when the sidechain is not in use
    bool sidechainActive() const        { return scActive; }

    // `sc` is the optional external sidechain (1 or 2 channels). It must not alias `io`.
    void process (float* const* io, int numCh, int numSamples,
                  const float* const* sc = nullptr, int scCh = 0)
    {
        numCh = std::min (numCh, numChannels);
        const bool haveSc = sc != nullptr && scCh > 0;
        scActive = haveSc && params.sidechain && ! params.bypass;

        const float mixT = params.bypass ? 0.0f : params.mix;
        const float deltaT = (params.delta && ! params.bypass) ? 1.0f : 0.0f;
        const float trimT = params.bypass ? 1.0f : std::pow (10.0f, params.trimDb / 20.0f);
        const int mask = N - 1;

        for (int n = 0; n < numSamples; ++n)
        {
            mixS += smoothCoef * (mixT - mixS);
            deltaS += smoothCoef * (deltaT - deltaS);
            trimS += smoothCoef * (trimT - trimS);

            for (int c = 0; c < numCh; ++c)
            {
                scFifo[c][(size_t) pos] = haveSc ? sc[std::min (c, scCh - 1)][n] : 0.0f;

                const float x = io[c][n];
                const float dry = inFifo[c][(size_t) pos];   // input from N samples ago
                inFifo[c][(size_t) pos] = x;

                const float wet = outAcc[c][(size_t) pos];
                outAcc[c][(size_t) pos] = 0.0f;

                const float normal = (dry + mixS * (wet - dry)) * trimS;
                io[c][n] = normal + deltaS * ((dry - wet) - normal);
            }

            pos = (pos + 1) & mask;

            if (++hopCount == hop)
            {
                hopCount = 0;
                processFrame (numCh);
            }
        }
    }

private:
    //==========================================================================
    void updateDerived()
    {
        if (N == 0)
            return;

        if (rangesDirty)
        {
            rangesDirty = false;

            // detail smoothing: 1/4 octave (broad) .. 1/32 octave (surgical)
            const float fineOct = 0.25f * std::pow (0.125f, std::clamp (params.sharpness, 0.0f, 1.0f));
            const float rf = std::pow (2.0f, 0.5f * fineOct);
            const float rm = std::pow (2.0f, 1.0f / 6.0f);    // peak hold: +/- 1/6 octave
            const float re = std::pow (2.0f, 0.75f);          // envelope: 1.5 octaves

            for (int k = 0; k <= half; ++k)
            {
                const float kf = (float) std::max (1, k);

                setRange (fLo, fHi, k, (int) std::floor (kf / rf + 0.5f), (int) std::floor (kf * rf + 0.5f) + 1);
                setRange (mLo, mHi, k, (int) std::floor (kf / rm + 0.5f), (int) std::floor (kf * rm + 0.5f) + 1);
                setRange (eLo, eHi, k,
                          std::min ((int) std::floor (kf / re), k - 4),
                          std::max ((int) std::ceil (kf * re) + 1, k + 5));
            }
        }

        if (curvesDirty)
        {
            curvesDirty = false;

            for (int k = 0; k <= half; ++k)
            {
                const float f = (float) k * binHz;
                const float sens = std::pow (10.0f, sensitivityDb (params.bands, f) / 20.0f);
                slopeCurve[(size_t) k] = sens * rangeMask (f, params.lowCutHz, params.highCutHz);
            }
        }

        const float hopSec = (float) hop / (float) sampleRate;
        attackCoef = params.attackMs <= 0.01f ? 1.0f : 1.0f - std::exp (-hopSec / (params.attackMs * 0.001f));
        releaseCoef = params.releaseMs <= 0.01f ? 1.0f : 1.0f - std::exp (-hopSec / (params.releaseMs * 0.001f));
        thresholdDb = 10.0f * std::clamp (params.selectivity, 0.0f, 1.0f);
    }

    void setRange (std::vector<int>& lo, std::vector<int>& hi, int k, int l, int h) const
    {
        l = std::clamp (l, 1, half);
        h = std::clamp (h, l + 1, half + 1);
        lo[(size_t) k] = l;
        hi[(size_t) k] = h;
    }

    void rangeMean (const std::vector<float>& src, const std::vector<int>& lo,
                    const std::vector<int>& hi, std::vector<float>& dst)
    {
        cum[0] = 0.0;
        for (int k = 0; k <= half; ++k)
            cum[(size_t) k + 1] = cum[(size_t) k] + (double) src[(size_t) k];

        for (int k = 0; k <= half; ++k)
        {
            const int l = lo[(size_t) k], h = hi[(size_t) k];
            dst[(size_t) k] = (float) ((cum[(size_t) h] - cum[(size_t) l]) / (double) (h - l));
        }
    }

    // Sliding-window maximum with monotonically non-decreasing window bounds, O(n).
    void rangeMax (const std::vector<float>& src, std::vector<float>& dst)
    {
        int head = 0, tail = 0, next = 1;

        for (int k = 0; k <= half; ++k)
        {
            const int l = mLo[(size_t) k], h = mHi[(size_t) k];

            for (; next < h; ++next)
            {
                while (tail > head && src[(size_t) dq[(size_t) tail - 1]] <= src[(size_t) next])
                    --tail;
                dq[(size_t) tail++] = next;
            }

            while (tail > head && dq[(size_t) head] < l)
                ++head;

            dst[(size_t) k] = tail > head ? src[(size_t) dq[(size_t) head]] : src[(size_t) k];
        }
    }

    void analyse (int c, float channelDepth)
    {
        const auto& X = scActive ? scSpec[c] : spec[c];   // detection source
        double sumP = 0.0;

        for (int k = 0; k <= half; ++k)
        {
            const float p = std::norm (X[(size_t) k]);
            P[(size_t) k] = p;
            sumP += (double) p;
        }

        // Hard mode: scale the reduction with the detection signal's level
        // (frame RMS; -12 dBFS = nominal, nothing happens below -48 dBFS) and use a hard knee.
        float levelScale = 1.0f;
        if (params.hard)
        {
            const double rms2 = 2.0 * sumP / (0.375 * (double) N * (double) N);
            const float levelDb = (float) (10.0 * std::log10 (rms2 + 1.0e-20));
            levelScale = 1.4f * std::clamp ((levelDb + 48.0f) / 36.0f, 0.0f, 1.5f);
        }

        rangeMean (P, fLo, fHi, F);
        rangeMax (F, M);
        rangeMean (M, eLo, eHi, E);

        // Re-estimate the envelope with the peaks clamped, so a resonance does not hide itself
        // by lifting its own reference. The correction is limited to 4 dB: sparse spectra
        // (isolated partials) would otherwise collapse the envelope and read as one big peak.
        E0 = E;

        for (int iter = 0; iter < 3; ++iter)
        {
            for (int k = 0; k <= half; ++k)
                tmp[(size_t) k] = std::min (M[(size_t) k], 2.0f * E[(size_t) k]);

            rangeMean (tmp, eLo, eHi, E);
        }

        for (int k = 0; k <= half; ++k)
            E[(size_t) k] = std::max (E[(size_t) k], 0.4f * E0[(size_t) k]);

        const float depthSlope = 2.0f * std::clamp (params.depth, 0.0f, 1.0f) * channelDepth * levelScale;
        const float kneeW = params.hard ? 0.5f : 6.0f;
        auto& t = target[c];

        for (int k = 1; k <= half; ++k)
        {
            const float slope = std::min (3.0f, depthSlope * slopeCurve[(size_t) k]);

            if (slope <= 1.0e-4f)
            {
                t[(size_t) k] = 0.0f;
                continue;
            }

            const float excess = 10.0f * std::log10 ((F[(size_t) k] + 1.0e-18f) / (E[(size_t) k] + 1.0e-18f));
            const float x = excess - thresholdDb;

            float over = 0.0f;
            if (x >= 0.5f * kneeW)
                over = x;
            else if (x > -0.5f * kneeW)
                over = (x + 0.5f * kneeW) * (x + 0.5f * kneeW) / (2.0f * kneeW);

            t[(size_t) k] = std::min (maxReductionDb, slope * over);
        }

        t[0] = 0.0f;
    }

    void processFrame (int numCh)
    {
        const int mask = N - 1;
        const bool ms = params.midSide && numCh == 2;

        for (int c = 0; c < numCh; ++c)
        {
            auto& X = spec[c];
            for (int i = 0; i < N; ++i)
                X[(size_t) i] = { inFifo[c][(size_t) ((pos + i) & mask)] * window[(size_t) i], 0.0f };

            fft.transform (X.data(), false);
        }

        if (scActive)
        {
            for (int c = 0; c < numCh; ++c)
            {
                auto& X = scSpec[c];
                for (int i = 0; i < N; ++i)
                    X[(size_t) i] = { scFifo[c][(size_t) ((pos + i) & mask)] * window[(size_t) i], 0.0f };

                fft.transform (X.data(), false);
            }
        }

        if (ms)
        {
            for (auto* pair : { &spec, &scSpec })
            {
                if (pair == &scSpec && ! scActive)
                    continue;

                for (int i = 0; i < N; ++i)
                {
                    const auto l = (*pair)[0][(size_t) i], r = (*pair)[1][(size_t) i];
                    (*pair)[0][(size_t) i] = 0.5f * (l + r);
                    (*pair)[1][(size_t) i] = 0.5f * (l - r);
                }
            }
        }

        // analyser data: 0 dB = full-scale sine
        const float visNorm = 16.0f / ((float) N * (float) N);
        for (int k = 0; k <= half; ++k)
        {
            float in = 0.0f, side = 0.0f;
            for (int c = 0; c < numCh; ++c)
            {
                in = std::max (in, std::norm (spec[c][(size_t) k]));
                if (scActive)
                    side = std::max (side, std::norm (scSpec[c][(size_t) k]));
            }

            visIn[(size_t) k] = 10.0f * std::log10 (in * visNorm + 1.0e-14f);
            visSc[(size_t) k] = scActive ? 10.0f * std::log10 (side * visNorm + 1.0e-14f) : -140.0f;
        }

        // balance: bias the processing towards channel 1 (L or Mid) or channel 2 (R or Side)
        const float bal = numCh == 2 ? std::clamp (params.balance, -1.0f, 1.0f) : 0.0f;
        const float chDepth[2] = { bal > 0.0f ? 1.0f - bal : 1.0f,
                                   bal < 0.0f ? 1.0f + bal : 1.0f };

        for (int c = 0; c < numCh; ++c)
            analyse (c, chDepth[c]);

        if (numCh == 2 && params.link > 0.0f)
        {
            const float link = std::min (1.0f, params.link);
            for (int k = 0; k <= half; ++k)
            {
                const float m = std::max (target[0][(size_t) k], target[1][(size_t) k]);
                target[0][(size_t) k] += link * (m - target[0][(size_t) k]);
                target[1][(size_t) k] += link * (m - target[1][(size_t) k]);
            }
        }

        const float norm = 1.0f / (1.5f * (float) N);   // inverse FFT scale * Hann^2 overlap gain

        for (int c = 0; c < numCh; ++c)
        {
            auto& r = red[c];
            auto& X = spec[c];

            for (int k = 0; k <= half; ++k)
            {
                const float tgt = target[c][(size_t) k];
                float v = r[(size_t) k];
                v += (tgt > v ? attackCoef : releaseCoef) * (tgt - v);
                r[(size_t) k] = v < 1.0e-5f ? 0.0f : v;
            }

            // light smoothing across frequency keeps the gain curve (and its impulse response) tidy
            for (int k = 0; k <= half; ++k)
            {
                const float a = r[(size_t) std::max (0, k - 1)];
                const float b = r[(size_t) std::min (half, k + 1)];
                tmp[(size_t) k] = 0.25f * a + 0.5f * r[(size_t) k] + 0.25f * b;
            }

            for (int k = 0; k <= half; ++k)
            {
                const float rd = tmp[(size_t) k];
                visRed[(size_t) k] = c == 0 ? rd : std::max (visRed[(size_t) k], rd);

                const float g = std::exp (-0.11512925465f * rd);   // dB -> linear
                X[(size_t) k] *= g;
                if (k > 0 && k < half)
                    X[(size_t) (N - k)] *= g;
            }
        }

        if (ms)
        {
            for (int i = 0; i < N; ++i)
            {
                const auto m = spec[0][(size_t) i], s = spec[1][(size_t) i];
                spec[0][(size_t) i] = m + s;
                spec[1][(size_t) i] = m - s;
            }
        }

        for (int c = 0; c < numCh; ++c)
        {
            auto& X = spec[c];
            fft.transform (X.data(), true);

            for (int i = 0; i < N; ++i)
                outAcc[c][(size_t) ((pos + i) & mask)] += X[(size_t) i].real() * window[(size_t) i] * norm;
        }
    }

    //==========================================================================
    Params params;
    double sampleRate = 44100.0;
    int numChannels = 2;
    int N = 0, half = 0, hop = 0, pos = 0, hopCount = 0;
    float binHz = 1.0f;

    FFT fft;
    std::vector<float> window;
    std::array<std::vector<float>, maxChannels> inFifo, scFifo, outAcc, target, red;
    std::array<std::vector<std::complex<float>>, maxChannels> spec, scSpec;

    std::vector<float> P, F, M, E, E0, tmp, slopeCurve, visIn, visRed, visSc;
    std::vector<double> cum;
    std::vector<int> dq, fLo, fHi, mLo, mHi, eLo, eHi;

    bool curvesDirty = true, rangesDirty = true, scActive = false;
    float attackCoef = 1.0f, releaseCoef = 1.0f, thresholdDb = 4.0f;
    float smoothCoef = 0.001f, mixS = 1.0f, deltaS = 0.0f, trimS = 1.0f;
};

} // namespace quell
