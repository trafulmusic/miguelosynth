// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt
// Miguelo Synth — bass and treble shelving equaliser.
//
// 1 Pole (6 dB per octave): two first-order paths join the direct signal in parallel,
//     y = x + (bass gain - 1) * lowpass (x) + (treble gain - 1) * highpass (x)
//   - Lowpass: y += (1 - exp (-2 pi f / fs)) * (x - y).
//   - Highpass: trapezoidal, with its pole at exp (-2 pi f / 44100 Hz). That brings the corner of the
//     highest settings down: the end of the knob, 28 kHz, works like 10.8 kHz. Other sample rates keep
//     these corners in Hz.
//   - Loudness normalisation: the whole signal goes down by half of the boost in dB (the two knobs add
//     up as a root sum of squares).
// Cuts are the exact inverse of the boosts, without normalisation.
//
// 2 Pole (12 dB per octave) has the same gains, corners and normalisation. A shelf alone has
// |H|^2 = (G^2 + w^4) / (1 + w^4), the 1-pole curve with twice the slope. The two are in series:
// second-order paths in parallel would leave a hole between two boosts.
//
// With both gains at 0 dB the signal passes bit-identical.
#pragma once

#include "../Simd.h"
#include "FxCommon.h"
#include "FxTypes.h"

#include <array>

namespace miguelo
{

class Equalizer
{
public:
    void prepare (double sampleRate);
    void reset();
    void process (float* left, float* right, int n, const EqSettings& settings);

    /** Where the treble filter really works for a setting of its knob. */
    static float trebleCorner (float knobHz);
    /** Loudness normalisation: boosts lower the whole signal by half of their size. */
    static float levelDb (float bassDb, float trebleDb);

private:
    static constexpr int kBlock = 16; // samples between coefficient updates, linear in between

    enum { BassDb, BassOctaves, TrebleDb, TrebleOctaves };
    using Knobs = std::array<float, 4>;

    // Filters. Signals have the lanes { left, right, unused, unused }

    /** y = x + bass gain * lowpass (x) + treble gain * highpass (x) for the knobs that boost. */
    struct Boosts
    {
        enum { BassRate, BassGain, TrebleRate, TrebleGain, NumCoeffs };
        using Coeffs = std::array<f32x4, NumCoeffs>;
        static bool isFlat (const Knobs& k) { return k[BassDb] <= 0.0f && k[TrebleDb] <= 0.0f; }
        static std::array<float, NumCoeffs> design (const Knobs&, double sampleRate);
        f32x4 tick (f32x4 x, const Coeffs& c);
        f32x4 bass = f32x4::zero(), treble = f32x4::zero();
    };

    /** The inverse of Boosts for the knobs that cut. */
    struct Cuts
    {
        enum { BassRate, BassState, TrebleRate, TrebleState, Input, NumCoeffs };
        using Coeffs = std::array<f32x4, NumCoeffs>;
        static bool isFlat (const Knobs& k) { return k[BassDb] >= 0.0f && k[TrebleDb] >= 0.0f; }
        static std::array<float, NumCoeffs> design (const Knobs&, double sampleRate);
        f32x4 tick (f32x4 x, const Coeffs& c);
        f32x4 bass = f32x4::zero(), treble = f32x4::zero();
    };

    /** Two second-order shelves in series. */
    struct TwoPole
    {
        enum { G, R, D, Band, End, NumCoeffs = 10 }; // of the bass, then of the treble
        using Coeffs = std::array<f32x4, NumCoeffs>;
        static bool isFlat (const Knobs& k) { return Boosts::isFlat (k) && Cuts::isFlat (k); }
        static std::array<float, NumCoeffs> design (const Knobs&, double sampleRate);
        f32x4 tick (f32x4 x, const Coeffs& c);
        f32x4 bass1 = f32x4::zero(), bass2 = f32x4::zero(), treble1 = f32x4::zero(), treble2 = f32x4::zero();
    };

    /** Runs a filter while the knobs move; resets and skips it while it is flat. */
    template <typename Filter>
    struct Stage
    {
        void process (f32x4* x, int n, const Knobs& from, const Knobs& to, double sampleRate);
        void reset() { running = false; }

        bool running = false;
        Filter filter;
        std::array<float, Filter::NumCoeffs> coeffs {}; // at the end of the last block
    };

    bool glide (const Knobs& target, int n);

    double sampleRate = 44100.0;
    FxFade fade, onePoleFade, twoPoleFade;
    bool running = false;
    Knobs knobs {};
    float level = 1.0f; // of the knobs
    Stage<Boosts> boosts;
    Stage<Cuts> cuts;
    Stage<TwoPole> twoPole;
};

} // namespace miguelo
