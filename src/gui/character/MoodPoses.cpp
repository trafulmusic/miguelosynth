// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt

#include "MoodPoses.h"
#include "Shapes.h"

namespace miguelo
{
namespace
{
using shapes::mix;
using shapes::smooth;
using Arm = MigueloPose::Arm;
using Leg = MigueloPose::Leg;

/** Sine of a phase given in turns. */
float wave (float turns)  { return std::sin (juce::MathConstants<float>::twoPi * turns); }
/** 0 at every whole number, 1 in between: a bounce per beat. */
float bounce (float turns) { return std::fabs (std::sin (juce::MathConstants<float>::pi * turns)); }
/** Rises, stays and falls between 0 and length. */
float during (float t, float length, float fade) { return smooth (0.0f, fade, t) * (1.0f - smooth (length - fade, length, t)); }

//==== Arms. Elbows point outwards with these signs: left arm -1 low, 1 raised; right arm the other way round.
enum class Hand { Open, Relaxed, Fist, Point, Horns, Together };

Arm shapeHand (Arm arm, Hand shape)
{
    auto fingers = [&arm] (float thumb, float index, float middle, float pinky, float spread)
    {
        arm.thumb = thumb;
        arm.index = index;
        arm.middle = middle;
        arm.pinky = pinky;
        arm.spread = spread;
    };
    switch (shape)
    {
        case Hand::Open:     fingers (1.0f, 1.0f, 1.0f, 1.0f, 1.0f); break;
        case Hand::Relaxed:  fingers (0.8f, 0.8f, 0.8f, 0.8f, 0.7f); break;
        case Hand::Fist:     fingers (0.25f, 0.0f, 0.0f, 0.0f, 0.9f); break;
        case Hand::Point:    fingers (0.75f, 1.35f, 0.0f, 0.0f, 0.55f); break;
        case Hand::Horns:    fingers (0.1f, 1.45f, 0.0f, 1.45f, 0.85f); break;
        case Hand::Together: fingers (0.7f, 1.0f, 1.0f, 1.0f, 0.55f); break;
    }
    return arm;
}

Arm leftArm (float x, float y, float elbow, Hand hand, float size = 1.0f, float wrist = 0.0f)
{
    return shapeHand ({ x, y, elbow, wrist, y > 400.0f ? -1.0f : 1.0f, size }, hand);
}
Arm rightArm (float x, float y, float elbow, Hand hand, float size = 1.0f, float wrist = 0.0f)
{
    return shapeHand ({ x, y, elbow, wrist, y > 400.0f ? 1.0f : -1.0f, size }, hand);
}

void setLids (MigueloPose& p, float lid, float lowerLid = 0.0f, float tilt = 0.0f)
{
    for (auto* eye : { &p.leftEye, &p.rightEye })
    {
        eye->lid = lid;
        eye->lowerLid = lowerLid;
        eye->lidTilt = tilt;
    }
}
void setEyeSize (MigueloPose& p, float size)   { p.leftEye.size = p.rightEye.size = size; }
void setBrows (MigueloPose& p, float raise, float tilt, float arch = 1.0f)
{
    for (auto* brow : { &p.leftBrow, &p.rightBrow }) *brow = { raise, tilt, arch };
}

/** Lifts him off the floor, feet and all. */
void liftOff (MigueloPose& p, float height)
{
    p.lift += height;
    p.leftLeg.footUp += height;
    p.rightLeg.footUp += height;
}

/** Heels up, balancing on the toes. */
void standOnToes (MigueloPose& p, float amount)
{
    for (auto* leg : { &p.leftLeg, &p.rightLeg })
    {
        leg->turn -= 0.55f * amount;
        leg->footUp += 19.0f * amount;
    }
    p.lift += 19.0f * amount;
}

/** Sways, bobs and bends his knees in time. */
void danceToTheBeat (MigueloPose& p, const Moment& m, float amount)
{
    const float d = m.dance * amount, sway = wave (m.beat * 0.5f), dip = 1.0f - bounce (m.beat);
    p.bend += 0.10f * d * sway;
    p.lean += 0.035f * d * sway;
    p.x += 9.0f * d * sway;
    p.tilt += 0.05f * d * sway;
    p.turn += 0.30f * d * sway;
    p.lift -= 11.0f * d * dip;
    p.squash += 0.09f * d * dip;
}

/** Lips: 0 "oo", 0.5 "ah", 1 "ee", opened by the voice. */
void shapeVowel (MigueloPose& p, float vowel, float opening)
{
    const float oo = 1.0f - smooth (0.10f, 0.45f, vowel), ee = smooth (0.55f, 0.90f, vowel), ah = 1.0f - oo - ee;
    p.mouthWidth = 0.42f * oo + 0.80f * ah + 1.16f * ee;
    p.mouthRound = 1.00f * oo + 0.55f * ah + 0.05f * ee;
    p.mouthOpen = opening * (0.95f * oo + 1.75f * ah + 1.05f * ee);
    p.teeth = 0.15f * oo + 0.9f * ah + 1.25f * ee;
    p.tongue = 0.4f * oo + 1.1f * ah + 0.8f * ee;
    p.smile = 0.05f * ah + 0.35f * ee;
}

//==============================================================================
/** Relaxed, hand on the hip: the starting point of every other pose. */
MigueloPose stand (const Moment& m)
{
    MigueloPose p;
    p.leftArm = leftArm (321.0f, 450.0f, -1.0f, Hand::Fist);
    p.rightArm = rightArm (520.0f, 497.0f, 0.35f, Hand::Relaxed);
    p.squash = 0.035f * wave (m.time / 3.4f);
    p.lift = -2.0f + 2.0f * wave (m.time / 3.4f + 0.5f);
    p.spin = 0.0f;
    return p;
}

void gesture (MigueloPose& p, const Moment& m)
{
    const float t = m.gestureTime, on = during (t, gestureLength (m.gesture), 0.3f);
    switch (m.gesture)
    {
        case Gesture::Wave: // the original drawing, alive
            p.leftArm = leftArm (286.0f + 7.0f * wave (t * 2.2f), 331.0f, 0.8f, Hand::Open, 1.12f, 0.42f * wave (t * 2.2f));
            p.mouthOpen = 1.0f;
            p.mouthWidth = 1.0f;
            p.smile = 0.0f;
            p.tilt += 0.05f * on;
            p.bend += 0.05f * wave (t * 1.1f) * on;
            setBrows (p, 4.0f * on, 0.0f);
            break;
        case Gesture::Bow:
            p.lean += 0.05f * on;
            p.bend += 0.42f * on;
            p.nod -= 0.9f * on;
            p.lift -= 14.0f * on;
            p.rightArm = rightArm (440.0f, 470.0f, 1.0f, Hand::Together);
            p.leftArm = leftArm (268.0f, 440.0f, -0.6f, Hand::Open);
            p.lidCurve = 1.0f;
            setLids (p, on);
            break;
        case Gesture::LookAround:
            p.gazeX = 0.95f * wave (t / 2.6f);
            p.turn = 0.75f * wave (t / 2.6f - 0.06f);
            p.bend += 0.09f * wave (t / 2.6f - 0.1f);
            p.mouthOpen = 0.0f;
            p.mouthWidth = 0.55f;
            p.smile = 0.35f;
            setBrows (p, 7.0f * on, -0.1f);
            break;
        case Gesture::Whistle:
            p.mouthWidth = 0.22f;
            p.mouthRound = 1.0f;
            p.mouthOpen = 0.42f + 0.08f * wave (t * 3.0f);
            p.teeth = p.tongue = 0.0f;
            p.gazeX = 0.5f;
            p.gazeY = -0.8f;
            p.nod += 0.35f * on;
            p.bend += 0.08f * wave (t * 0.9f);
            p.notes = 2.2f;
            p.leftArm = leftArm (322.0f, 486.0f, -0.35f, Hand::Relaxed);
            break;
        case Gesture::Stretch:
            p.squash -= 0.30f * on;
            p.leftArm = leftArm (292.0f, 268.0f, 0.5f, Hand::Fist, 1.1f);
            p.rightArm = rightArm (560.0f, 268.0f, -0.5f, Hand::Fist, 1.1f);
            p.lidCurve = 1.0f;
            setLids (p, on);
            p.mouthWidth = 0.7f;
            p.mouthOpen = 0.25f;
            p.smile = 0.7f;
            standOnToes (p, 0.5f * on);
            break;
        case Gesture::None:
        case Gesture::Count:
            break;
    }
}

void beHappy (MigueloPose& p, const Moment& m)
{
    // The open smile of his portrait, now and then just a content one
    const float content = smooth (5.0f, 5.6f, std::fmod (m.time, 9.0f));
    p.mouthOpen = mix (0.95f, 0.0f, content);
    p.mouthWidth = mix (0.96f, 0.72f, content);
    p.smile = mix (0.1f, 0.85f, content);
    p.bend = 0.03f * wave (m.time / 5.1f);
    p.tilt = 0.02f * wave (m.time / 4.3f);
    gesture (p, m);
}

void beBored (MigueloPose& p, const Moment& m)
{
    const float sigh = during (std::fmod (m.time, 5.0f) - 1.2f, 1.6f, 0.5f);
    setLids (p, 0.46f + 0.1f * sigh);
    p.leftBrow = { 2.0f, -0.12f, 0.5f };
    p.rightBrow = { 7.0f + 3.0f * sigh, -0.05f, 1.3f };
    p.mouthOpen = 0.22f * sigh;
    p.mouthWidth = mix (0.50f, 0.34f, sigh);
    p.mouthRound = sigh;
    p.teeth = p.tongue = 0.0f;
    p.smile = -0.25f;
    p.skew = 0.45f;
    p.mouthX = 9.0f;
    p.gazeX = 0.75f;
    p.gazeY = -0.35f + 0.3f * sigh;
    p.bend = -0.10f;
    p.lean = 0.02f;
    p.tilt = -0.09f;
    p.squash += 0.10f + 0.10f * sigh;
    p.lift -= 5.0f;
    p.stem = -0.12f;
    p.leftArm = leftArm (352.0f, 357.0f, 1.0f, Hand::Fist, 1.2f); // his cheek rests on his hand
    p.leftArm.palm = 1.0f;
    p.rightLeg.turn = 0.34f * std::max (0.0f, wave (m.time * 1.6f)); // tapping his foot
}

void beSleepy (MigueloPose& p, const Moment& m)
{
    // Yawn, nod off, wake with a jerk, again
    const float cycle = std::fmod (m.time, 6.4f), yawn = during (cycle, 2.6f, 0.55f), nodding = smooth (2.8f, 5.6f, cycle);
    setLids (p, mix (mix (0.62f, 1.0f, nodding), 1.0f, yawn));
    p.lidCurve = mix (-0.8f, 0.7f, yawn);
    setBrows (p, mix (4.0f, 13.0f, yawn), -0.32f);
    p.mouthOpen = mix (0.06f, 2.15f, yawn);
    p.mouthWidth = mix (0.42f, 0.72f, yawn);
    p.mouthRound = 1.0f;
    p.teeth = 0.5f * yawn;
    p.tongue = 1.3f * yawn;
    p.nod = mix (-0.55f * nodding, 0.65f, yawn);
    p.bend = mix (0.05f + 0.20f * nodding, -0.05f, yawn);
    p.stem = 0.22f * nodding;
    p.squash += mix (0.10f * nodding, -0.20f, yawn);
    p.lift -= mix (4.0f + 8.0f * nodding, 0.0f, yawn);
    p.leftArm = leftArm (mix (322.0f, 370.0f, yawn), mix (486.0f, 406.0f, yawn), mix (-0.35f, -1.0f, yawn), Hand::Together, 1.15f);
    p.leftArm.palm = mix (-1.0f, 1.0f, yawn);
    p.rightArm = rightArm (518.0f, 503.0f, 0.1f, Hand::Relaxed);
    p.tears = 0.35f * yawn;
    p.night = 0.45f;
}

void beAsleep (MigueloPose& p, const Moment& m)
{
    const float breath = wave (m.time / 4.2f), in = 0.5f + 0.5f * breath;
    setLids (p, 1.0f);
    p.lidCurve = -1.0f;
    setBrows (p, 5.0f + 2.0f * breath, -0.22f);
    p.mouthWidth = mix (0.30f, 0.20f, in);
    p.mouthRound = 1.0f;
    p.mouthOpen = mix (0.62f, 0.22f, in);
    p.mouthX = -4.0f;
    p.teeth = p.tongue = 0.0f;
    p.bend = 0.23f + 0.025f * breath;
    p.lean = 0.02f;
    p.tilt = 0.08f;
    p.stem = 0.30f + 0.05f * breath;
    p.squash = 0.10f - 0.10f * breath;
    p.lift = -20.0f + 4.0f * breath;
    p.leftArm = leftArm (318.0f, 492.0f, -0.25f, Hand::Relaxed);
    p.rightArm = rightArm (516.0f, 506.0f, 0.2f, Hand::Relaxed);
    p.nightcap = 1.0f;
    p.snoreBubble = 0.25f + 0.75f * smooth (0.0f, 1.0f, in);
    p.zzz = 0.8f;
    p.night = 1.0f;
}

void sing (MigueloPose& p, const Moment& m)
{
    const float held = smooth (0.55f, 1.0f, m.sustain);
    shapeVowel (p, m.vowel, smooth (0.0f, 0.55f, m.voice) * (0.75f + 0.45f * m.energy));
    p.smile = mix (0.7f, p.smile, smooth (0.04f, 0.32f, m.voice)); // soft notes make him smile
    setBrows (p, 3.0f + 9.0f * m.voice + 4.0f * held, -0.10f - 0.15f * held);
    setLids (p, held);
    p.lidCurve = 1.0f;
    p.nod = 0.15f + 0.35f * held + 0.12f * m.voice;
    p.blush = 0.35f * m.energy;
    p.notes = 0.6f + 1.8f * m.energy;
    danceToTheBeat (p, m, 1.0f);

    const float sway = wave (m.beat * 0.5f);
    if (m.variation % 3 == 1)
    {
        // Both arms swing along
        p.leftArm = leftArm (276.0f, 402.0f - 40.0f * sway * m.dance, 0.5f, Hand::Open, 1.15f, 0.2f * sway);
        p.rightArm = rightArm (578.0f, 402.0f + 40.0f * sway * m.dance, -0.5f, Hand::Open, 1.15f, 0.2f * sway);
        p.leftArm.palm = 1.0f;
        p.rightArm.palm = -1.0f;
    }
    else
    {
        // Microphone in one hand, the other one tells the story
        p.microphone = 1.0f;
        p.rightArm = rightArm (488.0f + 3.0f * sway, 430.0f - 6.0f * m.voice, 1.0f, Hand::Fist, 1.1f);
        p.leftArm = leftArm (264.0f - 10.0f * m.energy, 356.0f - 26.0f * m.voice - 14.0f * sway * m.dance, 0.75f, Hand::Open, 1.15f, 0.25f * sway);
    }
}

void makeBassFace (MigueloPose& p, const Moment& m)
{
    const float push = std::max (m.hit, m.dance * (1.0f - bounce (m.beat))), sway = wave (m.beat * 0.5f);
    p.leftEye = { 0.50f, 0.46f, 0.55f, 1.0f };
    p.rightEye = { 0.38f, 0.52f, 0.55f, 1.0f };
    p.pupil = 0.8f;
    p.leftBrow = { -7.0f, 0.42f, 0.5f };
    p.rightBrow = { 1.0f + 3.0f * push, 0.30f, 1.3f };
    p.mouthOpen = 0.30f + 0.25f * m.voice;
    p.mouthWidth = 0.70f;
    p.mouthRound = 0.35f;
    p.smile = -1.35f;
    p.skew = 0.75f;
    p.mouthX = -5.0f;
    p.mouthY = 5.0f;
    p.teeth = 1.0f;
    p.tongue = 0.0f;
    p.nod = -0.15f - 0.75f * push;
    p.lift = -20.0f - 22.0f * push;
    p.squash = 0.06f + 0.22f * push;
    p.bend = 0.09f * sway * m.dance + 0.05f * m.side * m.hit;
    p.tilt = 0.07f * sway * m.dance;
    p.x = 8.0f * sway * m.dance;
    p.leftArm = leftArm (281.0f, 456.0f + 20.0f * push, -1.0f, Hand::Point, 1.35f, 0.25f);
    p.rightArm = rightArm (562.0f, 456.0f + 20.0f * push, 1.0f, Hand::Point, 1.35f, -0.25f);
    p.leftLeg.footX = -14.0f;
    p.rightLeg.footX = 12.0f;
    p.rightLeg.knee = 1.0f;
}

void hitHighNote (MigueloPose& p, const Moment& m)
{
    const float vibrato = wave (m.time * 6.2f) * smooth (0.25f, 0.8f, m.time) * smooth (0.05f, 0.2f, m.voice);
    const float open = 0.35f + 0.65f * smooth (0.02f, 0.35f, m.voice);
    p.mouthOpen = (2.6f + 0.18f * vibrato) * open;
    p.mouthWidth = 1.02f + 0.04f * vibrato;
    p.mouthRound = 0.62f;
    p.teeth = 0.9f;
    p.tongue = 1.4f;
    p.mouthY = -4.0f;
    setLids (p, 1.0f);
    p.lidCurve = 1.0f;
    setBrows (p, 15.0f + 1.5f * vibrato, -0.42f, 1.2f);
    p.nod = 0.8f;
    p.tilt = -0.05f + 0.012f * vibrato;
    p.bend = -0.10f + 0.012f * vibrato;
    p.stem = -0.10f;
    p.squash = -0.18f;
    standOnToes (p, 1.0f);
    p.leftArm = leftArm (384.0f, 436.0f, -1.0f, Hand::Together, 1.25f, -0.35f); // hand on his heart
    p.leftArm.palm = 1.0f;
    p.rightArm = rightArm (596.0f, 330.0f + 5.0f * vibrato, -0.45f, Hand::Open, 1.35f, -0.15f);
    p.blush = 0.55f;
    p.notes = 1.6f;
    p.stars = 2.4f;
}

void beEuphoric (MigueloPose& p, const Moment& m)
{
    const float jump = std::max (bounce (m.beat) * m.dance, m.hit), sway = wave (m.beat * 0.5f);
    p.starEyes = 1.0f;
    setEyeSize (p, 1.12f);
    setBrows (p, 13.0f, -0.08f, 1.2f);
    p.mouthOpen = 1.35f + 0.45f * m.voice;
    p.mouthWidth = 1.20f;
    p.smile = 0.35f;
    p.tongue = 1.1f;
    p.blush = 0.8f;
    liftOff (p, 30.0f * jump);
    p.squash = 0.12f - 0.30f * jump;
    p.bend = 0.12f * sway;
    p.tilt = 0.06f * sway;
    p.leftArm = leftArm (256.0f + 14.0f * sway, 262.0f, 0.45f, Hand::Open, 1.4f, 0.25f * sway);
    p.rightArm = rightArm (588.0f + 14.0f * sway, 262.0f, -0.45f, Hand::Open, 1.4f, 0.25f * sway);
    p.leftLeg.footX = -10.0f * jump;
    p.rightLeg.footX = 12.0f * jump;
    p.leftLeg.turn = -0.2f - 0.4f * jump;
    p.rightLeg.turn = 0.4f * jump;
    p.hearts = 2.0f;
    p.stars = 3.5f;
    p.party = 1.0f;
}

void beAngry (MigueloPose& p, const Moment& m)
{
    const float bang = 1.0f - bounce (m.beat), roar = smooth (0.45f, 0.8f, m.hit * m.energy + 0.25f * (float) (m.variation % 2));
    setLids (p, 0.26f, 0.12f, 1.1f);
    p.pupil = 0.62f;
    setBrows (p, -10.0f, 0.62f, 0.35f);
    p.mouthOpen = mix (0.95f, 1.9f, roar);
    p.mouthWidth = mix (1.12f, 1.05f, roar);
    p.smile = mix (-0.35f, 0.0f, roar);
    p.mouthRound = 0.15f;
    p.clench = 1.0f - roar;
    p.tongueOut = roar;
    p.mouthWave = 0.10f;
    p.fever = 0.55f + 0.35f * m.energy;
    p.vein = 1.0f;
    p.nod = 0.1f - 0.9f * bang * m.dance;
    p.squash = 0.05f + 0.14f * bang * m.dance;
    p.lift = -8.0f - 14.0f * bang * m.dance;
    p.lean = 0.05f * wave (m.beat * 0.5f) * m.dance;
    p.bend = 0.10f * wave (m.beat * 0.5f + 0.1f) * m.dance;
    p.stem = -0.35f * bang * m.dance;
    p.leftArm = leftArm (268.0f, 296.0f - 16.0f * m.hit, 0.65f, Hand::Horns, 1.6f, 0.45f + 0.1f * wave (m.beat));
    p.rightArm = rightArm (578.0f, 296.0f - 16.0f * m.hit, -0.65f, Hand::Horns, 1.6f, -0.55f + 0.1f * wave (m.beat));
    p.leftLeg.footX = -16.0f;
    p.rightLeg.footX = 14.0f;
    p.steam = 4.0f;
    p.alarm = 0.8f;
}

void beDizzy (MigueloPose& p, const Moment& m)
{
    p.spiralEyes = 1.0f;
    setEyeSize (p, 1.12f);
    p.leftBrow = { 9.0f + 4.0f * wave (m.time * 0.9f), -0.25f, 1.2f };
    p.rightBrow = { 9.0f - 4.0f * wave (m.time * 0.9f), -0.25f, 1.2f };
    p.mouthOpen = 0.16f;
    p.mouthWidth = 0.86f;
    p.mouthWave = 0.85f;
    p.teeth = p.tongue = 0.0f;
    p.tongueOut = 0.75f;
    p.wave = 17.0f;
    p.lean = 0.09f * wave (m.time * 0.45f);
    p.bend = 0.16f * wave (m.time * 0.45f + 0.18f);
    p.tilt = 0.14f * wave (m.time * 0.45f + 0.3f);
    p.stem = 0.22f * wave (m.time * 0.45f + 0.42f);
    p.lift = -10.0f + 5.0f * wave (m.time * 0.9f);
    p.leftArm = leftArm (276.0f, 440.0f + 26.0f * wave (m.time * 0.45f), -0.7f, Hand::Open, 1.15f, 0.4f * wave (m.time * 1.3f));
    p.rightArm = rightArm (574.0f, 440.0f - 26.0f * wave (m.time * 0.45f), 0.7f, Hand::Open, 1.15f, 0.4f * wave (m.time * 1.3f));
    p.rightLeg.knee = 1.0f;
    p.leftLeg.footX = 6.0f;
    p.dizzyStars = 1.0f;
    p.fever = -0.15f;
}

void beDreamy (MigueloPose& p, const Moment& m)
{
    const float drift = wave (m.time / 6.5f), hover = wave (m.time / 4.1f);
    setLids (p, 1.0f);
    p.lidCurve = 1.0f;
    setBrows (p, 9.0f, -0.14f, 1.4f);
    p.mouthOpen = 0.10f + 0.35f * smooth (0.1f, 0.6f, m.voice);
    p.mouthWidth = 0.62f;
    p.smile = 0.9f;
    p.teeth = 0.0f;
    p.blush = 1.0f;
    p.nod = 0.35f;
    liftOff (p, 42.0f + 9.0f * hover);
    p.x = 14.0f * drift;
    p.lean = 0.07f * drift;
    p.bend = 0.10f * wave (m.time / 6.5f - 0.12f);
    p.tilt = 0.07f * wave (m.time / 6.5f - 0.2f);
    p.wave = 4.0f;
    p.leftArm = leftArm (266.0f, 398.0f + 16.0f * wave (m.time / 4.1f - 0.2f), 0.5f, Hand::Relaxed, 1.1f, 0.25f * hover);
    p.rightArm = rightArm (582.0f, 402.0f + 16.0f * wave (m.time / 4.1f - 0.2f), -0.5f, Hand::Relaxed, 1.1f, -0.25f * hover);
    p.leftArm.palm = 1.0f;
    p.rightArm.palm = -1.0f;
    p.leftLeg.turn = -0.65f + 0.12f * drift;
    p.rightLeg.turn = -0.45f - 0.12f * drift;
    p.hearts = 0.45f;
    p.notes = 0.5f;
    p.dream = 1.0f;
}

void beCool (MigueloPose& p, const Moment& m)
{
    const float snap = 1.0f - bounce (m.beat * 0.5f), sway = wave (m.beat * 0.5f);
    p.sunglasses = 1.0f;
    p.leftBrow = { 9.0f, 0.05f, 1.0f };
    p.rightBrow = { 15.0f, -0.12f, 1.5f };
    p.mouthOpen = 0.30f * smooth (0.35f, 0.8f, m.voice);
    p.mouthWidth = 0.62f;
    p.smile = 0.65f;
    p.skew = -0.75f;
    p.mouthX = 5.0f;
    p.mouthY = 7.0f;
    p.tongue = 0.0f;
    danceToTheBeat (p, m, 1.35f);
    p.nod = -0.35f * (1.0f - bounce (m.beat)) * m.dance;
    p.rightArm = rightArm (578.0f, 366.0f - 12.0f * snap, -0.8f, Hand::Point, 1.45f, 0.25f * sway);
    p.rightArm.thumb = 1.1f;
    p.rightLeg.turn = 0.34f * (1.0f - bounce (m.beat)) * m.dance;
    p.notes = 0.8f;
}

void breakIntoSweat (MigueloPose& p, const Moment& m)
{
    // Too many notes to juggle
    const float toss = m.time * 1.7f;
    p.juggling = 1.0f;
    p.sweat = 1.0f;
    setEyeSize (p, 1.14f);
    p.pupil = 0.72f;
    p.gazeX = 0.9f * wave (toss);
    p.gazeY = -0.75f;
    p.turn = 0.3f * wave (toss - 0.05f);
    setBrows (p, 10.0f, -0.55f, 0.6f);
    p.mouthOpen = 0.62f;
    p.mouthWidth = 0.95f;
    p.mouthWave = 0.30f;
    p.clench = 1.0f;
    p.smile = -0.15f;
    p.nod = 0.3f;
    p.x = 9.0f * wave (toss * 0.5f);
    p.bend = 0.07f * wave (toss * 0.5f);
    p.lift = -10.0f - 6.0f * wave (toss * 2.0f);
    p.leftArm = leftArm (280.0f, 424.0f + 20.0f * wave (toss * 2.0f), 0.7f, Hand::Open, 1.25f, 0.5f);
    p.rightArm = rightArm (566.0f, 424.0f - 20.0f * wave (toss * 2.0f), -0.7f, Hand::Open, 1.25f, -0.5f);
    p.leftArm.palm = 1.0f;
    p.rightArm.palm = -1.0f;
    p.fever = 0.25f;
    p.drops = 3.0f;
}

void beSurprised (MigueloPose& p, const Moment& m)
{
    const float leap = during (m.time, 0.55f, 0.16f);
    setEyeSize (p, 1.30f);
    p.pupil = 0.52f;
    setBrows (p, 23.0f, -0.1f, 1.4f);
    p.mouthOpen = 1.35f;
    p.mouthWidth = 0.42f;
    p.mouthRound = 1.0f;
    p.teeth = 0.0f;
    p.tongue = 0.5f;
    liftOff (p, 40.0f * leap);
    p.squash = 0.10f - 0.26f * leap;
    p.stem = -0.18f;
    p.leftArm = leftArm (254.0f, 318.0f, 0.5f, Hand::Open, 1.4f);
    p.rightArm = rightArm (596.0f, 318.0f, -0.5f, Hand::Open, 1.4f);
    p.leftLeg.footX = -18.0f * leap;
    p.rightLeg.footX = 18.0f * leap;
}

void beScared (MigueloPose& p, const Moment& m)
{
    p.fever = -0.9f;
    setEyeSize (p, 1.30f);
    p.pupil = 0.40f;
    p.gazeY = 0.1f;
    setBrows (p, 17.0f, -0.62f, 0.6f);
    p.mouthOpen = 2.0f + 0.12f * wave (m.time * 7.0f);
    p.mouthWidth = 0.60f;
    p.mouthRound = 0.92f;
    p.mouthY = 3.0f;
    p.teeth = 0.4f;
    p.tongue = 1.1f;
    p.squash = -0.16f;
    p.bend = 0.05f * wave (m.time * 1.3f);
    p.leftArm = leftArm (371.0f, 396.0f, -1.0f, Hand::Together, 1.45f, -0.75f); // hands on his cheeks
    p.rightArm = rightArm (492.0f, 399.0f, 1.0f, Hand::Together, 1.45f, 0.0f);
    p.leftArm.palm = 1.0f;
    p.rightArm.palm = -1.0f;
    p.leftLeg.footX = 10.0f;
    p.leftLeg.turn = 0.1f;
    p.rightLeg.footX = -8.0f;
    p.rightLeg.knee = 1.0f;
    p.sweat = 1.0f;
    p.drops = 3.0f;
    p.alarm = 0.35f;
}

void beTickled (MigueloPose& p, const Moment& m)
{
    const float shakes = wave (m.time * 5.2f), more = m.exhaustion;
    p.squeeze = 1.0f;
    setBrows (p, 9.0f, -0.20f, 1.2f);
    p.mouthOpen = 1.45f + 0.30f * shakes + 0.4f * more;
    p.mouthWidth = 1.18f + 0.12f * more;
    p.smile = 0.35f;
    p.tongue = 1.2f;
    p.blush = 0.9f;
    p.wave = 11.0f + 10.0f * more;
    p.bend = (0.10f + 0.10f * more) * wave (m.time * 2.1f);
    p.lean = 0.07f * wave (m.time * 2.1f + 0.2f);
    p.tilt = 0.10f * wave (m.time * 2.1f + 0.3f);
    p.squash = 0.12f + 0.10f * shakes;
    p.lift = -14.0f + 6.0f * shakes;
    p.leftArm = leftArm (396.0f + 6.0f * shakes, 462.0f, -1.0f, Hand::Open, 1.15f);
    p.rightArm = rightArm (462.0f + 6.0f * shakes, 478.0f, 1.0f, Hand::Open, 1.15f);
    p.leftLeg.footUp = 15.0f * std::max (0.0f, wave (m.time * 2.6f));
    p.rightLeg.footUp = 15.0f * std::max (0.0f, -wave (m.time * 2.6f));
    p.tears = 0.7f + 0.5f * more;
}

void beAnnoyed (MigueloPose& p, const Moment& m)
{
    // A good stare first, then he turns away
    const float away = smooth (1.3f, 1.6f, m.time);
    setLids (p, mix (0.42f, 1.0f, away), 0.18f, 0.7f);
    p.lidCurve = -0.35f;
    p.leftBrow = { -7.0f, 0.42f, 0.5f };
    p.rightBrow = { -3.0f, 0.42f, 0.8f };
    p.mouthOpen = 0.0f;
    p.mouthWidth = 0.46f;
    p.smile = -1.1f;
    p.turn = -0.95f * away;
    p.nod = 0.65f * away;
    p.bend = -0.08f * away;
    p.squash += 0.04f;
    p.blush = 0.5f;
    p.vein = 1.0f - 0.4f * away;
    p.leftArm = leftArm (321.0f, 450.0f, -1.0f, Hand::Fist, 1.1f);
    p.rightArm = rightArm (507.0f, 455.0f, 1.0f, Hand::Fist, 1.1f);
    p.rightLeg.turn = 0.40f * std::max (0.0f, wave (m.time * 2.6f));
    p.steam = 1.2f;
}
} // namespace

//==============================================================================
const char* moodName (Mood mood)
{
    static constexpr const char* names[] = { "Happy", "Bored", "Sleepy", "Asleep",
                                             "Singing", "Bass face", "High note", "Euphoric", "Angry", "Dizzy", "Dreamy", "Cool", "Sweating",
                                             "Surprised", "Scared", "Tickled", "Annoyed" };
    static_assert (std::size (names) == (size_t) kNumMoods);
    return names[(size_t) mood];
}

float gestureLength (Gesture g)
{
    static constexpr float lengths[] = { 0.0f, 2.6f, 2.0f, 2.9f, 3.0f, 2.0f };
    static_assert (std::size (lengths) == (size_t) Gesture::Count);
    return lengths[(size_t) g];
}

MigueloPose poseFor (Mood mood, const Moment& m)
{
    using Act = void (*) (MigueloPose&, const Moment&);
    static constexpr Act acts[] = { beHappy, beBored, beSleepy, beAsleep,
                                    sing, makeBassFace, hitHighNote, beEuphoric, beAngry, beDizzy, beDreamy, beCool, breakIntoSweat,
                                    beSurprised, beScared, beTickled, beAnnoyed };
    static_assert (std::size (acts) == (size_t) kNumMoods);
    auto pose = stand (m);
    acts[(size_t) mood] (pose, m);
    return pose;
}

} // namespace miguelo
