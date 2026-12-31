// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt
// Miguelo Synth — per-note stereo filter pair (part A and part B in one SIMD vector).
//
// A transistor-ladder model: four one-pole stages in a feedback loop that saturate softly.
// Every response is mixed from the taps x, y1 .. y4 of the same ladder, so switching is seamless:
//
//     low pass    12 dB: y2                    24 dB: y4
//     band pass   12 dB: 1.5 (y1 - y2)         24 dB: 3.2 (y2 - 2 y3 + y4)
//     high pass   12 dB: x - 2 y1 + y2         24 dB: x - 3 y1 + 3 y2 - y3
//
// These are the mixes for a low cutoff. The last two rows change with the cutoff, because the high and band
// passes come from a ladder in discrete time: see decodeLane. The high pass of "24 dB" is of third order
// (18 dB/oct), and both high passes let through a trace of the low end, the same at every cutoff up to 22 kHz.
#pragma once

#include "Simd.h"
#include "Types.h"

namespace miguelo
{

/** Values for one control block, describing the END of the block (they are ramped). */
struct FilterBlock
{
    FilterType type = FilterType::LowPass;
    bool  slope24   = false;     // false: 12 dB/oct, true: 24 dB/oct
    float cutoffHz  = 20000.0f;  // already modulated; beyond 22 kHz only the level of high passes follows it
    float reso      = 0.0f;      // 0..2; oscillates by itself above 1.14
    float drive     = 0.0f;      // 0..1; also makes quiet sounds louder, by up to 14 dB (high passes: 5 dB)
};

class VoiceFilter
{
public:
    VoiceFilter() { reset(); }

    void reset();

    /** Processes the four signals in place: A left, A right, B left, B right.
        warm ("Warm Drive") lets every stage saturate and not only the first and the last one.
        n <= kMaxInternalBlock. */
    void process (const FilterBlock& a, const FilterBlock& b, bool warm, double internalRate,
                  float* aL, float* aR, float* bL, float* bR, int n);

    /** What a quiet sine of this frequency is multiplied by. For displays; without meaning while the filter oscillates. */
    static float gainAt (double hz, const FilterBlock&, double internalRate);

private:
    /** Everything the ladder needs, one lane per signal. */
    struct Settings
    {
        f32x4 g, k, lead;        // speed of the stages, feedback, and the share of it that y3 gives instead of y4
        f32x4 input, inner;      // gain into the saturation; how much of it the stages in the middle get (Warm Drive)
        f32x4 dry;               // past the ladder (bypass)
        f32x4 taps[5];           // x, y1 .. y4
    };
    static Settings decode (const FilterBlock& a, const FilterBlock& b, bool warm, double rate);

    template <bool movingTaps, bool innerStages>
    void run (const Settings& target, float (*x)[4], int n);

    Settings now;                // at the end of the last block
    f32x4 state[4], y[4];        // integrators and last outputs of the stages
    bool fresh = true;           // the next block starts from its own settings
    bool wasWarm = false;
    int kind = 0;                // type and slope of both parts
    float fadeLeft = 0.0f;       // samples until a new type or slope has replaced the old one
};

} // namespace miguelo
