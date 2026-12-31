// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt
// Miguelo Synth — stereo phaser: two equal circuits of six all-pass stages in a row, swept by one LFO.
//
// A circuit adds to its input what comes out of a chain A of six first-order stages with positive feedback:
//     y = A (x + k y),   out = x + a y,   so that   H = (1 + a A / (1 - k A))^2 for both circuits together
// (with 11 microseconds of delay on the way back).
// The stages come in three pairs, one at the centre and the others `spread` below and above it. Together
// they turn the phase by three full circles between the lowest and the highest frequencies: a notch at every
// odd half circle, a peak at every full one, including both ends of the spectrum.
#pragma once

#include "../Decimator.h"
#include "FxCommon.h"
#include "FxTypes.h"

#include <array>

namespace miguelo
{

class Phaser
{
public:
    static constexpr float kSpreadOctaves = 9.75f; // from the centre to each outer pair, and between left and right, at full scale
    static constexpr float kSweepOctaves = 20.0f;  // LFO at full gain, to either side
    static constexpr float kMaxLoopGain = 0.76f;
    static constexpr float kMaxStageHz = 20000.0f;

    void prepare (double sampleRate);
    void reset();

    /** Works at twice the host rate, which delays the signal by about 4 samples. From 88.2 kHz up it works at
        the host rate and the delay is one sample.

        centerHz   the middle pair of stages. It may lie far outside the audible range: only the stages stop
                   at 20 kHz, while LFO, spread and offset keep counting from the centre itself
        lrOffset   moves the stages of the right channel, the left one stays at the centre
        width      stereo width of what the phaser adds to its input, 0 = mono. The sum of both channels
                   does not depend on it
        mix        depth: 0 = nothing, 1 = notches down to silence (without feedback) */
    void process (float* left, float* right, int n, const PhaserSettings& settings);

    /** Gain at a frequency for display and tests, with the LFO at -1..1. */
    static double gainAt (double hz, const PhaserSettings& settings, bool right, double lfo = 0.0);

private:
    static constexpr int kSegment = 16; // host samples between two coefficient updates

    /** Two one-pole smoothers in a row: a jump becomes a curve without corners. */
    struct Glide
    {
        Smoother first, second;

        void prepare (double rate, float ms) { first.prepare (rate, ms); second.prepare (rate, ms); }
        void snap (float x) { first.snap (x); second.snap (x); }
        float next (float target)
        {
            first.setTarget (target);
            second.setTarget (first.next());
            return second.next();
        }
    };

    /** Straight line across one segment. */
    template <class T> struct Ramp
    {
        T value {}, step {}, target {};

        void start (T next, float inverseLength, bool jump)
        {
            value = jump ? next : target;
            target = next;
            step = (target - value) * inverseLength;
        }
        T advance() { value += step; return value; }
    };

    enum { Centre, Spread, Offset, Width, Sweep, Feedback, Mix, kNumGlides };

    void clearState();
    void startSegment (const PhaserSettings& settings);
    float coefficient (float octave) const;
    void render (float* left, float* right, int n);

    double sampleRate = 44100.0;
    float internalRate = 88200.0f, bend = 1.0f;
    int oversampling = 2;
    int loopDelay = 1;     // internal samples
    Interpolator up;
    Decimator down;
    FxFade fade;

    std::array<Glide, kNumGlides> glides;
    double lfoPhase = 0.0;

    // Lanes: left and right of the first circuit, left and right of the second one
    std::array<Ramp<f32x4>, 3> stages; // one coefficient per pair
    std::array<f32x4, 3> keep {};      // what is left of a pair's states after one internal sample
    std::array<f32x4, 6> states {};
    std::array<f32x4, 2> chain {};     // newest outputs of the chains, for the feedback
    f32x4 out {};
    float dryLeft = 0.0f, dryRight = 0.0f;
    Ramp<float> loop, wet, gain, side;

    int remaining = 0;     // host samples left in the current segment
    int settling = 0;      // host samples until the filters have forgotten that they started empty
    bool snap = true;      // the next segment starts at its targets
    bool cleared = false;  // switched off and clean
};

} // namespace miguelo
