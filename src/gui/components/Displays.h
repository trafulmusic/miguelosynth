// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt
// Miguelo Synth — small graphic displays: waveforms, envelopes, filter curves, meters.
#pragma once

#include "Controls.h"

namespace miguelo
{

/** Calls back on the message thread when any of the given parameters changes. */
class ParamWatcher
{
public:
    ParamWatcher (MigueloProcessor&, std::initializer_list<int> indices, std::function<void()> onChange);

private:
    std::vector<std::unique_ptr<juce::ParameterAttachment>> attachments;
};

/** One cycle of every oscillator wave, taken from the oscillator itself. */
struct WaveShapes
{
    using Shape = std::array<float, 128>;
    WaveShapes();
    /** A pulse can have any width, -1..1. */
    static Shape draw (Wave, float width);
    std::array<Shape, (size_t) Wave::Count> shapes {};
};

/** One period (or a typical stretch, for the random ones) of every LFO wave. */
struct LfoShapes
{
    LfoShapes();
    std::array<std::array<float, 48>, (size_t) LfoWave::Count> shapes {};
};

/** Oscillator wave picker: shows the real waveform. Drag, wheel, arrows or click for the list. */
class WaveSelector : public ValueBox
{
public:
    WaveSelector (GuiContext&, int paramIndex, juce::Colour accent);
    void paint (juce::Graphics&) override;

protected:
    void clicked (const juce::MouseEvent&) override;

private:
    const juce::SharedResourcePointer<WaveShapes> waves {};
    const int widthParam;
    ParamWatcher watcher;
};

/** The LFO shape drawn small next to its name. */
class LfoWaveSelector : public ValueBox
{
public:
    using ValueBox::ValueBox;
    void paint (juce::Graphics&) override;

private:
    const juce::SharedResourcePointer<LfoShapes> waves {};
};

/** ADSR curve with three handles to drag: attack, decay + sustain, release. */
class EnvelopeGraph : public juce::Component
{
public:
    /** firstParam: index of the attack; decay, sustain and release follow. */
    EnvelopeGraph (GuiContext&, int firstParam, juce::Colour accent);
    ~EnvelopeGraph() override { endDrag(); }
    void paint (juce::Graphics&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

private:
    struct Shape { juce::Point<float> start, attack, decay, hold, release; };
    Shape getShape() const;
    int handleAt (juce::Point<float>) const; // 0 attack, 1 decay / sustain, 2 release, -1 none
    void edit (int param, float normalised);
    float position (int param) const;
    void showValues (int handle, bool editing) const;
    void endDrag();

    GuiContext& context;
    const int first;
    const juce::Colour accent;
    int hovered = -1, dragged = -1;
    juce::Point<float> lastDrag;
    std::array<float, 4> dragPositions {};
    ParamWatcher watcher;
};

/** Frequency response of one part's filter for the current knob positions, and which oscillators go into it. */
class FilterGraph : public juce::Component
{
public:
    FilterGraph (GuiContext&, int part, juce::Colour accent);
    void paint (juce::Graphics&) override;

private:
    GuiContext& context;
    const int part;
    const juce::Colour accent;
    ParamWatcher watcher;
};

/** Stereo output meter with peak hold, -48..+6 dB. */
class LevelMeter : public juce::Component
{
public:
    void advance (float peakLeft, float peakRight, float dt);
    void paint (juce::Graphics&) override;

private:
    struct Channel { float db = -100.0f, hold = -100.0f, holdTime = 0.0f; };
    std::array<Channel, 2> channels;
};

} // namespace miguelo
