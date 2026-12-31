// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt
// Miguelo Synth — small geometry helpers for the flat drawings. Every shape runs anticlockwise on
// screen, so shapes that overlap inside one path merge instead of punching holes into each other.
#pragma once

#include <juce_graphics/juce_graphics.h>

#include <algorithm>
#include <cmath>

namespace miguelo::shapes
{

using Point = juce::Point<float>;

inline float mix (float a, float b, float t)      { return a + (b - a) * t; }
inline Point mix (Point a, Point b, float t)      { return a + (b - a) * t; }
inline float saturate (float x)                   { return std::clamp (x, 0.0f, 1.0f); }
inline float smooth (float from, float to, float x)
{
    const float t = saturate ((x - from) / (to - from));
    return t * t * (3.0f - 2.0f * t);
}

inline Point cubicAt (const Point* c, float t)
{
    const float u = 1.0f - t;
    return c[0] * (u * u * u) + c[1] * (3.0f * u * u * t) + c[2] * (3.0f * u * t * t) + c[3] * (t * t * t);
}

/** A stroke along a polyline whose width changes from point to point. */
void addRibbon (juce::Path&, const Point* centre, const float* halfWidth, int numPoints, bool roundStart, bool roundEnd);

/** The area between two polylines that run side by side from left to right, grown by a margin with
    round corners. Where they touch, this is a stroke. */
void addSwollen (juce::Path&, const Point* lower, const Point* upper, int numPoints, float margin);

void addOval (juce::Path&, Point centre, float radiusX, float radiusY);

} // namespace miguelo::shapes
