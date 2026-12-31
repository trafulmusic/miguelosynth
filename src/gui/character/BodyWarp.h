// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt
// Miguelo Synth — bends and squashes the plane Miguelo is drawn on, so that skin, face, props and
// arms all deform together like one soft body.
#pragma once

#include "MigueloPose.h"
#include "Shapes.h"

namespace miguelo
{

/** His body hangs on a spine that starts at the hips. Every horizontal slice of the original drawing
    stays attached to the spine while it curves, stretches and wobbles. */
class BodyWarp
{
public:
    using Point = shapes::Point;

    explicit BodyWarp (const MigueloPose& pose)
        : wave (pose.wave), wavePhase (pose.wavePhase), faceTilt (pose.tilt),
          faceTurn (std::clamp (pose.turn, -1.0f, 1.0f) * (pose.turn < 0.0f ? 0.24f : 0.34f)),
          faceShift (std::clamp (pose.nod, -1.0f, 1.0f) * 17.0f)
    {
        const float height = std::exp (-0.5f * std::clamp (pose.squash, -1.5f, 1.5f));
        const float width = 1.0f / std::sqrt (height); // he keeps his volume

        for (int i = 0; i < kNodes; ++i)
        {
            const float up = heightOf (i), t = up / kHeadHeight;
            const float angle = pose.lean + pose.bend * (up > 0.0f ? t : 0.4f * t)
                              + pose.stem * shapes::smooth (360.0f, 580.0f, up);
            const float belly = std::sin (juce::MathConstants<float>::pi * shapes::saturate (0.08f + 0.92f * t));
            spine[(size_t) i] = { {}, { std::cos (angle), std::sin (angle) }, 1.0f + (width - 1.0f) * (0.45f + 0.75f * belly) };
        }

        // Walk along the spine from the hips, upwards and downwards
        const Point hips (kAxis + pose.x, kHips - pose.lift);
        const float step = kStep * height;
        auto stepUp = [step] (const Node& a, const Node& b)
        {
            const auto across = (a.across + b.across) * 0.5f;
            return Point (across.y, -across.x) * step;
        };
        spine[kHipNode].centre = hips;
        for (int i = kHipNode + 1; i < kNodes; ++i)
            spine[(size_t) i].centre = spine[(size_t) i - 1].centre + stepUp (spine[(size_t) i - 1], spine[(size_t) i]);
        for (int i = kHipNode; --i >= 0;)
            spine[(size_t) i].centre = spine[(size_t) i + 1].centre - stepUp (spine[(size_t) i + 1], spine[(size_t) i]);
    }

    /** From the original drawing to where that point is now. */
    Point operator() (Point p) const
    {
        const float up = kHips - p.y, position = (up - kLowest) / kStep;
        const auto index = (size_t) std::clamp (position, 0.0f, (float) (kNodes - 2));
        const float t = position - (float) index; // beyond the ends the last slices just continue
        const auto& a = spine[index];
        const auto& b = spine[index + 1];

        const auto centre = shapes::mix (a.centre, b.centre, t), across = shapes::mix (a.across, b.across, t);
        const float jelly = wave * std::sin (wavePhase + up * 0.0125f) * shapes::smooth (-80.0f, 260.0f, up);
        return centre + across * ((p.x - kAxis) * shapes::mix (a.width, b.width, t) + jelly);
    }

    /** The deformation around a point, for things that move along but keep their own shape. */
    juce::AffineTransform around (Point p) const
    {
        constexpr float d = 6.0f;
        const auto right = ((*this) (p.translated (d, 0.0f)) - (*this) (p.translated (-d, 0.0f))) * (0.5f / d);
        const auto down  = ((*this) (p.translated (0.0f, d)) - (*this) (p.translated (0.0f, -d))) * (0.5f / d);
        const auto at = (*this) (p);
        return { right.x, down.x, at.x, right.y, down.y, at.y };
    }

    /** Like around(), for features of the face: they sit on the front of a cylinder, so turning the
        head slides and foreshortens them. */
    juce::AffineTransform onFace (Point p) const
    {
        const float before = std::asin (std::clamp ((p.x - kFaceX) / kFaceRadius, -0.95f, 0.95f)), after = before + faceTurn;
        const auto turned = juce::AffineTransform::rotation (faceTilt, kFaceX, kFaceY);
        const auto moved = Point (kFaceX + kFaceRadius * std::sin (after), p.y - faceShift).transformedBy (turned);
        return juce::AffineTransform::scale (std::cos (after) / std::cos (before), 1.0f).rotated (faceTilt).followedBy (around (moved));
    }

private:
    static constexpr float kAxis = 415.0f, kHips = 600.0f, kHeadHeight = 560.0f;
    static constexpr float kStep = 15.0f, kLowest = -75.0f;
    static constexpr int kNodes = 46, kHipNode = 5;
    static constexpr float kFaceX = 438.0f, kFaceY = 335.0f, kFaceRadius = 105.0f;

    static float heightOf (int node) { return kLowest + kStep * (float) node; }

    struct Node { Point centre, across; float width = 1.0f; };
    std::array<Node, kNodes> spine;
    float wave, wavePhase, faceTilt, faceTurn, faceShift;
};

} // namespace miguelo
