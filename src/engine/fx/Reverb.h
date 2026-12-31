// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt
// Miguelo Synth — reverb: a diffused input feeding a modulated feedback delay network.
//
//   in (mono) -> predelay -> 16 taps -> matrix -> 16 delays -> matrix -> 16 early lines with four taps each
//                                                                 4th |       3rd |       2nd |       1st |
//   16 late lines, four turns long -> loss -----------------------> + -> loss -> + -> loss -> + -> loss -> + -> mid, side
//        ^------------------------------------------------ matrix <---------------------------------------/
#pragma once

#include "../Simd.h"
#include "FxCommon.h"
#include "FxTypes.h"

#include <array>

namespace miguelo
{

/** Stereo reverb with a mono input.

    The sound goes round in turns of 29 ms on average, and every turn costs the same loss: a gain that depends on size
    and a gentle low-pass that depends on damp. Decay time, colour and level of the tail all follow from that loss.

    predelay  0 .. 200 ms. The first reflection comes 16 ms later, half of the first turn within 67 ms.
    size      gain per turn g = 0.998 * 7 size / (1 + 6 size). Low notes decay by 60 dB in 0.6 s at 0.25, 1.5 s at 0.5,
              4 s at 0.75, 11 s at 0.9 and 100 s at 1. More turns add up to more sound: the energy of the wet signal is
              0.052 / (1 - g^2) times that of the input, -13 dB at size 0, -7 dB at 0.5, 0 dB at 0.85.
    damp      loss of high frequencies per turn: up to 0.4 dB at 2 kHz, 1.9 dB at 5 kHz, 4.6 dB at 10 kHz.
    width     0 = mono. The sum of left and right does not depend on it.
    mix       dry gain = cos (pi/2 mix), wet gain = 1 - cos (pi/2 mix).

    Why the lines are four turns long: the number of resonances grows with their length, and a tail with few of them
    sounds like metal. The first four turns, for which such lines come too late, are taps on the early lines with the
    losses of the turns before them. Slow, small movements of the late lines smooth the rest.

    Once the input and the tail are silent the state is cleared and the effect costs nothing. */
class Reverb
{
public:
    void prepare (double sampleRate);
    void reset();
    void process (float* left, float* right, int n, const ReverbSettings& settings);

    /** Time in seconds in which low notes decay by 60 dB. */
    static float decaySeconds (float size);

private:
    static constexpr size_t kLines = 16, kGroups = kLines / 4, kTurns = 4;
    static constexpr int kBlock = 64;       // the wet signal is computed in blocks of this length

    using Samples = std::array<float, (size_t) kBlock>;
    using LineBlock = std::array<Samples, kLines>;
    using Signals = std::array<const float*, kLines>;       // where to find one block of every line
    using PerLine = std::array<f32x4, kGroups>;
    using Delays = std::array<int, kLines>;                 // in samples

    /** Ring buffer accessed in blocks. Its beginning is kept twice, so that no block is ever split. */
    class BlockDelay
    {
    public:
        void prepare (int maxDelay);
        void clear();

        float* writePointer() { return memory.data() + position; }
        void advance();     // the block at writePointer() is complete

        /** The block that starts delay samples back. Uses scratch only to blank what is older than clear(). */
        const float* read (int delay, Samples& scratch) const;
        /** The same for a delay that moves by slope samples per sample, interpolated. */
        void readMoving (float delay, float slope, Samples& out) const;

    private:
        const float* pointerTo (int delay) const { return memory.data() + position - delay + (delay > position ? size : 0); }

        std::vector<float> memory;
        int size = 0, position = 0, age = 0;
    };

    /** A gain that follows its target in straight lines, one per block. */
    struct Ramp
    {
        float value = 0.0f, step = 0.0f, target = 0.0f;

        void snap() { value = target; step = 0.0f; }
        void startBlock (float approach);
        float at (int t) const { return value + step * (float) t; }
    };

    void clear();
    void setTargets (const ReverbSettings& s);

    void exchange (float* left, float* right, int n);
    void renderBlock();
    void readPredelay (float* out);
    void diffuse();
    Signals readNetwork (LineBlock& scratch);
    void recirculate (size_t group, const Signals& late, const std::array<Signals, kTurns>& early, f32x4* taps, LineBlock& out);

    template <bool bent> static void butterflies (const std::array<const float*, 4>& in, const std::array<float*, 4>& out);
    template <bool bent> static void mix (const Signals& in, std::array<BlockDelay, kLines>& out);

    float sampleRate = 44100.0f, smoothing = 1.0f, lossSmoothing = 1.0f;
    FxFade fade;
    bool running = false;
    int silentSamples = 0;      // since the last input or audible output

    Samples input {};
    std::array<Samples, 2> output {};       // mid and side
    int filled = 0;
    Ramp dry, mid, side;

    float inputLow = 0.0f, inputLowCoeff = 0.0f;
    BlockDelay predelay, spread;
    std::array<BlockDelay, kLines> diffuser, earlyLines, lateLines;
    Delays spreadDelay {}, diffuserDelay {}, lateDelay {};
    std::array<Delays, kTurns> earlyDelay {};

    int predelaySamples = 0, nextPredelay = 0, wantedPredelay = 0;
    int fadeBlock = 0, blocksPerFade = 1;

    Ramp turnGain, turnPole;
    std::array<PerLine, kTurns> lossState {};
    PerLine lfoPhase {}, lfoStep {}, lfoValue {};
};

} // namespace miguelo
