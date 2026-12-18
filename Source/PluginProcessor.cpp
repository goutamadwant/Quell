#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
    using Attr = juce::AudioParameterFloatAttributes;

    juce::NormalisableRange<float> logRange (float lo, float hi)
    {
        return { lo, hi,
                 [] (float s, float e, float n) { return s * std::pow (e / s, n); },
                 [] (float s, float e, float v) { return std::log (v / s) / std::log (e / s); },
                 [] (float s, float e, float v) { return juce::jlimit (s, e, v); } };
    }

    juce::NormalisableRange<float> skewedRange (float lo, float hi, float step, float centre)
    {
        juce::NormalisableRange<float> r (lo, hi, step);
        r.setSkewForCentre (centre);
        return r;
    }

    Attr percentAttr()
    {
        return Attr().withStringFromValueFunction ([] (float v, int) { return juce::String (juce::roundToInt (v)) + " %"; });
    }

    Attr hzAttr()
    {
        return Attr()
            .withStringFromValueFunction ([] (float v, int)
            {
                return v >= 1000.0f ? juce::String (v / 1000.0f, v >= 10000.0f ? 1 : 2) + " kHz"
                                    : juce::String (juce::roundToInt (v)) + " Hz";
            })
            .withValueFromStringFunction ([] (const juce::String& t)
            {
                const float v = t.getFloatValue();
                return t.containsIgnoreCase ("k") ? v * 1000.0f : v;
            });
    }

    Attr msAttr()
    {
        return Attr().withStringFromValueFunction ([] (float v, int)
        {
            return juce::String (v, v < 10.0f ? 1 : 0) + " ms";
        });
    }

    Attr dbAttr()
    {
        return Attr().withStringFromValueFunction ([] (float v, int)
        {
            return (v >= 0.05f ? "+" : "") + juce::String (std::abs (v) < 0.05f ? 0.0f : v, 1) + " dB";
        });
    }

    std::unique_ptr<juce::AudioParameterFloat> floatParam (const juce::String& id, const juce::String& name,
                                                           juce::NormalisableRange<float> range, float def, Attr attr)
    {
        return std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { id, 1 }, name, range, def, attr);
    }
}

//==============================================================================
juce::AudioProcessorValueTreeState::ParameterLayout QuellProcessor::createLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    const juce::NormalisableRange<float> percent (0.0f, 100.0f, 0.1f);

    layout.add (floatParam (ids::depth, "Depth", percent, 50.0f, percentAttr()));
    layout.add (floatParam (ids::sharpness, "Sharpness", percent, 50.0f, percentAttr()));
    layout.add (floatParam (ids::selectivity, "Selectivity", percent, 30.0f, percentAttr()));
    layout.add (floatParam (ids::attack, "Attack", skewedRange (0.0f, 200.0f, 0.1f, 20.0f), 8.0f, msAttr()));
    layout.add (floatParam (ids::release, "Release", skewedRange (10.0f, 1000.0f, 0.1f, 120.0f), 80.0f, msAttr()));
    layout.add (floatParam (ids::lowCut, "Range Low", logRange (20.0f, 20000.0f), 20.0f, hzAttr()));
    layout.add (floatParam (ids::highCut, "Range High", logRange (20.0f, 20000.0f), 20000.0f, hzAttr()));

    for (int i = 0; i < numBands; ++i)
    {
        const auto n = "Band " + juce::String (i + 1) + " ";
        layout.add (floatParam (ids::bandFreq (i), n + "Freq", logRange (20.0f, 20000.0f), bandDefaultFreq[i], hzAttr()));
        layout.add (floatParam (ids::bandGain (i), n + "Sensitivity", { -12.0f, 12.0f, 0.1f }, 0.0f, dbAttr()));
        layout.add (floatParam (ids::bandQ (i), n + "Q", skewedRange (0.3f, 6.0f, 0.01f, 1.0f), 1.0f,
                                Attr().withStringFromValueFunction ([] (float v, int) { return juce::String (v, 2); })));
    }

    layout.add (floatParam (ids::link, "Stereo Link", percent, 50.0f, percentAttr()));
    layout.add (floatParam (ids::balance, "Balance", { -100.0f, 100.0f, 0.1f }, 0.0f,
                            Attr().withStringFromValueFunction ([] (float v, int)
                            {
                                const int r = juce::roundToInt (v);
                                // negative = process channel 1 (Left / Mid) more, positive = channel 2 (Right / Side)
                                return r == 0 ? juce::String ("Even") : juce::String (std::abs (r)) + (r < 0 ? " % L/M" : " % R/S");
                            })
                            .withValueFromStringFunction ([] (const juce::String& t)
                            {
                                const float v = std::abs (t.getFloatValue());
                                const auto u = t.toUpperCase();
                                return u.containsChar ('L') || u.containsChar ('M') || u.trimStart().startsWithChar ('-') ? -v : v;
                            })));
    layout.add (floatParam (ids::mix, "Mix", percent, 100.0f, percentAttr()));
    layout.add (floatParam (ids::trim, "Trim", { -24.0f, 24.0f, 0.1f }, 0.0f, dbAttr()));

    layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { ids::delta, 1 }, "Delta", false));
    layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { ids::mode, 1 }, "Stereo Mode",
                                                              juce::StringArray { "Left/Right", "Mid/Side" }, 0));
    layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { ids::bypass, 1 }, "Bypass", false));
    layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { ids::character, 1 }, "Mode",
                                                              juce::StringArray { "Soft", "Hard" }, 0));
    layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { ids::sidechain, 1 }, "External Sidechain", false));

    return layout;
}

//==============================================================================
QuellProcessor::QuellProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)
                          .withInput ("Sidechain", juce::AudioChannelSet::stereo(), false)),
      apvts (*this, nullptr, "QUELL", createLayout())
{
    pDepth = apvts.getRawParameterValue (ids::depth);
    pSharp = apvts.getRawParameterValue (ids::sharpness);
    pSelect = apvts.getRawParameterValue (ids::selectivity);
    pAttack = apvts.getRawParameterValue (ids::attack);
    pRelease = apvts.getRawParameterValue (ids::release);
    pLow = apvts.getRawParameterValue (ids::lowCut);
    pHigh = apvts.getRawParameterValue (ids::highCut);
    pLink = apvts.getRawParameterValue (ids::link);
    pBalance = apvts.getRawParameterValue (ids::balance);
    pMix = apvts.getRawParameterValue (ids::mix);
    pTrim = apvts.getRawParameterValue (ids::trim);
    pDelta = apvts.getRawParameterValue (ids::delta);
    pMode = apvts.getRawParameterValue (ids::mode);
    pBypass = apvts.getRawParameterValue (ids::bypass);
    pCharacter = apvts.getRawParameterValue (ids::character);
    pSidechain = apvts.getRawParameterValue (ids::sidechain);

    for (int i = 0; i < numBands; ++i)
    {
        pBandFreq[i] = apvts.getRawParameterValue (ids::bandFreq (i));
        pBandGain[i] = apvts.getRawParameterValue (ids::bandGain (i));
        pBandQ[i] = apvts.getRawParameterValue (ids::bandQ (i));
    }

    bypassParam = apvts.getParameter (ids::bypass);
}

bool QuellProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& out = layouts.getMainOutputChannelSet();
    if ((out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo())
        || out != layouts.getMainInputChannelSet())
        return false;

    const auto sc = layouts.getChannelSet (true, 1);   // optional sidechain
    return sc.isDisabled() || sc == juce::AudioChannelSet::mono() || sc == juce::AudioChannelSet::stereo();
}

void QuellProcessor::prepareToPlay (double sampleRate, int)
{
    engine.prepare (sampleRate, juce::jlimit (1, 2, getMainBusNumInputChannels()));
    engine.setParams (readParams());
    engine.reset();
    setLatencySamples (engine.latency());

    const juce::SpinLock::ScopedLockType lock (visLock);
    visIn.assign ((size_t) engine.numBins(), -140.0f);
    visRed.assign ((size_t) engine.numBins(), 0.0f);
    visSc.assign ((size_t) engine.numBins(), -140.0f);
    visSampleRate = sampleRate;
}

void QuellProcessor::reset()
{
    engine.reset();
}

quell::Params QuellProcessor::readParams (bool forceBypass) const
{
    quell::Params p;
    p.depth = pDepth->load() * 0.01f;
    p.sharpness = pSharp->load() * 0.01f;
    p.selectivity = pSelect->load() * 0.01f;
    p.attackMs = pAttack->load();
    p.releaseMs = pRelease->load();
    p.lowCutHz = pLow->load();
    p.highCutHz = pHigh->load();

    for (int i = 0; i < numBands; ++i)
        p.bands[(size_t) i] = { pBandFreq[i]->load(), pBandGain[i]->load(), pBandQ[i]->load() };

    p.link = pLink->load() * 0.01f;
    p.balance = pBalance->load() * 0.01f;
    p.mix = pMix->load() * 0.01f;
    p.trimDb = pTrim->load();
    p.delta = pDelta->load() > 0.5f;
    p.midSide = pMode->load() > 0.5f;
    p.bypass = forceBypass || pBypass->load() > 0.5f;
    p.hard = pCharacter->load() > 0.5f;
    p.sidechain = pSidechain->load() > 0.5f;
    return p;
}

void QuellProcessor::run (juce::AudioBuffer<float>& buffer, bool forceBypass)
{
    juce::ScopedNoDenormals noDenormals;

    // Main bus channels come first in the buffer, the (optional) sidechain channels follow.
    auto mainIO = getBusBuffer (buffer, true, 0);
    const int numMain = juce::jmin (2, mainIO.getNumChannels());

    const float* scPtrs[2] = { nullptr, nullptr };
    int numSc = 0;

    if (getBusCount (true) > 1)
    {
        if (auto* bus = getBus (true, 1); bus != nullptr && bus->isEnabled())
        {
            const auto sc = getBusBuffer (buffer, true, 1);
            numSc = juce::jmin (2, sc.getNumChannels());
            for (int c = 0; c < numSc; ++c)
                scPtrs[c] = sc.getReadPointer (c);
        }
    }

    engine.setParams (readParams (forceBypass));
    engine.process (mainIO.getArrayOfWritePointers(), numMain, buffer.getNumSamples(),
                    numSc > 0 ? scPtrs : nullptr, numSc);
    sidechainActive.store (engine.sidechainActive(), std::memory_order_relaxed);

    const juce::SpinLock::ScopedTryLockType lock (visLock);
    if (lock.isLocked() && (int) visIn.size() == engine.numBins())
    {
        std::copy_n (engine.visInputDb(), visIn.size(), visIn.begin());
        std::copy_n (engine.visReductionDb(), visRed.size(), visRed.begin());
        std::copy_n (engine.visSidechainDb(), visSc.size(), visSc.begin());
        visSerial.fetch_add (1, std::memory_order_relaxed);
    }
}

void QuellProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    run (buffer, false);
}

void QuellProcessor::processBlockBypassed (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    run (buffer, true);   // keeps the reported latency intact while bypassed
}

uint32_t QuellProcessor::getAnalyserData (std::vector<float>& inputDb, std::vector<float>& reductionDb,
                                          std::vector<float>& sidechainDb, double& sampleRate)
{
    const juce::SpinLock::ScopedLockType lock (visLock);
    inputDb = visIn;
    reductionDb = visRed;
    sidechainDb = visSc;
    sampleRate = visSampleRate;
    return visSerial.load (std::memory_order_relaxed);
}

//==============================================================================
void QuellProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary (*xml, destData);
}

void QuellProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessorEditor* QuellProcessor::createEditor()
{
    return new QuellEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new QuellProcessor();
}
