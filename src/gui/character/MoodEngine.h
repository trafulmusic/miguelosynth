// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt
// Miguelo Synth — Miguelo's mind: decides how he feels about what he hears and moves him there.
//
// Deterministic: the same features and time steps always give the same performance.
#pragma once

#include "MoodPoses.h"
#include "SoundFeatures.h"

#include <juce_graphics/juce_graphics.h>

namespace miguelo
{

class MoodEngine
{
public:
    /** With the same seed and the same sounds he always does the same. */
    explicit MoodEngine (uint32_t seed = 0xBA7A7A);

    void advance (const SoundFeatures&, float dt);

    /** Somebody pokes him. */
    void tickle();
    /** There is something to tell: no time for boredom or sleep. */
    void wakeUp()                      { sincePoke = 0.0f; }
    /** Something happens over there: direction and distance from his eyes, -1..1. */
    void lookAt (juce::Point<float> direction);

    Mood mood() const                  { return current; }
    const MigueloPose& pose() const    { return drawn; }
    /** Something he wants to say, once, or nullptr. */
    const char8_t* takeWords();

private:
    /** The sound with the nervousness taken out. */
    struct Hearing
    {
        float loudness = 0.0f, voice = 0.0f, bass = 0.0f, brightness = 0.5f, energy = 0.0f;
        float rate = 0.0f, chord = 0.0f, velocity = 0.0f, distortion = 0.0f, space = 0.0f, clipping = 0.0f, load = 0.0f, wheel = 0.0f;
        float silence = 0.0f, sinceNote = 100.0f, grooving = 0.0f, performed = 0.0f;
        int note = 60;
        bool playing = false, holding = false, noteNow = false;
    };

    void listen (const SoundFeatures&, float dt);
    void feelNote();
    void keepTime (float bpm, float dt);
    void chooseMood (float dt);
    Mood moodForMusic() const;
    Mood moodForSilence() const;
    void enter (Mood);
    void chooseGesture (float dt);
    void talk (float dt);
    void move (const MigueloPose& target, float dt);
    void turnThings (float dt);
    void bendWith (float pitchWheel, float dt);
    void glance (float dt);
    void blink (float dt);
    void tremble (float dt);

    Hearing ear;
    Rng random;

    //==== Mood
    Mood current = Mood::Happy, candidate = Mood::Happy;
    float candidateFor = 0.0f;              // seconds that the candidate has been better
    float sincePoke = 0.0f, laughFor = 0.0f, tickles = 0.0f, sinceFright = 100.0f, braveFor = 0.0f;
    Moment moment;
    float beatsInMood = 0.0f, gestureIn = 0.0f;

    //==== Words
    const char8_t* words = nullptr;
    float sinceWords = 100.0f, wordsIn = 0.0f;
    bool greeted = false;

    //==== Quick movements
    float clock = 0.0f, spin = 0.0f, wavePhase = 0.0f;
    float wheelNow = 0.0f, wheelLate = 0.0f;
    float blinkIn = 2.0f, blinkTime = 1.0f;
    float wanderIn = 1.0f;
    juce::Point<float> wander, eyes, interest;
    float attention = 0.0f, focus = 0.0f;
    float shaking = 0.0f;

    PoseValues position, velocity {};
    MigueloPose drawn;
};

} // namespace miguelo
