// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt

#include "StageSet.h"
#include "MigueloPainter.h"
#include "gui/Theme.h"

namespace miguelo
{
namespace
{
using namespace shapes;
using juce::AffineTransform;
using juce::Colour;
using juce::Path;

constexpr float kTurn = juce::MathConstants<float>::twoPi;

namespace paint
{
const Colour wall       { 0xfff28f3b };
const Colour wallRay    { 0xffee8232 };
const Colour boards     { 0xffb9552e };
const Colour boardsDark { 0xffa94a28 };
const Colour edge       { 0xff7d3220 };
const Colour leaf       { 0xff4fae5e };
const Colour leafLight  { 0xff7cc95f };
const Colour leafDark   { 0xff2f8a53 };
const Colour leafDeep   { 0xff24744a };
const Colour light      { 0xfffff0b0 };
const Colour dusk       { 0xff7a2f7e };
const Colour night      { 0xff1d2560 };
const Colour alarm      { 0xff6e0b18 };
const Colour dream      { 0xff7c50d8 };
const Colour cloudFar   { 0xffd9a8d8 };
const Colour cloudNear  { 0xfffbe6ec };
const Colour party      { 0xff5a1f8a };
const Colour discoPink  { 0xffff5fa2 };
const Colour discoBlue  { 0xff45b8e8 };
const Colour discoGold  { 0xffff9a3d };
const Colour discoMint  { 0xff4fd1a5 };
} // namespace paint

/** One wedge of light from a centre, wide enough to leave the stage. */
void addRay (Path& path, Point centre, float angle, float halfWidth, float length)
{
    path.addTriangle (centre, centre + Point (std::cos (angle + halfWidth), std::sin (angle + halfWidth)) * length,
                      centre + Point (std::cos (angle - halfWidth), std::sin (angle - halfWidth)) * length);
}

/** Half of a banana leaf, torn by the wind, on one side of its curved rib. */
Path leafHalf (const Point* rib, float width, float side)
{
    constexpr int n = 90;
    constexpr float tears = 6.0f;
    Path path;
    path.startNewSubPath (rib[0]);
    for (int i = 1; i < n; ++i)
    {
        const float t = (float) i / (float) n, along = t * tears + (side > 0.0f ? 0.0f : 0.45f);
        const auto direction = cubicAt (rib, std::min (1.0f, t + 0.01f)) - cubicAt (rib, t - 0.01f);
        const auto forwards = direction / std::max (1.0e-4f, std::hypot (direction.x, direction.y));
        const float nearTear = std::fabs (along - std::round (along)) / 0.16f;
        const float w = width * std::pow (std::sin (0.5f * kTurn * std::pow (t, 0.8f)), 0.7f) * mix (0.42f, 1.0f, smooth (0.0f, 1.0f, nearTear));
        path.lineTo (cubicAt (rib, t) + Point (-forwards.y, forwards.x) * (w * side) + forwards * (0.45f * w));
    }
    path.lineTo (rib[3]);
    for (int i = n; --i > 0;) path.lineTo (cubicAt (rib, (float) i / (float) n));
    path.closeSubPath();
    return path;
}

void drawLeaf (juce::Graphics& g, const Point (&rib)[4], float width, Colour upper, Colour lower, Colour vein)
{
    g.setColour (upper);
    g.fillPath (leafHalf (rib, width, 1.0f));
    g.setColour (lower);
    g.fillPath (leafHalf (rib, width, -1.0f));

    std::array<Point, 20> line;
    std::array<float, 20> thickness;
    for (size_t i = 0; i < line.size(); ++i)
    {
        const float t = (float) i / (float) (line.size() - 1);
        line[i] = cubicAt (rib, t);
        thickness[i] = width * mix (0.055f, 0.012f, t);
    }
    Path spine;
    addRibbon (spine, line.data(), thickness.data(), (int) line.size(), true, true);
    g.setColour (vein);
    g.fillPath (spine);
}

void drawWall (juce::Graphics& g, const StageLayout& s)
{
    g.setColour (paint::wall);
    g.fillRect (s.bounds);

    constexpr int rays = 13;
    const float reach = s.bounds.getWidth() + s.bounds.getHeight();
    Path burst;
    for (int i = 0; i < rays; ++i) addRay (burst, s.centre, kTurn * ((float) i + 0.12f) / rays, 0.25f * kTurn / rays, reach);
    g.setColour (paint::wallRay);
    g.fillPath (burst);
}

void drawFloor (juce::Graphics& g, const StageLayout& s)
{
    const auto area = s.bounds.withTop (s.horizon);
    g.setColour (paint::boards);
    g.fillRect (area);

    // Boards run towards a point behind the wall
    const Point vanishing (s.centre.x, s.horizon - 2.2f * area.getHeight());
    const float spacing = 0.115f * std::max (s.bounds.getWidth(), 1.3f * s.bounds.getHeight());
    Path boards;
    for (int i = -7; i <= 7; i += 2)
    {
        auto at = [&] (float column, float y) { return Point (mix (vanishing.x, vanishing.x + column * spacing, (y - vanishing.y) / (area.getBottom() - vanishing.y)), y); };
        boards.addQuadrilateral (at ((float) i - 0.5f, area.getY()).x, area.getY(), at ((float) i + 0.5f, area.getY()).x, area.getY(),
                                 at ((float) i + 0.5f, area.getBottom()).x, area.getBottom(), at ((float) i - 0.5f, area.getBottom()).x, area.getBottom());
    }
    g.setColour (paint::boardsDark);
    g.fillPath (boards);
    g.setColour (paint::edge.withAlpha (0.35f));
    g.fillRect (area.withHeight (std::max (1.5f, 5.0f * s.unit)));
}

/** A leaf in units of the stage's height, measured from one of its corners. */
struct Leaf { Point rib[4]; bool isRight, isHanging; float width; Colour upper, lower, vein; };

void drawPlants (juce::Graphics& g, const StageLayout& s, Colour light)
{
    const Leaf leaves[] =
    {
        { { { -0.04f, 0.10f }, { 0.03f, 0.12f }, { 0.09f, 0.20f }, { 0.10f, 0.33f } }, false, true, 0.065f, paint::leafDeep, paint::leafDark, paint::leaf },
        { { { -0.06f, 0.02f }, { 0.08f, -0.02f }, { 0.19f, 0.04f }, { 0.28f, 0.17f } }, false, true, 0.075f, paint::leaf, paint::leafDark, paint::leafLight },
        { { { 0.02f, -0.06f }, { 0.00f, 0.22f }, { 0.07f, 0.42f }, { 0.20f, 0.50f } }, false, false, 0.090f, paint::leafDark, paint::leafDeep, paint::leaf },
        { { { -0.02f, -0.04f }, { 0.10f, 0.10f }, { 0.20f, 0.17f }, { 0.33f, 0.14f } }, false, false, 0.080f, paint::leafLight, paint::leaf, paint::light.withAlpha (0.8f) },

        { { { -0.05f, 0.00f }, { 0.05f, 0.00f }, { 0.12f, 0.06f }, { 0.17f, 0.17f } }, true, true, 0.062f, paint::leafDark, paint::leafDeep, paint::leaf },
        { { { 0.10f, -0.08f }, { 0.10f, 0.12f }, { 0.13f, 0.26f }, { 0.25f, 0.35f } }, true, false, 0.070f, paint::leafDark, paint::leafDeep, paint::leaf },
        { { { -0.02f, -0.02f }, { -0.01f, 0.22f }, { 0.03f, 0.44f }, { 0.13f, 0.57f } }, true, false, 0.085f, paint::leaf, paint::leafDark, paint::leafLight },
        { { { -0.02f, -0.05f }, { 0.08f, 0.06f }, { 0.17f, 0.11f }, { 0.29f, 0.07f } }, true, false, 0.072f, paint::leafLight, paint::leaf, paint::light.withAlpha (0.8f) }
    };
    const float h = s.bounds.getHeight();
    for (const auto& leaf : leaves)
    {
        Point rib[4];
        std::transform (std::begin (leaf.rib), std::end (leaf.rib), rib, [&] (Point p)
        {
            return Point (leaf.isRight ? s.bounds.getRight() - p.x * h : s.bounds.getX() + p.x * h,
                          leaf.isHanging ? s.bounds.getY() + p.y * h : s.bounds.getBottom() - p.y * h);
        });
        drawLeaf (g, rib, leaf.width * h, leaf.upper.overlaidWith (light), leaf.lower.overlaidWith (light), leaf.vein.overlaidWith (light));
    }
}

//==============================================================================
/** The light of the mood, to be laid over the set. */
Colour ambienceOf (const MigueloPose& pose)
{
    const float darkness = saturate (pose.night);
    const struct { Colour colour; float amount; } filters[] =
    {
        { paint::party, 0.72f * pose.party }, { paint::dream, 0.66f * pose.dream }, { paint::alarm, 0.72f * pose.alarm },
        { paint::dusk.interpolatedWith (paint::night, darkness), 0.92f * std::pow (darkness, 0.6f) }
    };
    Colour light = paint::night.withAlpha (0.0f);
    for (const auto& filter : filters)
        if (filter.amount > 0.004f) light = light.overlaidWith (filter.colour.withAlpha (saturate (filter.amount)));
    return light;
}

void drawPartyLights (juce::Graphics& g, const StageLayout& s, const MigueloPose& pose)
{
    const Colour lights[] = { paint::discoPink, paint::discoBlue, paint::discoGold, paint::discoMint };
    const float reach = s.bounds.getWidth() + s.bounds.getHeight();
    for (int i = 0; i < 4; ++i)
    {
        Path rays;
        for (int k = 0; k < 2; ++k) addRay (rays, s.centre, 0.25f * pose.spin + kTurn * (0.125f * (float) i + 0.5f * (float) k), 0.17f, reach);
        g.setColour (lights[i].withAlpha (0.75f * saturate (pose.party)));
        g.fillPath (rays);
    }
    drawPlants (g, s, ambienceOf (pose)); // they stand in front of the wall
}

void drawNightSky (juce::Graphics& g, const StageLayout& s, const MigueloPose& pose)
{
    const float on = saturate (pose.night), h = s.bounds.getHeight();
    auto at = [&] (float x, float y) { return Point (s.bounds.getX() + x * s.bounds.getWidth(), s.bounds.getY() + y * h); };

    Path moon;
    const auto centre = at (0.80f, 0.20f + 0.12f * (1.0f - on));
    const float r = 0.085f * h;
    moon.addCentredArc (centre.x, centre.y, r, r, 0.0f, -0.35f, 0.5f * kTurn + 0.75f, true);
    moon.quadraticTo (centre + Point (0.62f, -0.10f) * r, centre + Point (-0.34f, -0.94f) * r);
    moon.closeSubPath();
    g.setColour (colours::cream.withAlpha (on));
    g.fillPath (moon);

    constexpr Point places[] = { { 0.12f, 0.44f }, { 0.23f, 0.25f }, { 0.36f, 0.09f }, { 0.88f, 0.44f }, { 0.29f, 0.48f }, { 0.70f, 0.09f }, { 0.94f, 0.30f } };
    Path stars;
    for (size_t i = 0; i < std::size (places); ++i)
    {
        const float twinkle = 0.7f + 0.3f * std::sin (pose.spin + 2.4f * (float) i);
        addDoodle (stars, Doodle::Sparkle, AffineTransform::scale ((i % 3 == 0 ? 0.055f : 0.035f) * h * twinkle * on).translated (at (places[i].x, places[i].y)));
    }
    g.fillPath (stars);
}

/** Clouds around his feet when he dreams. */
void drawClouds (juce::Graphics& g, const StageLayout& s, const MigueloPose& pose, bool isNear)
{
    const float h = s.bounds.getHeight(), on = saturate (pose.dream), step = 0.13f * h;
    const float base = s.bounds.getBottom() + ((isNear ? 0.02f : -0.045f) + 0.14f * (1.0f - on)) * h;
    Path clouds;
    for (int i = -1; (float) i * step < s.bounds.getWidth() + step; ++i)
    {
        const float phase = 2.4f * (float) i + (isNear ? 1.7f : 0.0f), r = h * (0.072f + 0.026f * std::sin (3.1f * phase));
        const float x = s.bounds.getX() + (float) i * step + 0.02f * h * std::sin (0.5f * pose.spin + phase);
        clouds.addEllipse (juce::Rectangle<float> (2.9f * r, 2.0f * r).withCentre ({ x, base }));
    }
    clouds.addRectangle (s.bounds.withTop (base));
    g.setColour ((isNear ? paint::cloudNear : paint::cloudFar).withAlpha (on));
    g.fillPath (clouds);
}

/** Two lamps under the ceiling: cones of light that end in a pool on the floor. */
void drawSpotlights (juce::Graphics& g, const StageLayout& s, float x, float swing, float brightness)
{
    const float u = s.unit, w = s.bounds.getWidth(), rx = 215.0f * u, ry = 32.0f * u, y = s.floor + 3.0f * u;
    for (float side : { -1.0f, 1.0f })
    {
        const Point lamp (s.centre.x + side * 0.30f * w, s.bounds.getY() - 4.0f), pool (x - side * swing, y);
        Path beam;
        beam.startNewSubPath (lamp.x - 0.012f * w, lamp.y);
        beam.lineTo (pool.x - rx, pool.y);
        beam.addArc (pool.x - rx, pool.y - ry, 2.0f * rx, 2.0f * ry, 0.75f * kTurn, 0.25f * kTurn);
        beam.lineTo (lamp.x + 0.012f * w, lamp.y);
        beam.closeSubPath();
        g.setColour (paint::light.withAlpha (brightness));
        g.fillPath (beam);
    }
}
} // namespace

//==============================================================================
StageLayout::StageLayout (juce::Rectangle<float> area)
    : bounds (area),
      unit (std::max (0.05f, std::min (0.00117f * area.getHeight(), 0.00165f * area.getWidth()))),
      floor (area.getBottom() - 0.085f * area.getHeight()),
      horizon (area.getBottom() - 0.21f * area.getHeight())
{
    const juce::Point<float> origin (area.getCentreX() - 402.0f * unit, floor - kSheetFloor * unit);
    sheet = { origin.x, origin.y, kSheetSize * unit, kSheetSize * unit };
    centre = origin + juce::Point<float> (425.0f, 330.0f) * unit;
}

void StageBackdrop::draw (juce::Graphics& g, const StageLayout& s, const MigueloPose& pose)
{
    const float scale = g.getInternalContext().getPhysicalPixelScaleFactor();
    const int width = std::max (1, (int) std::ceil (scale * s.bounds.getWidth())), height = std::max (1, (int) std::ceil (scale * s.bounds.getHeight()));
    if (set.getWidth() != width || set.getHeight() != height)
    {
        tint = {};
        set = juce::Image (juce::Image::RGB, width, height, false);
        lit = juce::Image (juce::Image::RGB, width, height, false);
        juce::Graphics canvas (set);
        canvas.addTransform (AffineTransform::scale (scale));
        drawWall (canvas, s);
        drawFloor (canvas, s);
        drawPlants (canvas, s, {});
    }
    const auto light = ambienceOf (pose);
    if (! light.isTransparent() && light != tint)
    {
        juce::Graphics canvas (lit);
        canvas.drawImageAt (set, 0, 0);
        canvas.fillAll (light);
        tint = light;
    }
    g.drawImageTransformed (light.isTransparent() ? set : lit, AffineTransform::scale (1.0f / scale));
}

void drawStageLights (juce::Graphics& g, const StageLayout& s, const MigueloPose& pose, float level)
{
    if (pose.party > 0.01f) drawPartyLights (g, s, pose);
    if (pose.night > 0.01f) drawNightSky (g, s, pose);

    const float u = s.unit, x = s.sheet.getX() + (395.0f + pose.x) * u;
    drawSpotlights (g, s, x, 0.10f * s.bounds.getHeight() * std::sin (0.5f * pose.spin) * level, (0.06f + 0.14f * level) * (1.0f - 0.7f * saturate (pose.night)));

    // His shadow shrinks when he leaves the floor
    const float up = std::max (0.0f, pose.leftLeg.footUp + pose.rightLeg.footUp), size = 1.0f / (1.0f + 0.008f * up);
    g.setColour (colours::ink.withAlpha (0.30f * size));
    g.fillEllipse (juce::Rectangle<float> (205.0f * u * size, 22.0f * u * size).withCentre ({ x, s.floor + 2.0f * u }));
    if (pose.dream > 0.01f)
        for (bool isNear : { false, true }) drawClouds (g, s, pose, isNear);
}

void drawSoundString (juce::Graphics& g, const StageLayout& s, const float* wave, int numPoints, float level)
{
    constexpr int n = 180, blur = 7;
    float peak = 1.0e-4f;
    for (int i = 0; i < numPoints; ++i) peak = std::max (peak, std::fabs (wave[i]));

    // Fixed at both ends: it swings when there is sound and hangs loosely when there is none
    const float h = s.bounds.getHeight(), tight = smooth (0.0f, 0.25f, level), swing = 0.17f * h * level / peak;
    const float y = s.centre.y + 75.0f * s.unit;
    std::array<Point, n> line;
    std::array<float, n> core, glow;
    for (int i = 0; i < n; ++i)
    {
        const float t = (float) i / (float) (n - 1), middle = 4.0f * t * (1.0f - t);
        const int around = juce::roundToInt (t * (float) (numPoints - 1));
        float value = 0.0f, weights = 0.0f;
        for (int k = std::max (0, around - blur); k <= std::min (numPoints - 1, around + blur); ++k)
        {
            const float weight = (float) (blur + 1 - std::abs (k - around));
            value += weight * wave[k];
            weights += weight;
        }
        line[(size_t) i] = { mix (s.bounds.getX(), s.bounds.getRight(), t),
                             y - swing * value / weights * std::sqrt (middle) + 0.05f * h * middle * (1.0f - tight) };
        core[(size_t) i] = h * mix (0.0026f, 0.0044f, tight);
        glow[(size_t) i] = 3.6f * core[(size_t) i];
    }
    Path thin, wide;
    addRibbon (wide, line.data(), glow.data(), n, false, false);
    addRibbon (thin, line.data(), core.data(), n, false, false);
    g.setColour (paint::light.withAlpha (0.30f * tight));
    g.fillPath (wide);
    g.setColour (colours::cream.withAlpha (mix (0.35f, 0.95f, tight)));
    g.fillPath (thin);
}

} // namespace miguelo
