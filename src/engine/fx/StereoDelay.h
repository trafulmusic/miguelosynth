// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt
// Miguelo Synth — stereo / ping-pong delay with filtering and smearing.
//
//   in -> spread -> + -> delay line -> low cut -> high cut -> smear -> width -> wet
//                   ^------ soft limit <- feedback, straight or crossed <-|
#pragma once

#include "FxCommon.h"
#include "FxTypes.h"

#include <array>

namespace miguelo
{

/** Two delay lines whose repeats are filtered and smeared a little more every time round.

    time      1 .. kMaxDelayMs, exact to the sample (fractions are cut off). A change of up to 4 ms glides like a tape,
              at most 1 % faster or slower, so that tempo automation stays in tune; larger ones crossfade in 35 ms.
              During a crossfade only the latest time waits for its turn.
    feedback  level of each repeat relative to the previous one. The first echo is always at full level. At 1 the
              repeats last (less what the filters take): the loop never adds gain, and a soft limiter holds back
              what builds up beyond +6 dBFS.
    pingPong  off: left and right repeat independently.
              on: every echo comes back on the other side, so both times alternate. With spread 0 left and right enter
              their own lines at half level: left at L, right at R, both (centre) at L + R, ... With growing spread the
              sum of both moves to the left line and the right line gets less of its own input; with spread 1 everything
              starts left at L, comes back right at L + R, left at 2 L + R, ...
    lowCut    6 dB per octave on every pass; removes DC even at its minimum.
    highCut   6 dB per octave on every pass; opens completely between 20 and 28 kHz.
    smear     share of each echo that goes through two all-passes, which draw a click out over some 20 ms; more with
              every repeat.
    width     0 = mono echoes. The sum of left and right does not depend on it.
    mix       dry gain = cos (pi/2 mix), wet gain = 1 - cos (pi/2 mix).

    Once the input and all echoes are silent the state is cleared and the effect costs nothing. */
class StereoDelay
{
public:
    void prepare (double sampleRate);
    void reset();
    void process (float* left, float* right, int n, const DelaySettings& settings);

private:
    static constexpr int kBlock = 32;               // samples between control updates
    static constexpr int kNotFading = -1;
    using Samples = std::array<float, (size_t) kBlock>;

    /** Ring buffer accessed in blocks of up to kBlock samples. Its beginning is kept twice, so that no block is
        ever split. */
    class Line
    {
    public:
        void prepare (int maxDelay);
        void clear();
        void write (const float* in, int n);
        /** The n samples that start delay samples back; the delay grows by slope with each of them. */
        void read (double delay, float slope, float* out, int n) const;

    private:
        std::vector<float> memory;
        int size = 0, position = 0, age = 0;
    };

    /** A gain that follows its target in straight lines, one per control block. */
    struct Ramp
    {
        float value = 0.0f, step = 0.0f, target = 0.0f;

        void snap() { value = target; step = 0.0f; }
        void startBlock (float approach);
        float at (int t) const { return value + step * (float) t; }
    };

    struct AllPass
    {
        Line line;
        int delay = 0;
    };

    struct Channel
    {
        Line line;
        float low = 0.0f, high = 0.0f;      // filter states
        std::array<AllPass, 2> allPass;     // of the smear

        int wantedDelay = 0;
        double delay = 0.0;                 // in use, in samples
        float slope = 0.0f;                 // while gliding
        double nextDelay = 0.0;             // while crossfading
        int fadePosition = kNotFading;
    };

    void clear();
    void setTargets (const DelaySettings& s);
    void updateTime (Channel& c) const;

    void render (float* left, float* right, int n);
    void readEcho (const Channel& c, float* out, int n) const;
    void cutEchoes (float* left, float* right, int n);
    void smearEcho (Channel& c, float* echo, int n) const;

    float sampleRate = 44100.0f;
    float smoothing = 1.0f;
    FxFade fade;
    bool running = false;
    int blockPosition = 0, quietSamples = 0;
    int longestDelay = 0, fadeLength = kBlock;

    std::array<Channel, 2> channels;
    Ramp inLeft, inCross, inRight;          // left -> left line, right -> left line, right -> right line
    Ramp straight, crossed;                 // feedback
    Ramp lowCut, highCut, smear;
    Ramp dry, mid, side;
    std::array<Ramp*, 11> ramps() { return { &inLeft, &inCross, &inRight, &straight, &crossed, &lowCut, &highCut, &smear, &dry, &mid, &side }; }
};

} // namespace miguelo
