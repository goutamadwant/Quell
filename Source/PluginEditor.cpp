#include "PluginEditor.h"

namespace
{
    constexpr float minFreq = 20.0f, maxFreq = 20000.0f;
    constexpr float sensRangeDb = 12.0f;
    constexpr float reductionRangeDb = 24.0f;
    constexpr float tiltDbPerOct = 4.5f;      // analyser tilt, pivots at 1 kHz
}

//==============================================================================
QuellLookAndFeel::QuellLookAndFeel()
{
    setColour (juce::Slider::textBoxTextColourId, ui::text);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    setColour (juce::Slider::textBoxHighlightColourId, ui::accent.withAlpha (0.35f));
    setColour (juce::Label::textColourId, ui::text);
    setColour (juce::Label::backgroundWhenEditingColourId, ui::background);
    setColour (juce::Label::textWhenEditingColourId, ui::text);
    setColour (juce::Label::outlineWhenEditingColourId, ui::accent.withAlpha (0.6f));
    setColour (juce::TextEditor::highlightColourId, ui::accent.withAlpha (0.35f));
    setColour (juce::TextEditor::highlightedTextColourId, ui::text);
    setColour (juce::CaretComponent::caretColourId, ui::accent);
}

void QuellLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height, float sliderPos,
                                         float startAngle, float endAngle, juce::Slider& slider)
{
    const auto bounds = juce::Rectangle<int> (x, y, width, height).toFloat().reduced (4.0f);
    const float radius = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f;
    const auto centre = bounds.getCentre();
    const float thickness = juce::jmax (3.0f, radius * 0.13f);
    const float arcRadius = radius - thickness * 0.5f;
    const float angle = startAngle + sliderPos * (endAngle - startAngle);
    const bool enabled = slider.isEnabled();
    const auto colour = enabled ? slider.findColour (juce::Slider::rotarySliderFillColourId) : ui::textDim.withAlpha (0.4f);
    const bool active = slider.isMouseOverOrDragging() && enabled;

    juce::Path track;
    track.addCentredArc (centre.x, centre.y, arcRadius, arcRadius, 0.0f, startAngle, endAngle, true);
    g.setColour (ui::panelEdge.brighter (0.08f));
    g.strokePath (track, juce::PathStrokeType (thickness, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    const bool bipolar = (bool) slider.getProperties().getWithDefault ("bipolar", false);
    const float from = bipolar ? 0.5f * (startAngle + endAngle) : startAngle;

    if (std::abs (angle - from) > 0.01f)
    {
        juce::Path value;
        value.addCentredArc (centre.x, centre.y, arcRadius, arcRadius, 0.0f, juce::jmin (from, angle), juce::jmax (from, angle), true);
        g.setColour (colour);
        g.strokePath (value, juce::PathStrokeType (thickness, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    const float bodyRadius = arcRadius - thickness * 1.5f;
    const auto body = juce::Rectangle<float> (bodyRadius * 2.0f, bodyRadius * 2.0f).withCentre (centre);
    g.setGradientFill ({ juce::Colour (active ? 0xff343a48 : 0xff2b303c), centre.x, body.getY(),
                         juce::Colour (0xff1a1d25), centre.x, body.getBottom(), false });
    g.fillEllipse (body);
    g.setColour (juce::Colours::white.withAlpha (0.07f));
    g.drawEllipse (body.reduced (0.5f), 1.0f);

    juce::Path pointer;
    pointer.addRoundedRectangle (-1.5f, -bodyRadius + 4.0f, 3.0f, bodyRadius * 0.42f, 1.5f);
    g.setColour (enabled ? ui::text : ui::textDim);
    g.fillPath (pointer, juce::AffineTransform::rotation (angle).translated (centre));
}

void QuellLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&, bool highlighted, bool down)
{
    const auto r = b.getLocalBounds().toFloat().reduced (0.5f);
    const float corner = r.getHeight() * 0.5f;
    const auto onColour = b.findColour (juce::TextButton::buttonOnColourId);
    const float alpha = b.isEnabled() ? 1.0f : 0.35f;

    if (b.getToggleState())
    {
        g.setColour (onColour.withMultipliedAlpha (alpha * (down ? 0.8f : 1.0f)));
        g.fillRoundedRectangle (r, corner);
    }
    else
    {
        g.setColour (ui::panel.brighter (highlighted ? 0.12f : 0.03f).withMultipliedAlpha (alpha));
        g.fillRoundedRectangle (r, corner);
        g.setColour (ui::panelEdge.brighter (highlighted ? 0.25f : 0.05f).withMultipliedAlpha (alpha));
        g.drawRoundedRectangle (r, corner, 1.0f);
    }
}

void QuellLookAndFeel::drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool)
{
    g.setFont (ui::font (12.5f, true));
    g.setColour ((b.getToggleState() ? ui::background : ui::textDim).withMultipliedAlpha (b.isEnabled() ? 1.0f : 0.4f));
    g.drawText (b.getButtonText(), b.getLocalBounds(), juce::Justification::centred, false);
}

//==============================================================================
Knob::Knob (juce::AudioProcessorValueTreeState& apvts, const juce::String& paramId, const juce::String& titleText,
            juce::Colour colour, bool bipolar)
{
    slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 84, 18);
    slider.setColour (juce::Slider::rotarySliderFillColourId, colour);
    slider.getProperties().set ("bipolar", bipolar);
    addAndMakeVisible (slider);

    title.setText (titleText, juce::dontSendNotification);
    title.setJustificationType (juce::Justification::centred);
    title.setColour (juce::Label::textColourId, ui::textDim);
    title.setInterceptsMouseClicks (false, false);
    addAndMakeVisible (title);

    attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, paramId, slider);
}

void Knob::resized()
{
    auto r = getLocalBounds();
    title.setBounds (r.removeFromTop (16));
    slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, juce::jmin (90, r.getWidth()), 18);
    slider.setBounds (r);
    title.setAlpha (slider.isEnabled() ? 1.0f : 0.4f);
}

//==============================================================================
SpectrumDisplay::SpectrumDisplay (QuellProcessor& p) : processor (p)
{
    setOpaque (false);
    startTimerHz (30);
}

SpectrumDisplay::~SpectrumDisplay()
{
    stopTimer();
}

juce::Rectangle<float> SpectrumDisplay::plot() const
{
    return getLocalBounds().toFloat().reduced (1.0f);
}

float SpectrumDisplay::xForFreq (float f) const
{
    const auto r = plot();
    return r.getX() + r.getWidth() * std::log (juce::jlimit (minFreq, maxFreq, f) / minFreq) / std::log (maxFreq / minFreq);
}

float SpectrumDisplay::freqForX (float x) const
{
    const auto r = plot();
    return minFreq * std::pow (maxFreq / minFreq, (x - r.getX()) / r.getWidth());
}

float SpectrumDisplay::yForSens (float db) const
{
    const auto r = plot();
    return r.getCentreY() - (db / sensRangeDb) * r.getHeight() * 0.34f;
}

float SpectrumDisplay::sensForY (float y) const
{
    const auto r = plot();
    return (r.getCentreY() - y) / (r.getHeight() * 0.34f) * sensRangeDb;
}

float SpectrumDisplay::param (const juce::String& id) const
{
    return processor.apvts.getRawParameterValue (id)->load();
}

void SpectrumDisplay::setParam (const juce::String& id, float value)
{
    if (auto* p = processor.apvts.getParameter (id))
        p->setValueNotifyingHost (p->convertTo0to1 (value));
}

void SpectrumDisplay::gesture (const juce::String& id, bool begin)
{
    if (auto* p = processor.apvts.getParameter (id))
    {
        if (begin) p->beginChangeGesture();
        else       p->endChangeGesture();
    }
}

juce::Point<float> SpectrumDisplay::bandPos (int band) const
{
    return { xForFreq (param (ids::bandFreq (band))), yForSens (param (ids::bandGain (band))) };
}

SpectrumDisplay::Hit SpectrumDisplay::hitTest (juce::Point<float> pos) const
{
    Hit best;
    float bestDist = 14.0f;

    for (int i = 0; i < QuellProcessor::numBands; ++i)
    {
        const float d = bandPos (i).getDistanceFrom (pos);
        if (d < bestDist)
        {
            bestDist = d;
            best = { Target::band, i };
        }
    }

    if (best.target != Target::none)
        return best;

    const float dLow = std::abs (pos.x - xForFreq (param (ids::lowCut)));
    const float dHigh = std::abs (pos.x - xForFreq (param (ids::highCut)));

    if (juce::jmin (dLow, dHigh) < 9.0f)
        return { dLow <= dHigh ? Target::lowCut : Target::highCut, -1 };

    return {};
}

juce::StringArray SpectrumDisplay::idsFor (Hit h) const
{
    switch (h.target)
    {
        case Target::band:    return { ids::bandFreq (h.band), ids::bandGain (h.band) };
        case Target::lowCut:  return { ids::lowCut };
        case Target::highCut: return { ids::highCut };
        case Target::none:    break;
    }
    return {};
}

//==============================================================================
void SpectrumDisplay::mouseMove (const juce::MouseEvent& e)
{
    const auto h = hitTest (e.position);

    if (h.target != hover.target || h.band != hover.band)
    {
        hover = h;
        setMouseCursor (h.target == Target::band ? juce::MouseCursor::DraggingHandCursor
                        : h.target != Target::none ? juce::MouseCursor::LeftRightResizeCursor
                                                   : juce::MouseCursor::NormalCursor);
        repaint();
    }
}

void SpectrumDisplay::mouseExit (const juce::MouseEvent&)
{
    hover = {};
    repaint();
}

void SpectrumDisplay::mouseDown (const juce::MouseEvent& e)
{
    drag = hitTest (e.position);
    hover = drag;

    for (const auto& id : idsFor (drag))
        gesture (id, true);
}

void SpectrumDisplay::mouseDrag (const juce::MouseEvent& e)
{
    const float f = juce::jlimit (minFreq, maxFreq, freqForX (e.position.x));

    switch (drag.target)
    {
        case Target::band:
            setParam (ids::bandFreq (drag.band), f);
            setParam (ids::bandGain (drag.band), juce::jlimit (-sensRangeDb, sensRangeDb, sensForY (e.position.y)));
            break;

        case Target::lowCut:
            setParam (ids::lowCut, juce::jmin (f, param (ids::highCut) * 0.5f));
            break;

        case Target::highCut:
            setParam (ids::highCut, juce::jmax (f, param (ids::lowCut) * 2.0f));
            break;

        case Target::none:
            break;
    }

    repaint();
}

void SpectrumDisplay::mouseUp (const juce::MouseEvent&)
{
    for (const auto& id : idsFor (drag))
        gesture (id, false);

    drag = {};
    repaint();
}

void SpectrumDisplay::mouseDoubleClick (const juce::MouseEvent& e)
{
    const auto h = hitTest (e.position);

    auto reset = [this] (const juce::String& id)
    {
        if (auto* p = processor.apvts.getParameter (id))
        {
            p->beginChangeGesture();
            p->setValueNotifyingHost (p->getDefaultValue());
            p->endChangeGesture();
        }
    };

    if (h.target == Target::band)
    {
        reset (ids::bandGain (h.band));
        reset (ids::bandQ (h.band));
    }
    else if (h.target == Target::lowCut)   reset (ids::lowCut);
    else if (h.target == Target::highCut)  reset (ids::highCut);

    repaint();
}

void SpectrumDisplay::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    const auto h = hitTest (e.position);

    if (h.target != Target::band)
        return;

    const auto id = ids::bandQ (h.band);
    gesture (id, true);
    setParam (id, juce::jlimit (0.3f, 6.0f, param (id) * std::exp (wheel.deltaY * 1.5f)));
    gesture (id, false);
    hover = h;
    repaint();
}

//==============================================================================
void SpectrumDisplay::tick()
{
    const auto serial = processor.getAnalyserData (rawIn, rawRed, rawSc, sampleRate);

    if (dispIn.size() != rawIn.size())
    {
        dispIn.assign (rawIn.size(), -140.0f);
        dispSc.assign (rawIn.size(), -140.0f);
        dispRed.assign (rawIn.size(), 0.0f);
    }

    staleTicks = serial == lastSerial ? staleTicks + 1 : 0;
    lastSerial = serial;
    const bool live = staleTicks < 6;     // audio stopped: let the display fall away

    for (size_t k = 0; k < dispIn.size(); ++k)
    {
        const float in = live ? rawIn[k] : -140.0f;
        dispIn[k] = juce::jmax (in, dispIn[k] - 1.6f);
        dispSc[k] = juce::jmax (live ? rawSc[k] : -140.0f, dispSc[k] - 1.6f);

        const float rd = live ? rawRed[k] : 0.0f;
        dispRed[k] += (rd > dispRed[k] ? 0.7f : 0.3f) * (rd - dispRed[k]);
    }

    repaint();
}

float SpectrumDisplay::valueAt (const std::vector<float>& data, float freq, float freqNext, bool takeMax) const
{
    if (data.size() < 2)
        return takeMax ? -140.0f : 0.0f;

    const float binHz = (float) sampleRate / (2.0f * (float) (data.size() - 1));
    const float last = (float) (data.size() - 1);
    const float b0 = juce::jlimit (0.0f, last, freq / binHz);
    const float b1 = juce::jlimit (0.0f, last, freqNext / binHz);

    if (b1 - b0 <= 1.0f)
    {
        const auto i = (size_t) b0;
        const auto j = juce::jmin (i + 1, data.size() - 1);
        const float frac = b0 - (float) i;
        return data[i] + frac * (data[j] - data[i]);
    }

    float v = data[(size_t) b0];
    for (auto i = (size_t) b0 + 1; i <= (size_t) b1; ++i)
        v = takeMax ? juce::jmax (v, data[i]) : v + data[i];

    return takeMax ? v : v / (float) ((size_t) b1 - (size_t) b0 + 1);
}

void SpectrumDisplay::paint (juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    const auto r = plot();
    const float corner = 10.0f;

    juce::Path clip;
    clip.addRoundedRectangle (bounds, corner);

    g.setColour (ui::panel);
    g.fillPath (clip);

    {
        juce::Graphics::ScopedSaveState state (g);
        g.reduceClipRegion (clip);

        // frequency grid
        for (float decade = 10.0f; decade < maxFreq; decade *= 10.0f)
        {
            for (int m = 1; m < 10; ++m)
            {
                const float f = decade * (float) m;
                if (f <= minFreq || f >= maxFreq)
                    continue;

                g.setColour (ui::grid.withAlpha (m == 1 ? 1.0f : 0.45f));
                g.fillRect (std::round (xForFreq (f)), r.getY(), 1.0f, r.getHeight());
            }
        }

        g.setColour (ui::grid.brighter (0.1f));
        g.fillRect (r.getX(), std::round (r.getCentreY()), r.getWidth(), 1.0f);

        // input spectrum
        const float step = 2.0f;
        juce::Path spectrum;
        spectrum.startNewSubPath (r.getX(), r.getBottom());

        for (float x = r.getX(); x <= r.getRight(); x += step)
        {
            const float f = freqForX (x);
            const float db = valueAt (dispIn, f, freqForX (x + step), true) + tiltDbPerOct * std::log2 (f / 1000.0f);
            spectrum.lineTo (x, juce::jlimit (r.getY(), r.getBottom(), juce::jmap (db, -96.0f, 0.0f, r.getBottom(), r.getY())));
        }

        spectrum.lineTo (r.getRight(), r.getBottom());
        spectrum.closeSubPath();

        g.setGradientFill ({ juce::Colours::white.withAlpha (0.17f), 0.0f, r.getY() + r.getHeight() * 0.25f,
                             juce::Colours::white.withAlpha (0.03f), 0.0f, r.getBottom(), false });
        g.fillPath (spectrum);
        g.setColour (juce::Colours::white.withAlpha (0.28f));
        g.strokePath (spectrum, juce::PathStrokeType (1.0f));

        // external sidechain (the signal being analysed while the sidechain is on)
        if (processor.isSidechainActive())
        {
            juce::Path sc;
            bool scStarted = false;

            for (float x = r.getX(); x <= r.getRight(); x += step)
            {
                const float f = freqForX (x);
                const float db = valueAt (dispSc, f, freqForX (x + step), true) + tiltDbPerOct * std::log2 (f / 1000.0f);
                const float y = juce::jlimit (r.getY(), r.getBottom(), juce::jmap (db, -96.0f, 0.0f, r.getBottom(), r.getY()));
                if (scStarted) sc.lineTo (x, y);
                else           sc.startNewSubPath (x, y);
                scStarted = true;
            }

            g.setColour (ui::sidechain.withAlpha (0.8f));
            g.strokePath (sc, juce::PathStrokeType (1.2f));
        }

        // gain reduction, hanging from the top
        const float redHeight = r.getHeight() * 0.62f;
        juce::Path reduction;
        reduction.startNewSubPath (r.getX(), r.getY());

        for (float x = r.getX(); x <= r.getRight(); x += step)
        {
            const float rd = valueAt (dispRed, freqForX (x), freqForX (x + step), true);
            reduction.lineTo (x, r.getY() + juce::jlimit (0.0f, 1.0f, rd / reductionRangeDb) * redHeight);
        }

        reduction.lineTo (r.getRight(), r.getY());
        reduction.closeSubPath();

        g.setGradientFill ({ ui::reduction.withAlpha (0.18f), 0.0f, r.getY(),
                             ui::reduction.withAlpha (0.55f), 0.0f, r.getY() + redHeight * 0.6f, false });
        g.fillPath (reduction);
        g.setColour (ui::reduction);
        g.strokePath (reduction, juce::PathStrokeType (1.4f));

        // processing range
        const float xLow = xForFreq (param (ids::lowCut));
        const float xHigh = xForFreq (param (ids::highCut));

        g.setColour (ui::background.withAlpha (0.62f));
        g.fillRect (juce::Rectangle<float>::leftTopRightBottom (r.getX(), r.getY(), xLow, r.getBottom()));
        g.fillRect (juce::Rectangle<float>::leftTopRightBottom (xHigh, r.getY(), r.getRight(), r.getBottom()));

        auto drawHandle = [&] (float x, Target t)
        {
            const bool hot = hover.target == t || drag.target == t;
            g.setColour (hot ? ui::text : ui::textDim.withAlpha (0.7f));
            g.fillRect (std::round (x) - (hot ? 1.0f : 0.5f), r.getY(), hot ? 2.0f : 1.0f, r.getHeight());

            const float gx = juce::jlimit (r.getX() + 5.0f, r.getRight() - 5.0f, x);
            g.fillRoundedRectangle (juce::Rectangle<float> (8.0f, 30.0f).withCentre ({ gx, r.getBottom() - 40.0f }), 4.0f);
        };

        drawHandle (xLow, Target::lowCut);
        drawHandle (xHigh, Target::highCut);

        // sensitivity curve
        const auto params = processor.readParams();
        juce::Path curve;
        bool started = false;

        for (float x = r.getX(); x <= r.getRight(); x += step)
        {
            const float y = yForSens (quell::sensitivityDb (params.bands, freqForX (x)));
            if (started) curve.lineTo (x, y);
            else         curve.startNewSubPath (x, y);
            started = true;
        }

        juce::Path fill (curve);
        fill.lineTo (r.getRight(), r.getCentreY());
        fill.lineTo (r.getX(), r.getCentreY());
        fill.closeSubPath();

        g.setColour (ui::accent.withAlpha (0.10f));
        g.fillPath (fill);
        g.setColour (ui::accent);
        g.strokePath (curve, juce::PathStrokeType (1.8f));
    }

    // band nodes
    for (int i = 0; i < QuellProcessor::numBands; ++i)
    {
        const bool hot = (hover.target == Target::band && hover.band == i) || (drag.target == Target::band && drag.band == i);
        const auto p = bandPos (i);
        const float radius = hot ? 10.0f : 8.5f;
        const auto circle = juce::Rectangle<float> (radius * 2.0f, radius * 2.0f).withCentre (p);

        g.setColour (hot ? ui::accent : ui::panel);
        g.fillEllipse (circle);
        g.setColour (ui::accent);
        g.drawEllipse (circle, 1.8f);
        g.setColour (hot ? ui::background : ui::accent);
        g.setFont (ui::font (11.0f, true));
        g.drawText (juce::String (i + 1), circle, juce::Justification::centred, false);
    }

    // frequency labels
    g.setFont (ui::font (10.5f));
    g.setColour (ui::textDim.withAlpha (0.8f));
    for (const auto& [f, label] : { std::pair<float, const char*> { 100.0f, "100" }, { 1000.0f, "1k" }, { 10000.0f, "10k" } })
        g.drawText (label, juce::Rectangle<float> (40.0f, 14.0f).withPosition (xForFreq (f) + 5.0f, r.getBottom() - 18.0f),
                    juce::Justification::centredLeft, false);

    // reduction scale
    g.setColour (ui::reduction.withAlpha (0.7f));
    for (int db : { 6, 12, 18 })
    {
        const float y = r.getY() + (float) db / reductionRangeDb * r.getHeight() * 0.62f;
        g.drawText ("-" + juce::String (db), juce::Rectangle<float> (30.0f, 12.0f).withPosition (r.getRight() - 36.0f, y - 6.0f),
                    juce::Justification::centredRight, false);
    }

    // readout
    const auto active = drag.target != Target::none ? drag : hover;
    auto valueText = [this] (const juce::String& id)
    {
        auto* p = processor.apvts.getParameter (id);
        return p != nullptr ? p->getCurrentValueAsText() : juce::String();
    };

    juce::String readout;
    bool hint = false;

    switch (active.target)
    {
        case Target::band:
            readout = "Band " + juce::String (active.band + 1) + "    " + valueText (ids::bandFreq (active.band))
                      + "    " + valueText (ids::bandGain (active.band)) + "    Q " + valueText (ids::bandQ (active.band));
            break;
        case Target::lowCut:   readout = "Range from  " + valueText (ids::lowCut); break;
        case Target::highCut:  readout = "Range to  " + valueText (ids::highCut); break;
        case Target::none:
            readout = "Drag a node to change sensitivity   |   scroll for width   |   drag the side handles to set the range";
            hint = true;
            break;
    }

    g.setFont (ui::font (hint ? 11.5f : 12.5f, ! hint));
    g.setColour (hint ? ui::textDim.withAlpha (0.75f) : ui::text);
    g.drawText (readout, r.reduced (16.0f, 0.0f).withTrimmedBottom (26.0f).removeFromBottom (16.0f),
                juce::Justification::centredRight, true);

    g.setColour (ui::panelEdge);
    g.drawRoundedRectangle (bounds.reduced (0.5f), corner, 1.0f);
}

//==============================================================================
QuellEditor::QuellEditor (QuellProcessor& p)
    : AudioProcessorEditor (&p),
      display (p),
      processor (p),
      depth (p.apvts, ids::depth, "Depth", ui::reduction),
      sharpness (p.apvts, ids::sharpness, "Sharpness"),
      selectivity (p.apvts, ids::selectivity, "Selectivity"),
      attack (p.apvts, ids::attack, "Attack"),
      release (p.apvts, ids::release, "Release"),
      link (p.apvts, ids::link, "Link"),
      balance (p.apvts, ids::balance, "Balance", ui::accent, true),
      mix (p.apvts, ids::mix, "Mix"),
      trim (p.apvts, ids::trim, "Trim", ui::accent, true),
      modeAttachment (*p.apvts.getParameter (ids::mode), [this] (float v) { updateMode (v); }),
      characterAttachment (*p.apvts.getParameter (ids::character), [this] (float v) { updateCharacter (v); }),
      deltaAttachment (p.apvts, ids::delta, delta),
      bypassAttachment (p.apvts, ids::bypass, bypass),
      sidechainAttachment (p.apvts, ids::sidechain, sidechain)
{
    setLookAndFeel (&lnf);

    addAndMakeVisible (display);

    for (auto* k : { &depth, &sharpness, &selectivity, &attack, &release, &link, &balance, &mix, &trim })
        addAndMakeVisible (*k);

    for (auto* b : { &modeLR, &modeMS, &soft, &hard })
    {
        b->setColour (juce::TextButton::buttonOnColourId, ui::accent);
        addAndMakeVisible (*b);
    }

    modeLR.setConnectedEdges (juce::Button::ConnectedOnRight);
    modeMS.setConnectedEdges (juce::Button::ConnectedOnLeft);
    modeLR.onClick = [this] { modeAttachment.setValueAsCompleteGesture (0.0f); };
    modeMS.onClick = [this] { modeAttachment.setValueAsCompleteGesture (1.0f); };
    modeLR.setTooltip ("Process left and right");
    modeMS.setTooltip ("Process mid and side");

    soft.setConnectedEdges (juce::Button::ConnectedOnRight);
    hard.setConnectedEdges (juce::Button::ConnectedOnLeft);
    soft.onClick = [this] { characterAttachment.setValueAsCompleteGesture (0.0f); };
    hard.onClick = [this] { characterAttachment.setValueAsCompleteGesture (1.0f); };
    soft.setTooltip ("Level independent: the same reduction at any input level");
    hard.setTooltip ("Level dependent: louder input is reduced more, quiet passages are left alone");

    sidechain.setClickingTogglesState (true);
    sidechain.setColour (juce::TextButton::buttonOnColourId, ui::sidechain);
    sidechain.setTooltip ("Find resonances in the external sidechain signal and remove them from the input");
    addAndMakeVisible (sidechain);

    delta.setClickingTogglesState (true);
    delta.setColour (juce::TextButton::buttonOnColourId, ui::reduction);
    delta.setTooltip ("Listen to what is being removed");
    addAndMakeVisible (delta);

    bypass.setClickingTogglesState (true);
    bypass.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xffe9edf3));
    addAndMakeVisible (bypass);

    if (processor.getMainBusNumInputChannels() < 2)
        for (juce::Component* c : std::initializer_list<juce::Component*> { &modeLR, &modeMS, &link.slider, &balance.slider })
            c->setEnabled (false);

    modeAttachment.sendInitialUpdate();
    characterAttachment.sendInitialUpdate();

    setResizable (true, true);
    setResizeLimits (940, 560, 1800, 1150);
    setSize (1000, 620);
}

QuellEditor::~QuellEditor()
{
    setLookAndFeel (nullptr);
}

void QuellEditor::updateMode (float value)
{
    const bool ms = value > 0.5f;
    modeLR.setToggleState (! ms, juce::dontSendNotification);
    modeMS.setToggleState (ms, juce::dontSendNotification);
    balance.setTitle (ms ? "Balance M / S" : "Balance L / R");
}

void QuellEditor::updateCharacter (float value)
{
    soft.setToggleState (value < 0.5f, juce::dontSendNotification);
    hard.setToggleState (value >= 0.5f, juce::dontSendNotification);
}

void QuellEditor::paint (juce::Graphics& g)
{
    g.fillAll (ui::background);

    auto header = headerArea;
    g.setColour (ui::text);
    g.setFont (ui::font (21.0f, true).withExtraKerningFactor (0.16f));
    g.drawText ("QUELL", header.removeFromLeft (104), juce::Justification::centredLeft, false);
    g.setColour (ui::textDim);
    g.setFont (ui::font (12.5f));
    g.drawText ("resonance suppressor", header.removeFromLeft (150), juce::Justification::centredLeft, false);

    for (const auto& [name, area] : groups)
    {
        g.setColour (ui::panel);
        g.fillRoundedRectangle (area.toFloat(), 10.0f);
        g.setColour (ui::panelEdge);
        g.drawRoundedRectangle (area.toFloat().reduced (0.5f), 10.0f, 1.0f);

        g.setColour (ui::textDim.withAlpha (0.7f));
        g.setFont (ui::font (10.5f, true).withExtraKerningFactor (0.14f));
        g.drawText (name.toUpperCase(), area.reduced (14, 9).removeFromTop (12), juce::Justification::centredLeft, false);
    }
}

void QuellEditor::resized()
{
    auto r = getLocalBounds().reduced (16, 0);

    headerArea = r.removeFromTop (56);
    auto buttons = headerArea.withSizeKeepingCentre (headerArea.getWidth(), 28);
    bypass.setBounds (buttons.removeFromRight (74));
    buttons.removeFromRight (8);
    delta.setBounds (buttons.removeFromRight (66));
    buttons.removeFromRight (8);
    sidechain.setBounds (buttons.removeFromRight (92));
    buttons.removeFromRight (18);
    modeMS.setBounds (buttons.removeFromRight (92));
    buttons.removeFromRight (4);
    modeLR.setBounds (buttons.removeFromRight (72));
    buttons.removeFromRight (18);
    hard.setBounds (buttons.removeFromRight (62));
    buttons.removeFromRight (4);
    soft.setBounds (buttons.removeFromRight (62));

    r.removeFromBottom (16);
    controlArea = r.removeFromBottom (juce::jlimit (150, 190, getHeight() / 4));
    r.removeFromBottom (12);
    display.setBounds (r);

    struct Group { const char* name; std::vector<Knob*> knobs; };
    const std::vector<Group> layout { { "Suppression", { &depth, &sharpness, &selectivity } },
                                      { "Timing", { &attack, &release } },
                                      { "Stereo", { &link, &balance } },
                                      { "Output", { &mix, &trim } } };

    const int gap = 10;
    const float unit = (float) (controlArea.getWidth() - gap * 3) / 9.0f;
    float x = (float) controlArea.getX();

    groups.clear();

    for (const auto& group : layout)
    {
        const float w = unit * (float) group.knobs.size();
        const juce::Rectangle<int> area (juce::roundToInt (x), controlArea.getY(), juce::roundToInt (w), controlArea.getHeight());
        groups.emplace_back (group.name, area);

        auto inner = area.reduced (6, 0).withTrimmedTop (28).withTrimmedBottom (8);
        const int kw = inner.getWidth() / (int) group.knobs.size();

        for (auto* k : group.knobs)
            k->setBounds (inner.removeFromLeft (kw));

        x += w + (float) gap;
    }
}
