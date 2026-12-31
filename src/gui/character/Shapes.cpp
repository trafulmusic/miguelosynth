// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt

#include "Shapes.h"

namespace miguelo::shapes
{
namespace
{
constexpr float kArc = 0.5523f; // control point distance of a cubic quarter circle

/** Half a turn around centre, from centre + side to centre - side, passing through centre + ahead. */
void addHalfTurn (juce::Path& path, Point centre, Point side, Point ahead)
{
    path.cubicTo (centre + side + ahead * kArc, centre + ahead + side * kArc, centre + ahead);
    path.cubicTo (centre + ahead - side * kArc, centre - side + ahead * kArc, centre - side);
}

/** Vector of the given length at a right angle to the polyline, on the right-hand side of its direction on screen. */
Point sidewaysAt (const Point* c, int n, int i, float length)
{
    const auto along = c[std::min (i + 1, n - 1)] - c[std::max (i - 1, 0)];
    const float distance = std::hypot (along.x, along.y);
    return distance > 1.0e-5f ? Point (-along.y, along.x) * (length / distance) : Point (0.0f, length);
}
} // namespace

void addRibbon (juce::Path& path, const Point* c, const float* w, int n, bool roundStart, bool roundEnd)
{
    auto sideways = [=] (int i) { return sidewaysAt (c, n, i, w[i]); };
    auto forwards = [] (Point side) { return Point (side.y, -side.x); };

    path.startNewSubPath (c[0] + sideways (0));
    for (int i = 1; i < n; ++i) path.lineTo (c[i] + sideways (i));
    const auto last = sideways (n - 1), first = sideways (0);
    if (roundEnd) addHalfTurn (path, c[n - 1], last, forwards (last));
    for (int i = n; --i >= 0;) path.lineTo (c[i] - sideways (i));
    if (roundStart) addHalfTurn (path, c[0], first * -1.0f, forwards (first) * -1.0f);
    path.closeSubPath();
}

void addSwollen (juce::Path& path, const Point* lower, const Point* upper, int n, float margin)
{
    /** Swings around a corner from one side vector to the next. */
    auto addCorner = [&path, margin] (Point corner, Point from, Point to)
    {
        constexpr int steps = 8;
        const float start = std::atan2 (from.y, from.x);
        float swing = std::atan2 (to.y, to.x) - start;
        while (swing > 0.0f) swing -= juce::MathConstants<float>::twoPi;
        if (swing < -1.2f * juce::MathConstants<float>::pi) swing += juce::MathConstants<float>::twoPi; // a concave corner
        for (int i = 0; i <= steps; ++i)
        {
            const float angle = start + swing * (float) i / (float) steps;
            path.lineTo (corner + Point (std::cos (angle), std::sin (angle)) * margin);
        }
    };
    auto below = [=] (int i) { return sidewaysAt (lower, n, i, margin); };
    auto above = [=] (int i) { return sidewaysAt (upper, n, i, margin) * -1.0f; };

    path.startNewSubPath (lower[0] + below (0));
    for (int i = 1; i < n; ++i) path.lineTo (lower[i] + below (i));
    addCorner (lower[n - 1], below (n - 1), above (n - 1));
    for (int i = n; --i >= 0;) path.lineTo (upper[i] + above (i));
    addCorner (upper[0], above (0), below (0));
    path.closeSubPath();
}

void addOval (juce::Path& path, Point c, float rx, float ry)
{
    path.startNewSubPath (c.x - rx, c.y);
    path.cubicTo (c.x - rx, c.y + ry * kArc, c.x - rx * kArc, c.y + ry, c.x, c.y + ry);
    path.cubicTo (c.x + rx * kArc, c.y + ry, c.x + rx, c.y + ry * kArc, c.x + rx, c.y);
    path.cubicTo (c.x + rx, c.y - ry * kArc, c.x + rx * kArc, c.y - ry, c.x, c.y - ry);
    path.cubicTo (c.x - rx * kArc, c.y - ry, c.x - rx, c.y - ry * kArc, c.x - rx, c.y);
    path.closeSubPath();
}

} // namespace miguelo::shapes
