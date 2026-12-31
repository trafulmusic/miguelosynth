// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt
// Miguelo Synth — draws Miguelo in any pose. Pure vector geometry, crisp at every size.
#pragma once

#include "MigueloPose.h"

#include <juce_graphics/juce_graphics.h>

namespace miguelo
{

/** Side of the square sheet he was drawn on, and the height of the floor on it. */
constexpr float kSheetSize = 747.0f, kSheetFloor = 705.0f;

/** Where things ended up in a drawing: for particles, speech bubbles and the glance of his eyes. */
struct MigueloAnchors
{
    juce::Point<float> eyes, mouth, stem, belly, leftHand, rightHand;
    float unit = 1.0f; // size of one pixel of the original drawing
};

/** area: where the square sheet of the original drawing goes. Arms and jumps may reach out of it. */
MigueloAnchors locateMiguelo (juce::Rectangle<float> area, const MigueloPose&);
void drawMiguelo (juce::Graphics&, juce::Rectangle<float> area, const MigueloPose&);

/** Small flat shapes, one unit in size around the origin, shared with the stage's particles. */
enum class Doodle { Note, Notes, Heart, Star, Sparkle, Zed, Drop, Puff };
void addDoodle (juce::Path&, Doodle, const juce::AffineTransform&);

} // namespace miguelo
