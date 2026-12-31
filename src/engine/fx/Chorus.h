// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt
// Miguelo Synth — stereo chorus / flanger: one delay line per channel with one or two moving taps.
//
// The first tap swings like the sine of the LFO on the left and like the cosine on the right. Dual gives
// each line a second tap at 1.5 times the delay, with the same swing: another pair in quadrature that lies
// 45 degrees from the first one, so that all four taps take turns. The average of its own taps feeds each line.
#pragma once

#include "../Decimator.h"
#include "FxCommon.h"
#include "FxTypes.h"

#include <array>
#include <vector>

namespace miguelo
{

class Chorus
{
public:
    void prepare (double sampleRate);
    void reset();

    static constexpr double kSecondTap = 1.5;      // delay of the second tap over the first
    static constexpr double kFullSwingMs = 40.0;   // at full depth and 0.013 Hz
    static constexpr double kMaxSwing = 0.94;      // part of the delay
    static constexpr float kDualLevel = 0.75f;     // of each tap, against a single one
    static constexpr float kMaxLoopGain = 0.98f;

    /** Works at twice the host rate, which delays dry and wet alike by about 4 samples. From 88.2 kHz up it
        works at the host rate and adds no delay.

        delayMs    average delay of the first tap. Changes glide within about 0.3 s, like a tape machine;
                   they are immediate while the lines are silent, so a new sound does not start with a swoop
        rateHz     LFO rate
        depth      see swingMs
        feedback   average of a channel's taps back into its line, loop gain up to 0.98. The taps are turned
                   down by 1 / (1 + 0.85 feedback); only very loud signals meet a soft limit in the loop
        width      0 = both outputs get the same mix of all taps, 1 = every line stays on its side
        mix        equal-power crossfade. A single tap at mix 1 is as loud as the dry signal at mix 0

        After switching on, the crossfade waits until the lines hold enough signal. */
    void process (float* left, float* right, int n, const ChorusSettings& settings);

    /** Amplitude of the delay modulation. It grows with the fourth power of the depth, is a little less for
        every octave of rate, and does not depend on the delay unless it would take more than 94 % of it. */
    static double swingMs (double delayMs, double rateHz, double depth);

private:
    static constexpr int kSegment = 16; // host samples between two control updates
    static constexpr int kTaps = 8;     // points of the interpolator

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

    /** Delays of the taps in samples: whole + value, where value runs along a parabola. */
    struct Sweep
    {
        std::array<int, 4> whole {};
        f32x4 value {}, slope {}, curve {};
    };

    enum { Delay, Rate, Depth, Feedback, Width, Dual, Mix, kNumGlides };

    void clearState();
    bool isPrimed() const;
    void trackSilence();
    void startSegment (const ChorusSettings& settings);
    void startSweep (double newCentre, double newSwing, double cycles);
    void startGains (float feedback, float width, float dual, float mix);
    f32x4 readTaps();
    void writeLines (float left, float right);
    void render (float* left, float* right, int n);

    double sampleRate = 44100.0, internalRate = 88200.0;
    int oversampling = 2;
    Interpolator up;
    Decimator down;
    FxFade fade, intake;

    // Taps are ordered left 1, right 1, left 2, right 2
    std::vector<float> memory;  // two rings of `size` samples, each followed by a copy of its start
    int size = 0, pos = 0;

    std::array<Glide, kNumGlides> glides;
    double lfoPhase = 0.0, centre = 0.0, swing = 0.0; // the last two in internal samples
    double reach = 0.0;         // longest delay in use, internal samples
    Sweep sweep;
    Ramp<float> dry;
    Ramp<f32x4> toLeft, toRight, toLoop;
    f32x4 low {}, high {};      // loop filters, lanes left and right
    float lowCoeff = 1.0f, highCoeff = 0.0f;

    f32x4 loudest {};           // peak written to the lines in the current segment
    int silentFor = 0;          // internal samples, up to size
    int filled = 0;             // internal samples written since the lines were cleared, up to size
    int remaining = 0;          // host samples left in the current segment
    bool snap = true;           // the next segment starts at its targets
    bool cleared = false;       // switched off and clean
};

} // namespace miguelo
