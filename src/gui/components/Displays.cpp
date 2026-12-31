// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt

#include "Displays.h"

#include "engine/Filter.h"
#include "engine/Lfo.h"
#include "engine/Oscillator.h"

namespace miguelo
{
namespace
{
template <typename Array>
juce::Path shapePath (const Array& values, juce::Rectangle<float> r)
{
    juce::Path p;
    for (size_t i = 0; i < values.size(); ++i)
    {
        const float x = r.getX() + r.getWidth() * (float) i / (float) (values.size() - 1);
        const float y = r.getCentreY() - juce::jlimit (-1.0f, 1.0f, values[i]) * r.getHeight() * 0.5f;
        if (i == 0) p.startNewSubPath (x, y);
        else        p.lineTo (x, y);
    }
    return p;
}

void strokeGlow (juce::Graphics& g, const juce::Path& p, juce::Colour c, float width)
{
    g.setColour (c.withAlpha (0.22f));
    g.strokePath (p, juce::PathStrokeType (width * 2.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour (c);
    g.strokePath (p, juce::PathStrokeType (width, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}
} // namespace

//==============================================================================
WaveShapes::WaveShapes()
{
    UnisonOscillator::initialiseTables();
    for (size_t w = 0; w < shapes.size(); ++w) shapes[w] = draw ((Wave) w, 0.0f);
}

WaveShapes::Shape WaveShapes::draw (Wave wave, float width)
{
    Shape shape {};
    Rng rng;
    UnisonOscillator osc;
    osc.start (true, 0.0f, rng);
    OscBlock block;
    block.wave = wave;
    block.width = width;
    block.freqHz = 100.0f;
    std::array<float, 32> right;
    for (size_t i = 0; i < shape.size(); i += right.size())
    {
        right.fill (0.0f);
        osc.process (block, shape.data() + i, right.data(), (int) right.size(), 100.0 * (double) shape.size(), 45.0 * (double) shape.size());
    }
    // Only the noise and the narrow pulses are higher than the picture
    const auto range = juce::FloatVectorOperations::findMinAndMax (shape.data(), shape.size());
    const float low = UnisonOscillator::lowPart (wave, width), highest = juce::jmax (range.getEnd(), -range.getStart());
    const float height = low > 0.0f ? 2.0f * juce::jmax (low, 1.0f - low) : highest > 1.2f ? highest : 1.0f;
    for (auto& x : shape) x /= height;
    return shape;
}

LfoShapes::LfoShapes()
{
    constexpr double sampleRate = 48000.0;
    for (size_t w = 0; w < shapes.size(); ++w)
    {
        const auto wave = (LfoWave) w;
        const bool aperiodic = wave == LfoWave::Random || wave == LfoWave::SampleHold || wave == LfoWave::Lorenz;
        Lfo lfo;
        lfo.prepare (sampleRate);
        lfo.reset (0.0, 7);
        for (auto& x : shapes[w]) x = lfo.process (wave, aperiodic ? 3.0f : 1.0f, (int) sampleRate / (int) shapes[w].size());
    }
}

//==============================================================================
ParamWatcher::ParamWatcher (MigueloProcessor& p, std::initializer_list<int> indices, std::function<void()> onChange)
{
    for (int i : indices)
        attachments.push_back (std::make_unique<juce::ParameterAttachment> (p.getParam (i), [onChange] (float) { onChange(); }));
}

//==============================================================================
WaveSelector::WaveSelector (GuiContext& c, int paramIndex, juce::Colour accentColour)
    : ValueBox (c, paramIndex, accentColour), widthParam (oscWidthParam ((paramIndex - kOscBase) / kOscStride)),
      watcher (c.processor, { widthParam }, [this] { repaint(); })
{
}

void WaveSelector::clicked (const juce::MouseEvent& e)
{
    if (e.position.y < (float) getHeight() - 17.0f) { ValueBox::clicked (e); return; }
    if (e.position.x < 18.0f)                       step (-1);
    else if (e.position.x > (float) getWidth() - 18.0f) step (1);
    else                                            ValueBox::clicked (e);
}

void WaveSelector::paint (juce::Graphics& g)
{
    const bool hot = isMouseOver() || isBeingEdited();
    auto area = getLocalBounds().toFloat();
    drawWell (g, area);

    auto name = area.removeFromBottom (17.0f);
    drawLabel (g, getValueText(), name.reduced (16.0f, 0.0f), FontWeight::SemiBold, 12.0f, hot ? accent : colours::cream);
    juce::Path arrows;
    arrows.addTriangle (name.getX() + 6.0f, name.getCentreY(), name.getX() + 11.0f, name.getCentreY() - 4.0f, name.getX() + 11.0f, name.getCentreY() + 4.0f);
    arrows.addTriangle (name.getRight() - 6.0f, name.getCentreY(), name.getRight() - 11.0f, name.getCentreY() - 4.0f, name.getRight() - 11.0f, name.getCentreY() + 4.0f);
    g.setColour (hot ? accent : colours::creamDim);
    g.fillPath (arrows);

    const auto plot = area.reduced (9.0f, 8.0f);
    g.setColour (colours::inkLight);
    g.fillRect (plot.withSizeKeepingCentre (plot.getWidth(), 1.0f));
    const auto wave = (Wave) (int) getValue();
    const float width = 0.01f * context.processor.getValue (widthParam);
    const bool isStored = juce::exactlyEqual (width, 0.0f) || UnisonOscillator::lowPart (wave, width) <= 0.0f;
    strokeGlow (g, shapePath (isStored ? waves->shapes[(size_t) wave] : WaveShapes::draw (wave, width), plot), hot ? accent.brighter (0.2f) : accent, 1.8f);
}

void LfoWaveSelector::paint (juce::Graphics& g)
{
    const bool hot = isMouseOver() || isBeingEdited();
    auto area = getLocalBounds().toFloat();
    drawWell (g, area, 7.0f);
    const auto plot = area.removeFromLeft (area.getHeight() * 1.5f).reduced (4.0f, 4.5f);
    strokeGlow (g, shapePath (waves->shapes[(size_t) getValue()], plot), hot ? accent.brighter (0.2f) : accent, 1.3f);
    drawLabel (g, getValueText(), area.withTrimmedLeft (2.0f), FontWeight::SemiBold, 12.0f, hot ? accent : colours::cream, juce::Justification::centredLeft);
}

//==============================================================================
EnvelopeGraph::EnvelopeGraph (GuiContext& c, int firstParam, juce::Colour accentColour)
    : context (c), first (firstParam), accent (accentColour),
      watcher (c.processor, { firstParam, firstParam + 1, firstParam + 2, firstParam + 3 }, [this] { repaint(); })
{
}

float EnvelopeGraph::position (int param) const
{
    return valueToNormalised (paramInfo (first + param), context.processor.getValue (first + param));
}

EnvelopeGraph::Shape EnvelopeGraph::getShape() const
{
    // Attack, decay and release each get up to 30 % of the width, the held part the rest
    const auto r = getLocalBounds().toFloat().reduced (8.0f, 9.0f);
    const float unit = r.getWidth() * 0.30f, sustainY = r.getBottom() - position (2) * r.getHeight();
    Shape s;
    s.start = r.getBottomLeft();
    s.attack = { r.getX() + position (0) * unit, r.getY() };
    s.decay = { s.attack.x + 5.0f + position (1) * unit, sustainY };
    s.hold = { r.getRight() - 4.0f - position (3) * unit, sustainY };
    s.release = { r.getRight(), r.getBottom() };
    s.release.x = s.hold.x + 4.0f + position (3) * unit;
    return s;
}

int EnvelopeGraph::handleAt (juce::Point<float> p) const
{
    const auto s = getShape();
    const juce::Point<float> handles[] { s.attack, s.decay, s.hold };
    int best = -1;
    float bestDistance = 26.0f;
    for (int i = 0; i < 3; ++i)
        if (const float d = handles[i].getDistanceFrom (p); d < bestDistance) { best = i; bestDistance = d; }
    return best;
}

void EnvelopeGraph::mouseMove (const juce::MouseEvent& e)
{
    const int h = handleAt (e.position);
    if (std::exchange (hovered, h) == h) return;
    showValues (h, false);
    repaint();
}

void EnvelopeGraph::mouseExit (const juce::MouseEvent&) { hovered = -1; repaint(); }

namespace
{
/** What each handle moves: attack; decay and sustain; release and sustain. */
constexpr int kHandleParams[3][2] { { 0, -1 }, { 1, 2 }, { 3, 2 } };
}

void EnvelopeGraph::showValues (int handle, bool editing) const
{
    if (handle < 0 || context.onValue == nullptr) return;
    juce::StringArray values;
    for (const int param : kHandleParams[handle])
        if (param >= 0)
        {
            const auto& info = paramInfo (first + param);
            values.add (juce::String (info.label) + " " + juce::String::fromUTF8 (valueToText (info, context.processor.getValue (first + param)).c_str()));
        }
    const juce::String name (paramInfo (first).name); // "Amp Env A Attack"
    context.onValue (name.upToLastOccurrenceOf (" ", false, false), values.joinIntoString ("   "), editing);
}

void EnvelopeGraph::mouseDown (const juce::MouseEvent& e)
{
    dragged = handleAt (e.position);
    lastDrag = e.position;
    if (dragged < 0) return;
    context.processor.getUndoManager().beginNewTransaction();
    for (const int param : kHandleParams[dragged])
        if (param >= 0)
        {
            dragPositions[(size_t) param] = position (param);
            context.processor.getParam (first + param).beginChangeGesture();
        }
}

void EnvelopeGraph::edit (int param, float normalised)
{
    const float n = juce::jlimit (0.0f, 1.0f, normalised);
    dragPositions[(size_t) param] = n;
    context.processor.getParam (first + param).setValueNotifyingHost (n);
}

void EnvelopeGraph::mouseDrag (const juce::MouseEvent& e)
{
    if (dragged < 0) return;
    const float fine = e.mods.isShiftDown() ? 0.1f : 1.0f;
    const float dx = (e.position.x - lastDrag.x) / ((float) getWidth() * 0.30f) * fine;
    const float dy = (e.position.y - lastDrag.y) / (float) getHeight() * fine;
    lastDrag = e.position;

    if (dragged == 0) edit (0, dragPositions[0] + dx);
    if (dragged == 1) { edit (1, dragPositions[1] + dx); edit (2, dragPositions[2] - dy); }
    if (dragged == 2) { edit (3, dragPositions[3] - dx); edit (2, dragPositions[2] - dy); }
    showValues (dragged, true);
}

void EnvelopeGraph::mouseUp (const juce::MouseEvent&) { endDrag(); }

void EnvelopeGraph::endDrag()
{
    if (dragged < 0) return;
    for (const int param : kHandleParams[dragged])
        if (param >= 0) context.processor.getParam (first + param).endChangeGesture();
    dragged = -1;
    repaint();
}

void EnvelopeGraph::paint (juce::Graphics& g)
{
    const auto area = getLocalBounds().toFloat();
    drawWell (g, area);
    const auto s = getShape();

    // Every stage gets there like in the engine: exponentially, within two time constants
    juce::Path line;
    line.startNewSubPath (s.start);
    auto stage = [&line] (juce::Point<float> from, juce::Point<float> to)
    {
        constexpr int steps = 14;
        for (int i = 1; i <= steps; ++i)
        {
            const float t = (float) i / (float) steps, way = (1.0f - std::exp (-2.0f * t)) / (1.0f - std::exp (-2.0f));
            line.lineTo (from.x + (to.x - from.x) * t, from.y + (to.y - from.y) * way);
        }
    };
    stage (s.start, s.attack);
    stage (s.attack, s.decay);
    line.lineTo (s.hold);
    stage (s.hold, s.release);

    auto fill = line;
    fill.closeSubPath();
    g.setGradientFill ({ accent.withAlpha (0.30f), 0.0f, area.getY(), accent.withAlpha (0.03f), 0.0f, area.getBottom(), false });
    g.fillPath (fill);
    strokeGlow (g, line, accent, 1.8f);

    const juce::Point<float> handles[] { s.attack, s.decay, s.hold };
    for (int i = 0; i < 3; ++i)
    {
        const bool hot = i == (dragged >= 0 ? dragged : hovered);
        const auto dot = juce::Rectangle<float> (hot ? 10.0f : 7.0f, hot ? 10.0f : 7.0f).withCentre (handles[i]);
        g.setColour (hot ? accent.brighter (0.4f) : colours::cream);
        g.fillEllipse (dot);
        g.setColour (colours::ink);
        g.drawEllipse (dot, 1.2f);
    }
}

//==============================================================================
FilterGraph::FilterGraph (GuiContext& c, int partIndex, juce::Colour accentColour)
    : context (c), part (partIndex), accent (accentColour),
      watcher (c.processor, { filterParam (partIndex, FltType), filterParam (partIndex, FltSlope), filterParam (partIndex, FltInput), filterParam (partIndex, FltCutoff),
                              filterParam (partIndex, FltReso), filterCtrlParam (FcCutoff), filterCtrlParam (FcReso) }, [this] { repaint(); })
{
    setInterceptsMouseClicks (false, false);
}

void FilterGraph::paint (juce::Graphics& g)
{
    const auto area = getLocalBounds().toFloat();
    drawWell (g, area);
    const auto plot = area.reduced (5.0f, 6.0f);

    auto value = [this] (int p) { return context.processor.getValue (p); };
    FilterBlock filter;
    filter.type = (FilterType) (int) value (filterParam (part, FltType));
    filter.slope24 = value (filterParam (part, FltSlope)) >= 0.5f;
    filter.cutoffHz = value (filterParam (part, FltCutoff)) * std::exp2 (0.01f * value (filterCtrlParam (FcCutoff)) * kFilterCtrlSemitones / 12.0f);
    filter.reso = juce::jlimit (0.0f, 1.1f, 0.01f * (value (filterParam (part, FltReso)) + value (filterCtrlParam (FcReso)))); // the most that has a finite peak

    constexpr float dbTop = 24.0f, dbBottom = -42.0f;
    juce::Path line;
    for (int i = 0; i <= 96; ++i)
    {
        const float x = (float) i / 96.0f, db = gainToDb (VoiceFilter::gainAt (20.0 * std::pow (1000.0, x), filter, 88200.0));
        const juce::Point<float> p (plot.getX() + x * plot.getWidth(),
                                    juce::jmap (juce::jlimit (dbBottom, dbTop, db), dbBottom, dbTop, plot.getBottom(), plot.getY()));
        if (i == 0) line.startNewSubPath (p);
        else        line.lineTo (p);
    }
    auto fill = line;
    fill.lineTo (plot.getBottomRight());
    fill.lineTo (plot.getBottomLeft());
    fill.closeSubPath();
    g.setGradientFill ({ accent.withAlpha (0.32f), 0.0f, plot.getY(), accent.withAlpha (0.03f), 0.0f, plot.getBottom(), false });
    g.fillPath (fill);
    strokeGlow (g, line, accent, 1.8f);

    // The oscillators that arrive here
    const auto input = (FilterInput) (int) value (filterParam (part, FltInput));
    auto r = juce::Rectangle<float> (area.getRight() - 48.0f, area.getY() + 5.0f, 13.0f, 13.0f);
    for (int p = 0; p < kNumParts; ++p, r.translate (15.0f, 0.0f))
    {
        const bool arrives = input == FilterInput::Both || input == (p == 0 ? FilterInput::PartA : FilterInput::PartB);
        g.setColour (arrives ? (p == 0 ? colours::partA : colours::partB) : colours::inkLight);
        g.fillEllipse (r);
        drawLabel (g, p == 0 ? "A" : "B", r, FontWeight::Bold, 10.0f, arrives ? colours::ink : colours::inkLine);
    }
    juce::Path arrow;
    arrow.addTriangle (r.getX() + 1.0f, r.getCentreY() - 3.5f, r.getX() + 1.0f, r.getCentreY() + 3.5f, r.getX() + 7.0f, r.getCentreY());
    g.setColour (input == FilterInput::None ? colours::inkLight : colours::cream);
    g.fillPath (arrow);
}

//==============================================================================
void LevelMeter::advance (float peakLeft, float peakRight, float dt)
{
    const float peaks[] { peakLeft, peakRight };
    bool moved = false;
    for (size_t c = 0; c < 2; ++c)
    {
        auto& ch = channels[c];
        const auto before = ch;
        const float now = juce::jmax (-100.0f, gainToDb (peaks[c]));
        ch.db = juce::jmax (now, ch.db - 45.0f * dt);
        ch.holdTime += dt;
        if (ch.db >= ch.hold) { ch.hold = ch.db; ch.holdTime = 0.0f; }
        else if (ch.holdTime > 1.2f) ch.hold = juce::jmax (ch.db, ch.hold - 30.0f * dt);
        moved = moved || std::abs (before.db - ch.db) > 0.05f || std::abs (before.hold - ch.hold) > 0.05f;
    }
    if (moved) repaint();
}

void LevelMeter::paint (juce::Graphics& g)
{
    constexpr float low = -48.0f, high = 6.0f;
    constexpr int segments = 27;
    auto area = getLocalBounds().toFloat();
    const float gap = 3.0f, w = (area.getWidth() - gap) * 0.5f, h = area.getHeight() / (float) segments;

    for (size_t c = 0; c < 2; ++c)
    {
        const auto& ch = channels[c];
        for (int i = 0; i < segments; ++i)
        {
            const float db = juce::jmap ((float) i, 0.0f, (float) (segments - 1), low, high);
            const auto cell = juce::Rectangle<float> (area.getX() + (float) c * (w + gap), area.getBottom() - h * (float) (i + 1), w, h - 1.3f);
            const auto colour = db > 0.0f ? colours::tongue : db > -9.0f ? colours::banana : colours::mod;
            const bool lit = ch.db >= db, held = std::abs (ch.hold - db) < (high - low) / (float) (segments - 1) * 0.5f && ch.hold > low;
            g.setColour (lit || held ? colour : colours::inkDark);
            g.fillRoundedRectangle (cell, 1.2f);
        }
    }
}

} // namespace miguelo
