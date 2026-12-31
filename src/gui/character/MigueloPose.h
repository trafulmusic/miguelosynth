// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt
// Miguelo Synth — every continuous value of one drawing of Miguelo, so that poses blend like numbers.
//
// The default pose is the original drawing. Lengths and positions are in its pixels (he is
// about 670 tall), angles in radians, clockwise. "Left" and "right" are as seen on screen. Everything
// else is an amount from 0 to 1 unless noted.
#pragma once

#include <array>
#include <bit>
#include <type_traits>

namespace miguelo
{

struct MigueloPose
{
    struct Arm
    {
        float handX = 0.0f, handY = 0.0f;   // the wrist, before the body bends: arms follow the body
        float elbow = 1.0f;                 // -1..1, which side the elbow sticks out to and how far
        float wrist = 0.0f;                 // turns the hand
        float palm = 1.0f;                  // -1..1, flips the hand over (which side the thumb is on)
        float size = 1.0f;
        float thumb = 1.0f, index = 1.0f, middle = 1.0f, pinky = 1.0f; // how far each finger is stretched
        float spread = 1.0f;
    };

    struct Leg
    {
        float footX = 0.0f, footUp = 0.0f;  // offset from the foot's place on the floor
        float turn = 0.0f;
        float knee = -1.0f;                 // -1..1, which side the knee bends to
    };

    struct Eye
    {
        float lid = 0.0f, lowerLid = 0.0f;  // 0 open .. 1 shut
        float lidTilt = 0.0f;               // -1 worried .. 1 furious
        float size = 1.0f;
    };

    struct Brow
    {
        float raise = 0.0f;                 // up, in drawing pixels
        float tilt = 0.0f;                  // > 0 inner end down: angry
        float arch = 1.0f;
    };

    //==== Body
    float x = 0.0f, lift = 0.0f;            // offset from his place on stage; lift > 0 is up
    float squash = 0.0f;                    // > 0 short and wide, < 0 tall and thin
    float lean = 0.0f;                      // turns him around his hips
    float bend = 0.0f;                      // curves him along his whole length
    float stem = 0.0f;                      // extra curve of the stem: it follows late
    float wave = 0.0f, wavePhase = 0.0f;    // jelly: an S running up the body
    float turn = 0.0f, nod = 0.0f;          // -1..1, the face slides around the body as if he turned his head
    float tilt = 0.0f;                      // rotation of the face

    Arm leftArm  { 286.0f, 331.0f, 0.8f };
    Arm rightArm { 518.0f, 500.0f, -0.2f };
    Leg leftLeg  { 0.0f, 0.0f, -0.2f };
    Leg rightLeg;

    //==== Face
    Eye leftEye, rightEye;
    float gazeX = 0.0f, gazeY = 0.0f;       // -1..1
    float pupil = 1.0f;                     // size of the white pupils
    float lidCurve = 0.0f;                  // shape of shut eyes: -1 asleep, 1 smiling
    float squeeze = 0.0f;                   // > < eyes
    float starEyes = 0.0f, spiralEyes = 0.0f;
    Brow leftBrow, rightBrow;

    float mouthOpen = 1.0f;                 // 0 shut, 1 as drawn, up to 2.6
    float mouthWidth = 1.0f;
    float mouthRound = 0.0f;                // 0 a D with a flat top, 1 an O
    float smile = 0.0f;                     // -1..1, corners down or up
    float skew = 0.0f;                      // -1..1, one corner higher than the other
    float mouthX = 0.0f, mouthY = 0.0f;
    float mouthWave = 0.0f;                 // wobbly lips
    float teeth = 1.0f;
    float clench = 0.0f;                    // both rows of teeth together
    float tongue = 1.0f;
    float tongueOut = 0.0f;

    float blush = 0.0f;
    float fever = 0.0f;                     // -1 pale with fear .. 1 red with rage

    //==== Props
    float sunglasses = 0.0f;
    float microphone = 0.0f;
    float nightcap = 0.0f;
    float snoreBubble = 0.0f;
    float sweat = 0.0f;                     // drops on his forehead
    float tears = 0.0f;
    float vein = 0.0f;                      // comic-book anger mark
    float dizzyStars = 0.0f;                // circling around his head
    float juggling = 0.0f;                  // notes flying from hand to hand
    float spin = 0.0f;                      // phase of everything that turns or drips, in radians

    //==== Particles per second
    float notes = 0.0f, hearts = 0.0f, stars = 0.0f, zzz = 0.0f, steam = 0.0f, drops = 0.0f;

    //==== Stage lighting
    float night = 0.0f, party = 0.0f, alarm = 0.0f, dream = 0.0f;
};

using PoseValues = std::array<float, sizeof (MigueloPose) / sizeof (float)>;
static_assert (std::is_trivially_copyable_v<MigueloPose> && sizeof (PoseValues) == sizeof (MigueloPose), "floats only");

inline PoseValues toValues (const MigueloPose& p)   { return std::bit_cast<PoseValues> (p); }
inline MigueloPose toPose (const PoseValues& v)     { return std::bit_cast<MigueloPose> (v); }

} // namespace miguelo
