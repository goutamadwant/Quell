#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "PluginProcessor.h"

namespace ui
{
    const juce::Colour background { 0xff0e1014 };
    const juce::Colour panel      { 0xff161920 };
    const juce::Colour panelEdge  { 0xff232833 };
    const juce::Colour grid       { 0xff222733 };
    const juce::Colour text       { 0xffe7eaf0 };
    const juce::Colour textDim    { 0xff8891a4 };
    const juce::Colour accent     { 0xff4fd6c4 };   // controls, sensitivity curve
    const juce::Colour reduction  { 0xffff7a59 };   // what is being removed
    const juce::Colour sidechain  { 0xfff2b84b };   // external sidechain spectrum

    inline juce::Font font (float height, bool bold = false)
    {
        return juce::Font (juce::FontOptions (height, bold ? juce::Font::bold : juce::Font::plain));
    }
}

//==============================================================================
class QuellLookAndFeel final : public juce::LookAndFeel_V4
{
public:
    QuellLookAndFeel();

    void drawRotarySlider (juce::Graphics&, int x, int y, int width, int height, float sliderPos,
                           float rotaryStartAngle, float rotaryEndAngle, juce::Slider&) override;
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool highlighted, bool down) override;
    void drawButtonText (juce::Graphics&, juce::TextButton&, bool highlighted, bool down) override;
    juce::Font getLabelFont (juce::Label&) override { return ui::font (12.5f); }
};

//==============================================================================
// Rotary control with a title above and an editable value below.
class Knob final : public juce::Component
{
public:
    Knob (juce::AudioProcessorValueTreeState&, const juce::String& paramId, const juce::String& title,
          juce::Colour colour = ui::accent, bool bipolar = false);

    void resized() override;
    void setTitle (const juce::String& t) { title.setText (t, juce::dontSendNotification); }

    juce::Slider slider;

private:
    juce::Label title;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
};

//==============================================================================
// Analyser + editable sensitivity curve + draggable processing range.
class SpectrumDisplay final : public juce::Component,
                              private juce::Timer
{
public:
    explicit SpectrumDisplay (QuellProcessor&);
    ~SpectrumDisplay() override;

    void paint (juce::Graphics&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

    void tick();   // pulls analyser data and repaints (called by the timer)

private:
    enum class Target { none, band, lowCut, highCut };
    struct Hit { Target target = Target::none; int band = -1; };

    void timerCallback() override { tick(); }

    juce::Rectangle<float> plot() const;
    float xForFreq (float f) const;
    float freqForX (float x) const;
    float yForSens (float db) const;
    float sensForY (float y) const;
    float param (const juce::String& id) const;
    void setParam (const juce::String& id, float value);
    void gesture (const juce::String& id, bool begin);
    Hit hitTest (juce::Point<float>) const;
    juce::Point<float> bandPos (int band) const;
    juce::StringArray idsFor (Hit) const;
    float valueAt (const std::vector<float>& data, float freq, float freqNext, bool takeMax) const;

    QuellProcessor& processor;
    std::vector<float> rawIn, rawRed, rawSc, dispIn, dispRed, dispSc;
    double sampleRate = 48000.0;
    uint32_t lastSerial = 0;
    int staleTicks = 0;

    Hit hover, drag;
};

//==============================================================================
class QuellEditor final : public juce::AudioProcessorEditor
{
public:
    explicit QuellEditor (QuellProcessor&);
    ~QuellEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    SpectrumDisplay display;

private:
    void updateMode (float value);
    void updateCharacter (float value);

    QuellProcessor& processor;
    QuellLookAndFeel lnf;

    Knob depth, sharpness, selectivity, attack, release, link, balance, mix, trim;
    juce::TextButton modeLR { "Stereo" }, modeMS { "Mid / Side" }, delta { "Delta" }, bypass { "Bypass" },
                     soft { "Soft" }, hard { "Hard" }, sidechain { "Sidechain" };

    juce::ParameterAttachment modeAttachment, characterAttachment;
    juce::AudioProcessorValueTreeState::ButtonAttachment deltaAttachment, bypassAttachment, sidechainAttachment;

    juce::TooltipWindow tooltips { this, 600 };
    juce::Rectangle<int> headerArea, controlArea;
    std::vector<std::pair<juce::String, juce::Rectangle<int>>> groups;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (QuellEditor)
};
