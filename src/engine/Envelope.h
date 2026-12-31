// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt
// Miguelo Synth — analogue-style ADSR (exponential segments).
//
// Every segment is a capacitor charging towards an asymptote that lies beyond its target:
//     v[n+1] = asymptote + (v[n] - asymptote) * exp (-lambda)
// so it arrives at the target on time instead of creeping up to it for ever. How far beyond, relative
// to the travel, sets the curvature. Here it is 1 / (e^2 - 1): two time constants per segment, a gentle
// curve. The voices apply the envelope twice (see Voice.h), which makes decays steeper.
#pragma once

#include "Types.h"

#include <array>

namespace miguelo
{

class Adsr
{
public:
    void prepare (double sampleRate);

    /** Times in ms, sustain 0..1. Attack is the time from 0 to full level (0 = full level on the
        first sample), decay and release the time to reach their target from wherever they start.
        Safe to call while running: only the slope of the current segment changes, never its value;
        a new sustain level is approached smoothly. Cheap when nothing changed. */
    void setParams (float attackMs, float decayMs, float sustain, float releaseMs);

    void reset();                     // idle, value 0
    void gateOn (bool fromZero);      // fromZero false: restart the attack from the current value
    void gateOff();                   // go to release (no effect when idle or already releasing)
    void kill (float fadeMs);         // voice stealing: linear fade to 0, then idle

    bool  isActive() const;           // false once the release has finished
    bool  isReleasing() const;        // in release or kill
    float value() const;

    float next();                     // advance one sample, returns the new value (0..1)
    void  process (float* out, int n);// n consecutive next() values
    float advance (int n);            // skip n samples, returns the value after them

private:
    enum class Stage : int { Attack, Decay, Sustain, Release, Kill, Idle };
    static constexpr int kNumMovingStages = (int) Stage::Idle;

    /** Speed of one stage, reduced to what the recursion needs. */
    struct Slope
    {
        float  ms = 0.0f;
        double lambda = 1.0;                // shrinks the distance to the asymptote by exp (-lambda) per sample
        double keep1 = 0.0, keep4 = 0.0;    // exp (-lambda * k)
        std::array<float, 4> rise {};       // 1 - exp (-lambda * k), k = 1..4
    };

    Slope& slope()                { return slopes[(size_t) stage]; }
    void setTime (Stage, float ms);
    void updateSlope (Stage);
    void enter (Stage);
    void updateSamplesLeft();
    void land();
    void follow (float* out, int n);

    double rate = 44100.0, sustainLevel = 1.0;
    std::array<Slope, (size_t) kNumMovingStages> slopes;

    Stage  stage = Stage::Idle;
    double v = 0.0, target = 0.0, asymptote = 0.0;
    int    samplesLeft = 0;                 // until the target is reached, 0 = resting there
};

} // namespace miguelo
