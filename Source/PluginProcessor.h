#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "dsp/ResonanceEngine.h"

namespace ids
{
    inline constexpr const char* depth = "depth";
    inline constexpr const char* sharpness = "sharpness";
    inline constexpr const char* selectivity = "selectivity";
    inline constexpr const char* attack = "attack";
    inline constexpr const char* release = "release";
    inline constexpr const char* lowCut = "lowcut";
    inline constexpr const char* highCut = "highcut";
    inline constexpr const char* link = "link";
    inline constexpr const char* balance = "balance";
    inline constexpr const char* mix = "mix";
    inline constexpr const char* trim = "trim";
    inline constexpr const char* delta = "delta";
    inline constexpr const char* mode = "mode";
    inline constexpr const char* bypass = "bypass";
    inline constexpr const char* character = "character";   // 0 = soft, 1 = hard
    inline constexpr const char* sidechain = "sidechain";

    inline juce::String bandFreq (int i) { return "b" + juce::String (i + 1) + "_freq"; }
    inline juce::String bandGain (int i) { return "b" + juce::String (i + 1) + "_gain"; }
    inline juce::String bandQ (int i)    { return "b" + juce::String (i + 1) + "_q"; }
}

class QuellProcessor final : public juce::AudioProcessor
{
public:
    static constexpr int numBands = quell::Params::numBands;
    static constexpr float bandDefaultFreq[numBands] = { 180.0f, 700.0f, 2800.0f, 9000.0f };

    QuellProcessor();
    ~QuellProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void reset() override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Quell"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    juce::AudioProcessorParameter* getBypassParameter() const override { return bypassParam; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    // Copies the latest analyser frame for the UI. Returns a serial number that
    // changes whenever the audio thread has delivered new data.
    uint32_t getAnalyserData (std::vector<float>& inputDb, std::vector<float>& reductionDb,
                              std::vector<float>& sidechainDb, double& sampleRate);

    // True while the sidechain is switched on and the host is actually feeding the sidechain bus.
    bool isSidechainActive() const { return sidechainActive.load (std::memory_order_relaxed); }

    quell::Params readParams (bool forceBypass = false) const;

    juce::AudioProcessorValueTreeState apvts;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    void run (juce::AudioBuffer<float>&, bool forceBypass);

    quell::ResonanceEngine engine;

    std::atomic<float>* pDepth = nullptr, *pSharp = nullptr, *pSelect = nullptr, *pAttack = nullptr,
                      * pRelease = nullptr, *pLow = nullptr, *pHigh = nullptr, *pLink = nullptr,
                      * pBalance = nullptr, *pMix = nullptr, *pTrim = nullptr, *pDelta = nullptr,
                      * pMode = nullptr, *pBypass = nullptr, *pCharacter = nullptr, *pSidechain = nullptr;
    std::atomic<float>* pBandFreq[numBands] {}, *pBandGain[numBands] {}, *pBandQ[numBands] {};
    juce::RangedAudioParameter* bypassParam = nullptr;

    juce::SpinLock visLock;
    std::vector<float> visIn, visRed, visSc;
    std::atomic<bool> sidechainActive { false };
    double visSampleRate = 48000.0;
    std::atomic<uint32_t> visSerial { 0 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (QuellProcessor)
};
