// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt

#include "MigueloPainter.h"
#include "BodyWarp.h"
#include "gui/Theme.h"

namespace miguelo
{
namespace
{
using namespace shapes;
using juce::AffineTransform;
using juce::Colour;
using juce::Path;

constexpr float kHalfTurn = juce::MathConstants<float>::pi;

namespace paint
{
const Colour ink        { colours::ink };
const Colour eye        { 0xff343338 };
const Colour lid        { 0xfff9c93a };
const Colour glint      { 0xffffffff };
const Colour tongue     { colours::tongue };
const Colour tongueLine { 0xffc9525a };
const Colour cheeks     { 0xffff7f5a };
const Colour rage       { 0xffe8402a };
const Colour fright     { 0xffeaf6ff };
const Colour sweat      { 0xff8fdcf5 };
const Colour coral      { 0xffe4503f };
const Colour cream      { colours::cream };
const Colour night      { 0xff1d2560 };
} // namespace paint

//==============================================================================
// The original drawing, traced with cubic curves: a start point, then three points per curve

/** The silhouette, clockwise from the right corner of the stem's cap. */
constexpr Point kBody[] =
{
    { 339.5f, 55.0f },
    { 349.0f, 72.4f },  { 357.6f, 91.7f },  { 370.0f, 107.5f },
    { 382.7f, 121.9f }, { 392.6f, 126.4f }, { 410.0f, 133.5f },
    { 435.9f, 144.3f }, { 452.2f, 148.7f }, { 472.0f, 170.5f },  // 9: shaded side starts
    { 513.4f, 213.2f }, { 533.0f, 276.6f }, { 531.5f, 335.0f },
    { 530.3f, 395.0f }, { 515.0f, 463.0f }, { 489.0f, 507.0f },
    { 460.1f, 554.5f }, { 420.1f, 605.0f }, { 368.0f, 628.0f },
    { 346.0f, 637.7f }, { 315.0f, 648.0f }, { 290.0f, 646.5f },
    { 285.6f, 646.2f }, { 278.5f, 645.5f }, { 271.6f, 644.2f },  // 24: shaded side ends
    { 265.9f, 643.2f }, { 260.3f, 641.8f }, { 256.5f, 640.0f },  // 27: tip starts
    { 246.0f, 640.0f }, { 230.0f, 634.0f }, { 231.0f, 612.0f },  // 30: tip ends
    { 231.2f, 609.4f }, { 232.6f, 605.0f }, { 234.2f, 599.8f },  // 33: lit side starts
    { 244.1f, 567.3f }, { 257.1f, 547.2f }, { 270.9f, 528.3f },
    { 289.9f, 502.2f }, { 310.5f, 478.3f }, { 326.5f, 427.5f },
    { 349.0f, 360.0f }, { 353.0f, 278.0f }, { 354.5f, 200.0f },
    { 353.7f, 182.6f }, { 352.8f, 166.1f }, { 345.7f, 150.0f },  // 45: lit side ends
    { 334.3f, 117.7f }, { 307.4f, 84.6f },  { 281.0f, 63.0f },   // 48: cap starts
    { 284.0f, 53.5f },  { 297.0f, 41.0f },  { 314.0f, 39.5f },
    { 320.0f, 38.7f },  { 325.0f, 38.3f },  { 328.5f, 39.5f },
    { 333.5f, 41.0f },  { 337.0f, 49.0f },  { 339.5f, 55.0f }
};
constexpr int kNumBody = (int) std::size (kBody);
constexpr int kShadeFrom = 9, kShadeTo = 24, kTipFrom = 27, kTipTo = 30, kLightFrom = 33, kLightTo = 45, kCapFrom = 48;

/** Inner edges that lead back from the end of those parts to their start. */
constexpr Point kShadeEdge[] = { kBody[kShadeTo],
                                 { 283.0f, 632.0f }, { 294.0f, 625.0f }, { 308.0f, 620.5f },
                                 { 353.0f, 603.0f }, { 393.0f, 571.0f }, { 418.0f, 543.0f },
                                 { 442.0f, 516.0f }, { 465.0f, 478.0f }, { 478.2f, 440.0f },
                                 { 492.5f, 397.0f }, { 502.9f, 345.3f }, { 503.0f, 300.0f },
                                 { 500.5f, 248.5f }, { 490.0f, 206.0f }, kBody[kShadeFrom] };
constexpr Point kLightEdge[] = { kBody[kLightTo],
                                 { 359.0f, 178.0f }, { 363.4f, 234.9f }, { 363.5f, 270.0f },
                                 { 364.3f, 334.3f }, { 354.3f, 399.6f }, { 331.9f, 460.0f },
                                 { 312.3f, 510.6f }, { 278.0f, 566.0f }, kBody[kLightFrom] };
constexpr Point kTipEdge[]   = { kBody[kTipTo], { 240.0f, 614.0f }, { 250.0f, 627.0f }, kBody[kTipFrom] };
constexpr Point kCapEdge[]   = { kBody[kNumBody - 1],
                                 { 335.0f, 60.5f },  { 331.5f, 64.0f },  { 328.0f, 68.0f },
                                 { 320.0f, 65.5f },  { 304.0f, 63.5f },  { 290.0f, 68.5f },
                                 { 287.0f, 66.5f },  { 284.0f, 64.5f },  kBody[kCapFrom] };
constexpr Point kCapGleam[]  = { { 287.0f, 56.5f },
                                 { 298.0f, 47.5f },  { 309.0f, 43.0f },  { 325.0f, 41.0f },
                                 { 325.5f, 40.8f },  { 325.5f, 39.9f },  { 324.5f, 39.9f },
                                 { 306.0f, 40.5f },  { 293.0f, 47.0f },  { 287.0f, 56.5f } };

/** Creases of the peel: a curve and its width at the start, in the middle and at the end. */
struct Crease { Point curve[4]; float start, middle, end; };
constexpr Crease kCreases[] =
{
    { { { 281.9f, 62.8f },  { 307.8f, 84.3f },  { 334.7f, 117.6f }, { 346.1f, 151.0f } }, 2.6f, 2.0f, 0.2f },
    { { { 328.0f, 66.5f },  { 338.5f, 87.5f },  { 351.0f, 110.0f }, { 360.5f, 133.5f } }, 2.2f, 2.6f, 0.2f },
    { { { 480.0f, 187.0f }, { 492.0f, 212.0f }, { 501.0f, 250.0f }, { 503.5f, 298.0f } }, 0.2f, 1.9f, 0.2f },
    { { { 386.5f, 486.0f }, { 362.0f, 534.0f }, { 325.0f, 572.0f }, { 271.0f, 611.0f } }, 0.2f, 3.7f, 0.2f },
    { { { 418.0f, 543.0f }, { 393.0f, 571.0f }, { 353.0f, 603.0f }, { 308.0f, 620.5f } }, 0.2f, 3.1f, 0.2f },
    { { { 471.0f, 461.0f }, { 468.0f, 469.0f }, { 464.0f, 478.0f }, { 459.0f, 487.0f } }, 0.2f, 1.9f, 0.2f },
    { { { 452.5f, 497.0f }, { 445.0f, 509.0f }, { 437.0f, 521.0f }, { 425.5f, 536.0f } }, 0.2f, 2.3f, 0.2f }
};

/** Shoe around its ankle, toes to the left. */
constexpr Point kShoe[] = { { 4.6f, 7.2f },
                            { 4.5f, 5.0f },    { 4.3f, 2.2f },     { 3.7f, 0.0f },
                            { 2.8f, -5.0f },   { 0.0f, -9.8f },    { -4.0f, -10.6f },
                            { -9.0f, -12.4f }, { -14.0f, -12.8f }, { -20.0f, -12.8f },
                            { -36.0f, -12.8f }, { -48.2f, -6.5f }, { -48.2f, 4.5f },
                            { -48.2f, 11.0f }, { -42.0f, 15.2f },  { -31.0f, 15.2f },
                            { -18.0f, 15.2f }, { -5.0f, 12.0f },   { 4.6f, 7.2f } };

constexpr Point kLeftShoulder { 339.5f, 390.5f }, kRightShoulder { 509.0f, 401.0f };
constexpr Point kLeftHip { 357.0f, 612.0f }, kRightHip { 421.0f, 572.0f };
constexpr Point kLeftAnkle { 366.5f, 681.0f }, kRightAnkle { 429.5f, 690.0f };
constexpr Point kLeftEye { 389.0f, 320.7f }, kRightEye { 473.0f, 320.7f };
constexpr Point kLeftBrow { 388.0f, 287.2f }, kRightBrow { 474.5f, 287.2f };
constexpr Point kMouth { 430.5f, 353.8f };

//==============================================================================
/** Continues a path along cubic curves; points[0] is where it already is. */
void addCurves (Path& path, const Point* points, size_t numPoints)
{
    for (size_t i = 1; i + 2 < numPoints; i += 3) path.cubicTo (points[i], points[i + 1], points[i + 2]);
}
template <size_t n>
Path closedCurve (const std::array<Point, n>& points)
{
    Path path;
    path.startNewSubPath (points[0]);
    addCurves (path, points.data(), n);
    path.closeSubPath();
    return path;
}

/** Paints one Miguelo. Everything is computed on the sheet of the original drawing and scaled while filling. */
class Portrait
{
public:
    Portrait (juce::Graphics& graphics, juce::Rectangle<float> area, const MigueloPose& p)
        : g (graphics), pose (p), warp (p),
          toScreen (AffineTransform::scale (area.getWidth() / kSheetSize).translated (area.getPosition())),
          bold (std::clamp (0.45f * kSheetSize / area.getWidth(), 1.0f, 1.45f))
    {
    }

    void draw()
    {
        drawDizzyStars (false);
        drawLegs();
        drawBody();
        drawCheeks();
        drawEyes();
        drawBrowsAndNose();
        drawMouth();
        drawSunglasses();
        drawWorries();
        drawNightcap();
        drawMicrophone();
        drawArms();
        drawSnoreBubble();
        drawDizzyStars (true);
        drawJuggling();
    }

private:
    void fill (const Path& path, Colour colour)                                { fill (path, {}, colour); }
    void fill (const Path& path, const AffineTransform& place, Colour colour)
    {
        g.setColour (inTheDark (colour));
        g.fillPath (path, place.followedBy (toScreen));
    }
    Colour inTheDark (Colour colour) const
    {
        return colour.interpolatedWith (paint::night.withAlpha (colour.getAlpha()), 0.12f * saturate (pose.night));
    }

    //==== Skin
    /** Deforms a curve. The handles follow the skin around their point, so that smooth joints stay smooth. */
    template <size_t n>
    std::array<Point, n> bend (const Point (&curve)[n]) const
    {
        std::array<Point, n> bent;
        for (size_t i = 0; i < n; i += 3)
        {
            const auto skin = warp.around (curve[i]);
            for (size_t k = i == 0 ? 0 : i - 1; k <= std::min (i + 1, n - 1); ++k) bent[k] = (curve[k] - curve[i]).transformedBy (skin);
        }
        return bent;
    }

    void drawBody()
    {
        const auto body = bend (kBody);
        /** A stretch of the silhouette, closed along an inner edge. */
        auto part = [&] (int from, int to, const auto& edge)
        {
            const auto inner = bend (edge);
            Path path;
            path.startNewSubPath (body[(size_t) from]);
            addCurves (path, body.data() + from, (size_t) (to - from + 1));
            addCurves (path, inner.data(), inner.size());
            path.closeSubPath();
            return path;
        };

        // It ends inside the cap and the tip, or else a yellow fringe would shine through around them
        Path skin;
        skin.startNewSubPath (body[0]);
        addCurves (skin, body.data(), (size_t) (kTipFrom + 1));
        skin.lineTo (body[(size_t) kTipTo]);
        addCurves (skin, body.data() + kTipTo, (size_t) (kCapFrom - kTipTo + 1));
        skin.closeSubPath();
        fill (skin, colours::banana);
        fill (part (kLightFrom, kLightTo, kLightEdge), colours::bananaLight);
        fill (part (kShadeFrom, kShadeTo, kShadeEdge), colours::bananaShade);
        if (std::fabs (pose.fever) > 0.02f) drawFever (skin);

        Path creases;
        for (const auto& crease : kCreases) addCrease (creases, crease);
        fill (creases, paint::ink);
        fill (part (kCapFrom, kNumBody - 1, kCapEdge), paint::ink);
        fill (part (kTipFrom, kTipTo, kTipEdge), paint::ink);
        fill (closedCurve (bend (kCapGleam)), paint::glint);
    }

    /** Rage rises from the belly to the stem, and so does the blood when it leaves his face. */
    void drawFever (const Path& skin)
    {
        const auto colour = (pose.fever > 0.0f ? paint::rage : paint::fright).withAlpha (0.8f * saturate (std::fabs (pose.fever)));
        g.setGradientFill ({ colour, warp ({ 400.0f, 90.0f }).transformedBy (toScreen),
                             colour.withAlpha (0.0f), warp ({ 420.0f, 450.0f }).transformedBy (toScreen), false });
        g.fillPath (skin, toScreen);
    }

    void addCrease (Path& path, const Crease& crease) const
    {
        constexpr int n = 11;
        std::array<Point, n> line;
        std::array<float, n> halfWidth;
        for (int i = 0; i < n; ++i)
        {
            const float t = (float) i / (float) (n - 1), bow = 4.0f * t * (1.0f - t);
            line[(size_t) i] = warp (cubicAt (crease.curve, t));
            halfWidth[(size_t) i] = 0.5f * bold * mix (mix (crease.start, crease.end, t), crease.middle, bow);
        }
        addRibbon (path, line.data(), halfWidth.data(), n, false, false);
    }

    //==== Legs: rubber tubes whose knees give way when the hips come closer to the floor
    void drawLegs()
    {
        Path legs;
        addLeg (legs, kLeftHip, kLeftAnkle, pose.leftLeg, 70.5f);
        addLeg (legs, kRightHip, kRightAnkle, pose.rightLeg, 118.6f);
        fill (legs, paint::ink);
    }

    void addLeg (Path& path, Point hipOnBody, Point ankleOnFloor, const MigueloPose::Leg& leg, float length) const
    {
        const auto hip = warp (hipOnBody), ankle = ankleOnFloor + Point (leg.footX, -leg.footUp);
        addTube (path, hip, jointBetween (hip, ankle, length, leg.knee), ankle, 3.4f * bold, 3.4f * bold);

        const auto place = AffineTransform::rotation (leg.turn).translated (ankle);
        std::array<Point, std::size (kShoe)> shoe;
        std::transform (std::begin (kShoe), std::end (kShoe), shoe.begin(), [&] (Point p) { return p.transformedBy (place); });
        path.addPath (closedCurve (shoe));
    }

    /** Elbow or knee of a limb with the given length; it stretches like rubber when its ends are further apart. */
    static Point jointBetween (Point from, Point to, float length, float side)
    {
        const auto along = to - from;
        const float distance = std::max (1.0f, std::hypot (along.x, along.y));
        const float slack = 0.5f * std::sqrt (std::max (0.0f, length * length - distance * distance));
        return (from + to) * 0.5f + Point (along.y, -along.x) * (slack * std::clamp (side, -1.0f, 1.0f) / distance);
    }

    static void addTube (Path& path, Point from, Point joint, Point to, float startWidth, float endWidth)
    {
        constexpr int n = 14;
        std::array<Point, n> line;
        std::array<float, n> width;
        const auto bendStart = mix (from, joint, 0.72f), bendEnd = mix (joint, to, 0.28f);
        line.front() = from;
        line.back() = to;
        for (int i = 1; i < n - 1; ++i)
        {
            const float t = (float) (i - 1) / (float) (n - 3);
            line[(size_t) i] = mix (mix (bendStart, joint, t), mix (joint, bendEnd, t), t);
        }
        for (int i = 0; i < n; ++i) width[(size_t) i] = mix (startWidth, endWidth, (float) i / (float) (n - 1));
        addRibbon (path, line.data(), width.data(), n, true, true);
    }

    //==== Arms
    void drawArms()
    {
        Path arms;
        addArm (arms, kLeftShoulder, pose.leftArm);
        addArm (arms, kRightShoulder, pose.rightArm);
        fill (arms, paint::ink);
    }

    void addArm (Path& path, Point shoulderOnBody, const MigueloPose::Arm& arm) const
    {
        const auto shoulder = warp (shoulderOnBody), wrist = warp ({ arm.handX, arm.handY });
        const auto elbow = jointBetween (shoulder, wrist, 91.0f, arm.elbow);
        const float width = 2.5f * bold;
        addTube (path, shoulder, elbow, wrist, 1.2f * width, width);
        addHand (path, wrist, std::atan2 (wrist.y - elbow.y, wrist.x - elbow.x) + arm.wrist, arm.size * (0.6f + 0.4f * bold), width, arm);
    }

    static void addHand (Path& path, Point wrist, float direction, float s, float armWidth, const MigueloPose::Arm& arm)
    {
        // Fingers point along x, the thumb is on the y > 0 side
        struct Finger { Point base, tip; float stretched; };
        const Finger fingers[] = { { { 13.0f, -3.2f }, { 25.7f, -9.9f }, arm.pinky }, { { 14.0f, 2.2f }, { 30.9f, 0.3f }, arm.middle },
                                   { { 14.0f, 5.0f }, { 28.9f, 12.2f }, arm.index },  { { 10.0f, 5.5f }, { 14.2f, 17.1f }, arm.thumb } };
        const float palmSide = std::clamp (arm.palm, -1.0f, 1.0f);
        const auto place = AffineTransform::scale (s, s * palmSide).rotated (direction).translated (wrist);
        auto spread = [&arm] (Point p) { return Point (p.x, mix (2.5f, p.y, mix (1.0f, arm.spread, saturate (0.1f * p.x)))); }; // not the wrist

        constexpr Point knuckles { 11.0f, 1.5f };
        float folded = 0.0f;
        for (const auto& finger : fingers) folded += 0.25f * (1.0f - saturate (finger.stretched));
        const float fist = smooth (0.0f, 0.45f, folded);

        // The palm: hollow towards the thumb, straight towards the little finger, gone in a fist
        const Point heel { -1.0f, armWidth / s }, hollow { 5.5f, 3.4f }, thumbSide { 8.8f, 11.4f };
        std::array<Point, 11> palm { { {}, {}, {}, {}, {}, thumbSide, { 14.0f, 10.0f }, { 19.0f, 7.0f }, { 18.6f, -1.0f }, { 17.0f, -8.6f }, { heel.x, -heel.y } } };
        for (int i = 0; i < 5; ++i)
        {
            const float t = 0.2f * (float) i;
            palm[(size_t) i] = mix (mix (heel, hollow, t), mix (hollow, thumbSide, t), t);
        }
        if (palmSide < 0.0f) std::reverse (palm.begin(), palm.end());
        for (size_t i = 0; i < palm.size(); ++i)
        {
            const auto p = mix (spread (palm[i]), knuckles, 0.03f * fist * std::max (0.0f, palm[i].x - 8.0f)).transformedBy (place);
            i == 0 ? path.startNewSubPath (p) : path.lineTo (p);
        }
        path.closeSubPath();
        const Point edge[] = { wrist, Point (14.0f, 2.5f).transformedBy (place) }; // all there is to see of the palm while the hand turns over
        const float thickness[] = { armWidth, 3.4f * s };
        addRibbon (path, edge, thickness, 2, true, true);

        for (const auto& finger : fingers)
        {
            const auto base = spread (finger.base), tip = mix (base, spread (finger.tip), mix (0.34f, 1.0f, saturate (finger.stretched)));
            const Point line[] = { base.transformedBy (place), tip.transformedBy (place) };
            const float width[] = { 3.4f * s, 2.7f * s };
            addRibbon (path, line, width, 2, true, true);
        }
        const float radius = 8.8f * s * fist;
        if (radius > 0.5f) addOval (path, knuckles.transformedBy (place), radius, radius);
    }

    //==== Face
    void drawCheeks()
    {
        if (pose.blush <= 0.01f) return;
        Path cheeks;
        for (float x : { 370.0f, 491.0f })
        {
            const auto place = warp.onFace ({ x, 349.0f });
            Path cheek;
            addOval (cheek, {}, 13.0f, 8.5f);
            cheeks.addPath (cheek, place);
        }
        fill (cheeks, paint::cheeks.withAlpha (0.55f * saturate (pose.blush)));
    }

    /** The visible part of an eye between its lids, on a unit disc. */
    struct Lids
    {
        Lids (const MigueloPose::Eye& eye, float curve, float innerSide)
            : shut (saturate (eye.lid)),
              upper { mix (-1.06f, kMeet, shut), 0.62f * eye.lidTilt * innerSide * (1.0f - 0.7f * shut), mix (-0.08f, -0.55f * curve, shut * shut) },
              lower { mix (mix (1.06f, 0.10f, saturate (eye.lowerLid)), kMeet, smooth (0.55f, 1.0f, shut)), upper.slope * shut * shut,
                      mix (-0.42f * saturate (eye.lowerLid), upper.bow, shut * shut) }
        {
        }

        float top (float x) const    { return std::clamp (upper.at (x), -edge (x), edge (x)); }
        float bottom (float x) const { return std::clamp (lower.at (x), top (x), edge (x)); }

        /** How visible the rim of a lid is: hardly, where it only follows the edge of the eye. */
        float upperRim (float x) const { return mix (0.2f, 1.0f, smooth (0.0f, 0.16f, top (x) + edge (x))); }
        float lowerRim (float x) const { return mix (0.2f, 1.0f, smooth (0.0f, 0.16f, edge (x) - bottom (x))); }

        const float shut;

    private:
        struct Line
        {
            float height, slope, bow;
            float at (float x) const { return height + slope * x + bow * (1.0f - x * x); }
        };
        static constexpr float kMeet = 0.22f; // where shut lids touch
        static float edge (float x) { return std::sqrt (std::max (0.0f, 1.0f - x * x)); }

        const Line upper, lower;
    };

    void drawEyes()
    {
        drawEye (pose.leftEye, kLeftEye, 1.0f);
        drawEye (pose.rightEye, kRightEye, -1.0f);
    }

    void drawEye (const MigueloPose::Eye& eye, Point centre, float innerSide)
    {
        constexpr int n = 33;
        const auto place = AffineTransform::scale (21.0f * eye.size, 22.3f * eye.size).followedBy (warp.onFace (centre));
        const float squeeze = saturate (pose.squeeze);
        auto shutBySqueeze = eye;
        shutBySqueeze.lid = std::max (eye.lid, squeeze);
        const Lids lids (shutBySqueeze, pose.lidCurve, innerSide);
        auto columnOf = [] (int i) { return -std::cos (kHalfTurn * (float) i / (float) (n - 1)); };

        if (shutBySqueeze.lid > 0.02f || eye.lowerLid > 0.02f)
        {
            Path skin;
            addOval (skin, {}, 1.0f, 1.0f);
            fill (skin, place, paint::lid.withAlpha (1.0f - 0.65f * smooth (0.8f, 1.0f, lids.shut)));
        }

        /** Whatever lies between two curves, cut off by the lids. */
        auto cutByLids = [&] (float from, float to, auto&& top, auto&& bottom)
        {
            Path path;
            for (int i = 0; i < 2 * n; ++i)
            {
                const bool isLower = i < n;
                const float x = mix (from, to, 0.5f + 0.5f * columnOf (isLower ? i : 2 * n - 1 - i));
                const float upperEdge = std::max (lids.top (x), top (x)), lowerEdge = std::min (lids.bottom (x), bottom (x));
                const Point p (x, isLower ? std::max (upperEdge, lowerEdge) : upperEdge);
                i == 0 ? path.startNewSubPath (p) : path.lineTo (p);
            }
            path.closeSubPath();
            return path;
        };
        fill (cutByLids (-1.0f, 1.0f, [] (float) { return -2.0f; }, [] (float) { return 2.0f; }), place, paint::eye);

        const float pupil = pose.pupil * (1.0f - saturate (pose.starEyes)) * (1.0f - saturate (pose.spiralEyes));
        if (pupil > 0.02f)
        {
            const float rx = 0.54f * pupil, ry = 0.565f * pupil, room = std::max (0.0f, 0.94f - std::max (rx, ry));
            Point at (0.10f + 0.42f * pose.gazeX, -0.19f + 0.42f * pose.gazeY);
            const float reach = std::hypot (at.x, at.y);
            if (reach > room) at *= room / reach;
            auto half = [=] (float x) { const float u = (x - at.x) / rx; return ry * std::sqrt (std::max (0.0f, 1.0f - u * u)); };
            fill (cutByLids (at.x - rx, at.x + rx, [&] (float x) { return at.y - half (x); }, [&] (float x) { return at.y + half (x); }),
                  place, paint::glint);
        }

        const float openness = (1.0f - lids.shut) * (1.0f - squeeze);
        if (pose.starEyes > 0.02f)
        {
            Path star;
            addDoodle (star, Doodle::Star, placed ({ 0.0f, 0.04f }, 1.75f * saturate (pose.starEyes) * openness, 0.12f * std::sin (pose.spin)));
            fill (star, place, juce::Colour (0xfffff0a0));
        }
        if (pose.spiralEyes > 0.02f) drawSpiral (place, saturate (pose.spiralEyes) * openness, innerSide);

        drawLidLine (lids, place, eye, squeeze);
        if (squeeze > 0.02f)
        {
            const Point chevron[] = { Point (-0.85f * innerSide, -0.62f * squeeze).transformedBy (place),
                                      Point (0.70f * innerSide, 0.06f).transformedBy (place),
                                      Point (-0.85f * innerSide, 0.74f * squeeze).transformedBy (place) };
            const float w = 2.8f * bold * squeeze, width[] = { w, w };
            Path path;
            addRibbon (path, chevron, width, 2, true, true);
            addRibbon (path, chevron + 1, width, 2, true, true);
            fill (path, paint::ink);
        }
    }

    void drawSpiral (const AffineTransform& place, float amount, float direction)
    {
        constexpr int n = 40;
        std::array<Point, n> line;
        std::array<float, n> width;
        for (int i = 0; i < n; ++i)
        {
            const float t = (float) i / (float) (n - 1), angle = direction * (t * 14.0f - 2.0f * pose.spin), radius = 0.84f * t * amount;
            line[(size_t) i] = Point (radius * std::cos (angle), radius * std::sin (angle)).transformedBy (place);
            width[(size_t) i] = mix (1.3f, 2.1f, t) * amount;
        }
        Path path;
        addRibbon (path, line.data(), width.data(), n, true, true);
        fill (path, paint::glint);
    }

    void drawLidLine (const Lids& lids, const AffineTransform& place, const MigueloPose::Eye& eye, float squeeze)
    {
        constexpr int n = 21;
        std::array<Point, n> upper, lower;
        std::array<float, n> upperWidth, lowerWidth;
        const float weight = 2.5f * bold * (1.0f - squeeze);
        for (int i = 0; i < n; ++i)
        {
            const float x = -0.97f * std::cos (kHalfTurn * (float) i / (float) (n - 1));
            upper[(size_t) i] = Point (x, lids.top (x)).transformedBy (place);
            lower[(size_t) i] = Point (x, lids.bottom (x)).transformedBy (place);
            upperWidth[(size_t) i] = weight * smooth (0.0f, 0.25f, lids.shut) * lids.upperRim (x);
            lowerWidth[(size_t) i] = weight * 0.7f * smooth (0.0f, 0.3f, eye.lowerLid) * lids.lowerRim (x);
        }
        Path path;
        if (lids.shut > 0.02f && squeeze < 1.0f) addRibbon (path, upper.data(), upperWidth.data(), n, true, true);
        if (eye.lowerLid > 0.02f && squeeze < 1.0f) addRibbon (path, lower.data(), lowerWidth.data(), n, true, true);
        if (! path.isEmpty()) fill (path, paint::ink);
    }

    void drawBrowsAndNose()
    {
        Path path;
        addBrow (path, pose.leftBrow, kLeftBrow, 1.0f);
        addBrow (path, pose.rightBrow, kRightBrow, -1.0f);
        for (float x : { 424.8f, 434.0f })
        {
            Path nostril;
            addOval (nostril, {}, 3.0f, 1.3f);
            path.addPath (nostril, warp.onFace ({ x, 340.6f }));
        }
        fill (path, paint::ink);
    }

    void addBrow (Path& path, const MigueloPose::Brow& brow, Point centre, float innerSide) const
    {
        constexpr int n = 13;
        const auto place = AffineTransform::rotation (brow.tilt * innerSide).followedBy (warp.onFace (centre.translated (0.0f, -brow.raise)));
        std::array<Point, n> line;
        std::array<float, n> width;
        for (int i = 0; i < n; ++i)
        {
            const float t = (float) i / (float) (n - 1); // from the thin outer end to the thick inner one
            const Point p (mix (-20.0f, 16.5f, t) * innerSide, mix (5.6f, -0.6f, t) - brow.arch * 3.9f * 4.0f * t * (1.0f - t));
            line[(size_t) i] = p.transformedBy (place);
            width[(size_t) i] = bold * mix (0.9f, 3.3f, std::pow (t, 0.4f));
        }
        addRibbon (path, line.data(), width.data(), n, true, true);
    }

    //==== Mouth: the space between two curves, from corner to corner
    struct Lips
    {
        explicit Lips (const MigueloPose& p)
            : halfWidth (std::max (4.0f, 37.7f * p.mouthWidth)), depth (33.0f * std::max (0.0f, p.mouthOpen)),
              round (saturate (p.mouthRound)), smile (p.smile * 13.0f), skew (p.skew * 8.0f), ripple (p.mouthWave * 5.0f),
              ripplePhase (p.spin)
        {
        }

        float middle (float x) const
        {
            const float s = x / halfWidth;
            return smile * (0.35f - s * s) - skew * s + ripple * std::sin (s * 9.0f + ripplePhase);
        }
        float top (float x) const    { return middle (x) + depth * round * (0.30f - 0.5f * ellipse (x)); }
        float bottom (float x) const
        {
            const float e = ellipse (x), s = x / halfWidth, drop = mix (mix (1.0f - s * s, e, 0.68f), e, round);
            return middle (x) + depth * (round * 0.30f + (1.0f - 0.5f * round) * drop);
        }

        float halfWidth, depth, round;

    private:
        float ellipse (float x) const { const float s = x / halfWidth; return std::sqrt (std::max (0.0f, 1.0f - s * s)); }
        float smile, skew, ripple, ripplePhase;
    };

    /** Fills between two curves over a range of x; nothing where they cross. */
    template <typename Top, typename Bottom>
    static Path between (float from, float to, Top&& top, Bottom&& bottom)
    {
        constexpr int n = 37;
        Path path;
        for (int i = 0; i < 2 * n; ++i)
        {
            const bool isLower = i < n;
            const int column = isLower ? i : 2 * n - 1 - i;
            const float x = mix (from, to, 0.5f - 0.5f * std::cos (kHalfTurn * (float) column / (float) (n - 1)));
            const Point p (x, isLower ? std::max (top (x), bottom (x)) : top (x));
            i == 0 ? path.startNewSubPath (p) : path.lineTo (p);
        }
        path.closeSubPath();
        return path;
    }

    void drawMouth()
    {
        const Lips lips (pose);
        const auto place = warp.onFace (kMouth.translated (pose.mouthX, pose.mouthY));
        auto top = [&] (float x) { return lips.top (x); };
        auto bottom = [&] (float x) { return lips.bottom (x); };
        const float w = lips.halfWidth, inside = std::max (0.0f, lips.depth - 3.0f);

        constexpr int n = 41;
        std::array<Point, n> lower, upper;
        for (int i = 0; i < n; ++i)
        {
            const float x = -w * std::cos (kHalfTurn * (float) i / (float) (n - 1));
            lower[(size_t) i] = { x, lips.bottom (x) };
            upper[(size_t) i] = { x, lips.top (x) };
        }
        Path hole;
        addSwollen (hole, lower.data(), upper.data(), n, 2.4f * bold);
        fill (hole, place, paint::ink);
        if (inside <= 0.0f) return;

        const float clench = saturate (pose.clench), tongueSize = pose.tongue * (1.0f - clench);
        if (tongueSize > 0.02f)
        {
            // Two soft bumps that rest on the lower lip
            const float size = 0.37f * w, apart = 0.31f * w, height = std::min (inside, 9.8f * tongueSize * std::sqrt (std::max (0.2f, pose.mouthOpen)));
            const float base = lips.bottom (0.0f) - 0.9f * height;
            auto bump = [=] (float x) { const float u = (std::fabs (x) - apart) / size; return base - height * std::sqrt (std::max (0.0f, 1.0f - u * u)); };
            fill (between (-apart - size, apart + size, bump, [&] (float x) { return lips.bottom (x) + 0.6f; }), place, paint::tongue);
        }

        const float biteWidth = mix (0.70f, 0.93f, clench) * w;
        const float bite = mix (std::min (8.0f * pose.teeth * mix (0.7f, 1.0f, std::min (1.6f, pose.mouthOpen)), inside), 0.5f * inside, clench);
        if (bite > 0.4f)
        {
            auto row = [=] (float x) { const float u = x / biteWidth; return std::pow (std::max (0.0f, 1.0f - u * u), mix (0.5f, 0.2f, clench)); };
            fill (between (-biteWidth, biteWidth, top, [&] (float x) { return std::min (lips.top (x) + bite * row (x), lips.bottom (x)); }), place, paint::glint);
            if (clench > 0.05f)
            {
                fill (between (-biteWidth, biteWidth, [&] (float x) { return std::max (lips.bottom (x) - clench * (bite - 1.8f) * row (x), lips.top (x)); }, bottom), place, paint::glint);
                Path gaps;
                for (float s : { -0.62f, -0.31f, 0.0f, 0.31f, 0.62f })
                {
                    const Point line[] = { { s * w, lips.top (s * w) }, { s * w, lips.bottom (s * w) } };
                    const float width[] = { 0.9f * clench, 0.9f * clench };
                    addRibbon (gaps, line, width, 2, false, false);
                }
                fill (gaps, place, paint::ink);
            }
        }
        if (pose.tongueOut > 0.02f) drawTongueOut (lips, place);
    }

    void drawTongueOut (const Lips& lips, const AffineTransform& place)
    {
        constexpr int n = 9;
        const float out = saturate (pose.tongueOut), length = 40.0f * out, from = lips.bottom (0.0f) - std::min (8.0f, 0.4f * lips.depth);
        std::array<Point, n> line;
        std::array<float, n> width, groove;
        for (int i = 0; i < n; ++i)
        {
            const float t = (float) i / (float) (n - 1);
            line[(size_t) i] = { 3.0f * std::sin (pose.spin * 2.0f + 2.0f * t) * t * out, from + length * t };
            width[(size_t) i] = mix (11.0f, 13.5f, t) * std::sqrt (out);
            groove[(size_t) i] = 1.3f * smooth (0.0f, 0.3f, 1.0f - t) * out;
        }
        Path tongue, middle;
        addRibbon (tongue, line.data(), width.data(), n, false, true);
        addRibbon (middle, line.data(), groove.data(), n, false, true);
        fill (tongue, place, paint::tongue);
        fill (middle, place, paint::tongueLine);
    }

    //==== Props
    static AffineTransform placed (Point at, float size, float angle = 0.0f)
    {
        return AffineTransform::scale (size).rotated (angle).translated (at);
    }

    void drawSunglasses()
    {
        const float on = pose.sunglasses;
        if (on < 0.02f) return;

        // They drop from above the stage and bounce on his nose
        const float up = on < 1.0f ? 1.0f - on : 0.3f * (on - 1.0f);
        const auto falling = AffineTransform::rotation (up * 0.5f, 431.0f, 300.0f).translated (0.0f, up * -580.0f);
        Path lenses, frame, glints; // apart, because the mirrored lens winds the other way round
        auto lensAt = [&] (float side) { return AffineTransform::scale (side, 1.0f).followedBy (warp.onFace ({ 431.0f + side * 43.0f, 319.0f })); };
        for (float side : { -1.0f, 1.0f })
        {
            const auto place = lensAt (side);
            Path lens, glint;
            lens.startNewSubPath (-29.0f, -25.0f);
            lens.lineTo (31.0f, -23.0f);
            lens.cubicTo (35.0f, -23.0f, 37.0f, -20.0f, 36.5f, -15.0f);
            lens.cubicTo (35.0f, 12.0f, 21.0f, 28.0f, 1.0f, 28.0f);
            lens.cubicTo (-20.0f, 28.0f, -32.0f, 11.0f, -33.0f, -15.0f);
            lens.cubicTo (-33.5f, -21.0f, -33.0f, -25.0f, -29.0f, -25.0f);
            lens.closeSubPath();
            lenses.addPath (lens, place);
            const float lean = 10.0f * side;
            glint.addQuadrilateral (-9.0f, -16.0f, 4.0f, -16.0f, 4.0f - lean, 16.0f, -9.0f - lean, 16.0f);
            glint.addQuadrilateral (10.0f, -16.0f, 14.0f, -16.0f, 14.0f - lean, 10.0f, 10.0f - lean, 10.0f);
            glints.addPath (glint, place);

            // The arm of the glasses disappears behind his edge
            const Point arm[] = { Point (30.0f, -17.0f).transformedBy (place), warp ({ side < 0.0f ? 351.5f : 529.5f, 302.0f - pose.nod * 17.0f }) };
            const float armWidth[] = { 4.6f, 3.6f };
            addRibbon (frame, arm, armWidth, 2, false, false);
        }
        const Point bridge[] = { Point (-30.0f, -17.0f).transformedBy (lensAt (-1.0f)), Point (-30.0f, -17.0f).transformedBy (lensAt (1.0f)) };
        const float bridgeWidth[] = { 4.4f, 4.4f };
        addRibbon (frame, bridge, bridgeWidth, 2, false, false);
        fill (lenses, falling, paint::ink);
        fill (frame, falling, paint::ink);
        fill (glints, falling, paint::glint.withAlpha (0.24f));
    }

    /** Drops on the forehead, tears, and the vein that pops when he is angry. */
    void drawWorries()
    {
        auto phaseOf = [this] (float offset) { const float t = pose.spin / juce::MathConstants<float>::twoPi + offset; return t - std::floor (t); };
        Path drops;
        if (pose.sweat > 0.02f)
        {
            const Point starts[] = { { 372.0f, 246.0f }, { 497.0f, 258.0f }, { 424.0f, 216.0f }, { 462.0f, 236.0f } };
            for (int i = 0; i < 4; ++i)
            {
                const float t = phaseOf (0.27f * (float) i), size = 24.0f * pose.sweat * std::sin (kHalfTurn * std::sqrt (t));
                addDoodle (drops, Doodle::Drop, placed ({}, size).followedBy (warp.around (starts[i].translated (0.0f, 34.0f * t * t))));
            }
        }
        if (pose.tears > 0.02f)
            for (float side : { -1.0f, 1.0f })
                for (float offset : { 0.0f, 0.5f })
                {
                    const float t = phaseOf (offset + 0.12f * side), size = 26.0f * pose.tears * std::sin (kHalfTurn * std::pow (t, 0.7f));
                    const Point at (431.0f + side * (66.0f + 46.0f * t), 322.0f - 30.0f * t + 78.0f * t * t);
                    addDoodle (drops, Doodle::Drop, placed ({}, size, side * mix (2.2f, 0.4f, t) * -1.0f).followedBy (warp.around (at)));
                }
        if (! drops.isEmpty()) fill (drops, paint::sweat);

        if (pose.vein > 0.02f)
        {
            const float throb = pose.vein * (1.0f + 0.12f * std::sin (pose.spin * 3.0f));
            Path vein;
            for (int i = 0; i < 4; ++i)
            {
                const Point bow[] = { { 4.0f, 17.0f }, { 4.5f, 8.0f }, { 8.0f, 4.5f }, { 17.0f, 4.0f } };
                std::array<Point, 7> line;
                std::array<float, 7> width;
                const auto place = placed ({}, throb, kHalfTurn * 0.5f * (float) i + 0.2f).followedBy (warp.around ({ 470.0f, 232.0f }));
                for (size_t k = 0; k < line.size(); ++k)
                {
                    line[k] = cubicAt (bow, (float) k / (float) (line.size() - 1)).transformedBy (place);
                    width[k] = 2.6f * throb;
                }
                addRibbon (vein, line.data(), width.data(), (int) line.size(), true, true);
            }
            fill (vein, paint::rage.darker (0.15f));
        }
    }

    void drawNightcap()
    {
        if (pose.nightcap < 0.02f) return;
        const auto place = AffineTransform::translation (-312.0f, -62.0f).scaled (pose.nightcap).followedBy (warp.around ({ 312.0f, 62.0f }));
        const float swing = 14.0f * std::sin (pose.spin * 0.5f) - 120.0f * pose.stem;
        const Point tip (424.0f + swing, 62.0f);

        Path cone, stripes;
        cone.startNewSubPath (277.0f, 62.0f);
        cone.cubicTo (278.0f, 16.0f, 306.0f, -20.0f, 346.0f, -24.0f);
        cone.cubicTo (388.0f, -28.0f, 418.0f + swing * 0.5f, 4.0f, tip.x + 5.0f, tip.y);
        cone.lineTo (tip.x - 7.0f, tip.y);
        cone.cubicTo (400.0f + swing * 0.5f, 22.0f, 384.0f, 14.0f, 370.0f, 18.0f);
        cone.cubicTo (356.0f, 22.0f, 349.0f, 38.0f, 348.0f, 54.0f);
        cone.closeSubPath();
        fill (cone, place, colours::fx.darker (0.12f));

        const Point first[] = { { 288.0f, 28.0f }, { 310.0f, 30.0f }, { 332.0f, 30.0f }, { 354.0f, 32.0f } };
        const Point second[] = { { 318.0f, -14.0f }, { 334.0f, -2.0f }, { 352.0f, 8.0f }, { 372.0f, 16.0f } };
        for (const auto* bow : { first, second })
        {
            std::array<Point, 7> line;
            std::array<float, 7> width;
            for (size_t k = 0; k < line.size(); ++k)
            {
                line[k] = cubicAt (bow, (float) k / (float) (line.size() - 1));
                width[k] = 5.0f;
            }
            addRibbon (stripes, line.data(), width.data(), (int) line.size(), false, false);
        }
        fill (stripes, place, paint::cream);

        Path wool;
        const Point brim[] = { { 280.0f, 66.0f }, { 313.0f, 63.0f }, { 346.0f, 57.0f } };
        const float width[] = { 9.5f, 10.0f, 9.5f };
        addRibbon (wool, brim, width, 3, true, true);
        addOval (wool, tip.translated (0.0f, 8.0f), 15.0f, 15.0f);
        fill (wool, place, paint::cream);
    }

    void drawMicrophone()
    {
        if (pose.microphone < 0.02f) return;
        const auto& arm = pose.rightArm;
        const auto shoulder = warp (kRightShoulder), wrist = warp ({ arm.handX, arm.handY });
        const auto elbow = jointBetween (shoulder, wrist, 91.0f, arm.elbow);
        const float forearm = std::atan2 (wrist.y - elbow.y, wrist.x - elbow.x) + arm.wrist;
        const auto grip = wrist + Point (std::cos (forearm), std::sin (forearm)) * (12.0f * arm.size);
        const auto mouth = warp (kMouth.translated (pose.mouthX + 14.0f, pose.mouthY + 22.0f));
        const auto place = placed (grip, 1.2f * pose.microphone, std::atan2 (mouth.y - grip.y, mouth.x - grip.x));

        const Point handle[] = { { -26.0f, 0.0f }, { 22.0f, 0.0f } }, collar[] = { { 20.0f, 0.0f }, { 26.0f, 0.0f } };
        const float handleWidth[] = { 4.6f, 7.4f }, collarWidth[] = { 9.0f, 9.0f };
        Path body, ring, head, mesh;
        addRibbon (body, handle, handleWidth, 2, true, false);
        addRibbon (ring, collar, collarWidth, 2, false, false);
        addOval (head, { 35.0f, 0.0f }, 12.5f, 12.5f);
        for (float x : { -5.0f, 0.0f, 5.0f })
        {
            const float reach = std::sqrt (12.5f * 12.5f - x * x) - 1.0f;
            const Point down[] = { { 35.0f + x, -reach }, { 35.0f + x, reach } }, across[] = { { 35.0f - reach, x }, { 35.0f + reach, x } };
            const float width[] = { 0.7f, 0.7f };
            addRibbon (mesh, down, width, 2, false, false);
            addRibbon (mesh, across, width, 2, false, false);
        }
        fill (body, place, paint::coral);
        fill (ring, place, paint::coral.darker (0.3f));
        fill (head, place, juce::Colour (0xffe6e9ee));
        fill (mesh, place, juce::Colour (0xff9aa1ab));
    }

    void drawSnoreBubble()
    {
        const float r = 21.0f * pose.snoreBubble;
        if (r < 1.0f) return;
        const auto place = warp.onFace ({ 440.0f, 344.0f });
        const Point centre (0.80f * r, 0.66f * r);
        Path bubble, gleam;
        addOval (bubble, centre, r, r);
        addOval (gleam, centre.translated (-0.36f * r, -0.40f * r), 0.24f * r, 0.17f * r);
        fill (bubble, place, paint::sweat.withAlpha (0.72f));
        fill (gleam, place, paint::glint.withAlpha (0.9f));
    }

    /** A ring of stars around his head: the far half is painted before him, the near half after. */
    void drawDizzyStars (bool isNearHalf)
    {
        if (pose.dizzyStars < 0.02f) return;
        const juce::Colour coloursOfStars[] = { colours::partB, colours::fx, colours::mod, colours::cream };
        const auto centre = warp ({ 396.0f, 132.0f });
        for (int i = 0; i < 4; ++i)
        {
            const float angle = pose.spin + kHalfTurn * 0.5f * (float) i, depth = std::sin (angle);
            if ((depth > 0.0f) != isNearHalf) continue;
            const Point at = centre + Point (122.0f * std::cos (angle), 32.0f * depth - 14.0f * std::cos (angle));
            Path star;
            addDoodle (star, Doodle::Star, placed (at, (50.0f + 9.0f * depth) * pose.dizzyStars, angle * 1.5f));
            fill (star, coloursOfStars[i]);
        }
    }

    /** Four notes fly over his head from the right hand to the left and are passed back low. */
    void drawJuggling()
    {
        if (pose.juggling < 0.02f) return;
        const juce::Colour coloursOfNotes[] = { paint::coral, paint::ink };
        const auto left = warp ({ pose.leftArm.handX, pose.leftArm.handY - 24.0f }), right = warp ({ pose.rightArm.handX, pose.rightArm.handY - 24.0f });
        for (int i = 0; i < 4; ++i)
        {
            const float turns = pose.spin / juce::MathConstants<float>::twoPi + 0.25f * (float) i, t = turns - std::floor (turns);
            constexpr float high = 0.74f;
            const float u = t < high ? t / high : (t - high) / (1.0f - high), bow = 4.0f * u * (1.0f - u);
            const auto from = t < high ? right : left, to = t < high ? left : right;
            const auto at = mix (from, to, u) - Point (0.0f, t < high ? 400.0f * bow : -46.0f * bow);
            Path note;
            addDoodle (note, i % 2 == 0 ? Doodle::Note : Doodle::Notes, placed (at, 70.0f * pose.juggling, 0.5f * std::sin (2.0f * pose.spin + (float) i)));
            fill (note, coloursOfNotes[i % 2]);
        }
    }

    juce::Graphics& g;
    const MigueloPose& pose;
    const BodyWarp warp;
    const AffineTransform toScreen;
    const float bold; // lines get relatively thicker when he is small
};
} // namespace

//==============================================================================
MigueloAnchors locateMiguelo (juce::Rectangle<float> area, const MigueloPose& pose)
{
    const BodyWarp warp (pose);
    const float unit = area.getWidth() / kSheetSize;
    auto locate = [&] (Point p) { return warp (p) * unit + area.getPosition(); };
    return { locate ({ 431.0f, 319.0f }), locate (kMouth.translated (pose.mouthX, pose.mouthY + 18.0f)), locate ({ 310.0f, 45.0f }), locate ({ 400.0f, 470.0f }),
             locate ({ pose.leftArm.handX, pose.leftArm.handY }), locate ({ pose.rightArm.handX, pose.rightArm.handY }), unit };
}

void drawMiguelo (juce::Graphics& g, juce::Rectangle<float> area, const MigueloPose& pose)
{
    Portrait (g, area, pose).draw();
}

void addDoodle (Path& path, Doodle kind, const AffineTransform& place)
{
    Path p;
    auto stroke = [&p] (Point from, Point to, float halfWidth)
    {
        const Point line[] = { from, to };
        const float width[] = { halfWidth, halfWidth };
        addRibbon (p, line, width, 2, true, true);
    };
    auto noteHead = [&p] (Point at)
    {
        Path head;
        addOval (head, {}, 0.185f, 0.14f);
        p.addPath (head, AffineTransform::rotation (-0.38f).translated (at));
    };

    switch (kind)
    {
        case Doodle::Note:
            noteHead ({ -0.13f, 0.34f });
            stroke ({ 0.02f, 0.30f }, { 0.02f, -0.44f }, 0.036f);
            p.startNewSubPath (-0.016f, -0.46f);
            p.cubicTo (-0.016f, -0.30f, -0.016f, -0.25f, -0.016f, -0.16f);
            p.cubicTo (0.14f, -0.12f, 0.26f, -0.04f, 0.20f, 0.16f);
            p.cubicTo (0.40f, -0.10f, 0.10f, -0.26f, 0.056f, -0.46f);
            p.closeSubPath();
            break;
        case Doodle::Notes:
            noteHead ({ -0.30f, 0.36f });
            noteHead ({ 0.22f, 0.27f });
            stroke ({ -0.15f, 0.32f }, { -0.15f, -0.30f }, 0.036f);
            stroke ({ 0.37f, 0.23f }, { 0.37f, -0.40f }, 0.036f);
            stroke ({ -0.13f, -0.26f }, { 0.35f, -0.36f }, 0.075f);
            break;
        case Doodle::Heart:
            p.startNewSubPath (0.0f, 0.44f);
            p.cubicTo (-0.62f, 0.02f, -0.54f, -0.44f, -0.24f, -0.44f);
            p.cubicTo (-0.10f, -0.44f, 0.0f, -0.33f, 0.0f, -0.22f);
            p.cubicTo (0.0f, -0.33f, 0.10f, -0.44f, 0.24f, -0.44f);
            p.cubicTo (0.54f, -0.44f, 0.62f, 0.02f, 0.0f, 0.44f);
            p.closeSubPath();
            break;
        case Doodle::Star:
        {
            Path star;
            star.addStar ({}, 5, 0.25f, 0.5f);
            p = star.createPathWithRoundedCorners (0.07f);
            break;
        }
        case Doodle::Sparkle:
            p.startNewSubPath (0.0f, -0.5f);
            p.quadraticTo (0.07f, -0.07f, 0.5f, 0.0f);
            p.quadraticTo (0.07f, 0.07f, 0.0f, 0.5f);
            p.quadraticTo (-0.07f, 0.07f, -0.5f, 0.0f);
            p.quadraticTo (-0.07f, -0.07f, 0.0f, -0.5f);
            p.closeSubPath();
            break;
        case Doodle::Zed:
        {
            const Point outline[] = { { -0.36f, -0.44f }, { 0.38f, -0.44f }, { 0.38f, -0.22f }, { -0.04f, 0.22f }, { 0.38f, 0.22f },
                                      { 0.38f, 0.44f },   { -0.40f, 0.44f }, { -0.40f, 0.22f }, { 0.02f, -0.22f }, { -0.36f, -0.22f } };
            Path zed;
            zed.startNewSubPath (outline[0]);
            for (const auto& corner : outline) zed.lineTo (corner);
            zed.closeSubPath();
            p = zed.createPathWithRoundedCorners (0.07f);
            break;
        }
        case Doodle::Drop:
            p.startNewSubPath (0.0f, -0.5f);
            p.cubicTo (-0.06f, -0.28f, -0.30f, -0.06f, -0.30f, 0.18f);
            p.cubicTo (-0.30f, 0.36f, -0.16f, 0.48f, 0.0f, 0.48f);
            p.cubicTo (0.16f, 0.48f, 0.30f, 0.36f, 0.30f, 0.18f);
            p.cubicTo (0.30f, -0.06f, 0.06f, -0.28f, 0.0f, -0.5f);
            p.closeSubPath();
            break;
        case Doodle::Puff:
            addOval (p, { -0.24f, 0.08f }, 0.22f, 0.20f);
            addOval (p, { 0.00f, -0.10f }, 0.27f, 0.27f);
            addOval (p, { 0.25f, 0.07f }, 0.21f, 0.19f);
            addOval (p, { 0.02f, 0.14f }, 0.26f, 0.17f);
            break;
    }
    path.addPath (p, place);
}

} // namespace miguelo
