// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt
// Miguelo Synth — the little club Miguelo performs in: set, lighting and the string of sound behind him.
#pragma once

#include "MigueloPose.h"
#include "Shapes.h"

namespace miguelo
{

/** Where things are on a stage of a given size. */
struct StageLayout
{
    StageLayout() = default;
    explicit StageLayout (juce::Rectangle<float> bounds);

    juce::Rectangle<float> bounds;
    juce::Rectangle<float> sheet;       // the square that Miguelo is drawn on
    float unit = 1.0f;                  // size of one pixel of his original drawing
    float floor = 0.0f, horizon = 0.0f; // where he stands and where the back wall begins
    juce::Point<float> centre;          // of the attention: his face
};
constexpr float kStageCorner = 16.0f;

/** Wall, floor and plants, kept as an image at the resolution of the screen and lit in the colour of
    the mood. Costs next to nothing while the light does not change. */
class StageBackdrop
{
public:
    void draw (juce::Graphics&, const StageLayout&, const MigueloPose&);

private:
    juce::Image set, lit;
    juce::Colour tint;
};

/** Lights and shadows behind him: party, moon, clouds, and spotlights that follow the loudness. */
void drawStageLights (juce::Graphics&, const StageLayout&, const MigueloPose&, float level);

/** The waveform as a glowing string from side to side. */
void drawSoundString (juce::Graphics&, const StageLayout&, const float* wave, int numPoints, float level);

} // namespace miguelo
