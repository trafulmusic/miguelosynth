// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt
// Miguelo Synth — stereo half-band resamplers, used by the voice engine and the effects, and a steep end for the band.
//
// Polyphase IIR design: two parallel chains of all-pass sections in z^-2. For the same rejection
// it costs a fraction of a linear-phase FIR and adds only a few samples of delay. Coefficients
// come from the elliptic half-band formulas (Valenzuela & Constantinides, 1983), computed as in
// PolyphaseIir2Designer of the hiir library by Laurent de Soras.
#pragma once

#include "Simd.h"
#include "Types.h"

#include <array>

namespace miguelo
{
namespace halfband
{
constexpr int kMaxPairs = 8; // all-pass sections per branch

/** One 2x stage. The four lanes hold { left even, right even, left odd, right odd } branches. */
struct Stage
{
    std::array<f32x4, (size_t) kMaxPairs> coeff {}, x1 {}, y1 {};
    int pairs = 0;

    /** transition: width of the transition band as a fraction of the higher sample rate. */
    void design (double attenuationDb, double transition);
    void reset();

    MIGUELO_INLINE f32x4 allpass (f32x4 in)
    {
        for (int i = 0; i < pairs; ++i)
        {
            const auto s = (size_t) i;
            const f32x4 out = mulAdd (in - y1[s], coeff[s], x1[s]);
            x1[s] = in;
            y1[s] = out;
            in = out;
        }
        return in;
    }
};
} // namespace halfband

/** Oversampling factor 1, 2 or 4 -> 1. */
class Decimator
{
public:
    void prepare (int factor);
    void reset();
    /** inL/inR hold numOut * factor samples. In and out may be the same buffers. Any numOut >= 0. */
    void process (const float* inL, const float* inR, float* outL, float* outR, int numOut);

private:
    halfband::Stage first, second; // second runs at the lower rate (4x only uses both)
    int factor = 1;
};

/** 1 -> oversampling factor 1, 2 or 4, unity gain. Mirror image of Decimator. */
class Interpolator
{
public:
    void prepare (int factor);
    void reset();
    /** outL/outR receive numIn * factor samples. In and out must not overlap. */
    void process (const float* inL, const float* inR, float* outL, float* outR, int numIn);

private:
    halfband::Stage first, second; // first runs at the lower rate
    int factor = 1;
};

/** Ends the band where hearing ends, at every sample rate: flat up to 20 kHz, 50 dB down from 24 kHz on. For whatever would
    fold the rest down to where it is heard, and sound different in a project at 96 kHz. In place. */
class BandLimiter
{
public:
    static constexpr double kEdgeHz = 20000.0;
    void prepare (double sampleRate); // rates below 42 kHz have no room for it and pass unchanged
    void reset();
    void process (float* left, float* right, int n);

private:
    struct Section { f32x4 b0, b1, a1, a2, s1, s2; }; // lanes: left, right
    std::array<Section, 4> sections {};
    bool active = false;
};

} // namespace miguelo
