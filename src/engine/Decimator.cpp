// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt

#include "Decimator.h"

namespace miguelo
{
namespace halfband
{
namespace
{

double thetaSum (double q, int order, int c, bool sine)
{
    // Rapidly converging theta-function series of the elliptic design
    double acc = 0.0, term = 0.0;
    int i = sine ? 0 : 1;
    double sign = sine ? 1.0 : -1.0;
    do
    {
        const double x = sine ? std::pow (q, i * (i + 1)) * std::sin ((2 * i + 1) * c * kPiD / order)
                              : std::pow (q, i * i) * std::cos (2 * i * c * kPiD / order);
        term = x * sign;
        acc += term;
        sign = -sign;
        ++i;
    }
    while (std::fabs (std::pow (q, sine ? i * (i + 1) : i * i)) > 1.0e-100);
    return acc;
}

} // namespace

void Stage::design (double attenuationDb, double transition)
{
    double k = std::tan ((1.0 - transition * 2.0) * kPiD / 4.0);
    k *= k;
    const double kksqrt = std::pow (1.0 - k * k, 0.25);
    const double e = 0.5 * (1.0 - kksqrt) / (1.0 + kksqrt);
    const double e4 = e * e * e * e;
    const double q = e * (1.0 + e4 * (2.0 + e4 * (15.0 + 150.0 * e4)));

    const double attn = std::pow (10.0, -attenuationDb / 10.0);
    const double a = attn / (1.0 - attn);
    int order = (int) std::ceil (std::log (a * a / 16.0) / std::log (q));
    order = std::max (3, order | 1);

    const int numCoeffs = std::min ((order - 1) / 2, 2 * kMaxPairs);
    order = 2 * numCoeffs + 1;

    // Even-numbered sections go to branch 0, odd-numbered ones to branch 1
    std::array<std::array<float, 2>, (size_t) kMaxPairs> c {};
    for (int i = 0; i < numCoeffs; ++i)
    {
        const double num = thetaSum (q, order, i + 1, true) * std::pow (q, 0.25);
        const double den = thetaSum (q, order, i + 1, false) + 0.5;
        const double ww = (num / den) * (num / den);
        const double x = std::sqrt ((1.0 - ww * k) * (1.0 - ww / k)) / (1.0 + ww);
        c[(size_t) (i / 2)][(size_t) (i % 2)] = (float) ((1.0 - x) / (1.0 + x));
    }

    pairs = (numCoeffs + 1) / 2;
    for (int i = 0; i < pairs; ++i)
    {
        const auto& s = c[(size_t) i];
        coeff[(size_t) i] = f32x4::set (s[0], s[0], s[1], s[1]);
    }

    // With an odd count the last section of branch 1 would be an all-pass with coefficient 0,
    // i.e. one extra z^-1: that is NOT part of the design, so require an even count instead.
    if (numCoeffs % 2 == 1)
        design (attenuationDb + 6.0, transition);
    else
        reset();
}

void Stage::reset()
{
    for (auto& s : x1) s = f32x4::zero();
    for (auto& s : y1) s = f32x4::zero();
}

namespace
{
/** 2 in, 1 out. */
void decimate2 (Stage& st, const float* inL, const float* inR, float* outL, float* outR, int numOut)
{
    for (int i = 0; i < numOut; ++i)
    {
        const f32x4 y = st.allpass (f32x4::set (inL[2 * i + 1], inR[2 * i + 1], inL[2 * i], inR[2 * i]));
        float t[4];
        y.store (t);
        outL[i] = 0.5f * (t[0] + t[2]);
        outR[i] = 0.5f * (t[1] + t[3]);
    }
}

/** 1 in, 2 out. */
void interpolate2 (Stage& st, const float* inL, const float* inR, float* outL, float* outR, int numIn)
{
    for (int i = 0; i < numIn; ++i)
    {
        const f32x4 y = st.allpass (f32x4::set (inL[i], inR[i], inL[i], inR[i]));
        float t[4];
        y.store (t);
        outL[2 * i]     = t[0];
        outR[2 * i]     = t[1];
        outL[2 * i + 1] = t[2];
        outR[2 * i + 1] = t[3];
    }
}

// The stage next to the base rate has to cut between 20 kHz and the first alias (24.1 kHz at a
// 44.1 kHz base rate); the outer 4x stage has two octaves of room.
constexpr double kAttenuationDb = 110.0;
constexpr double kInnerTransition = 0.0465;
constexpr double kOuterTransition = 0.25;
constexpr int kChunk = 64;
} // namespace
} // namespace halfband

//==============================================================================
void Decimator::prepare (int f)
{
    factor = f >= 4 ? 4 : f >= 2 ? 2 : 1;
    first.design (halfband::kAttenuationDb, factor == 4 ? halfband::kOuterTransition : halfband::kInnerTransition);
    second.design (halfband::kAttenuationDb, halfband::kInnerTransition);
    reset();
}

void Decimator::reset()
{
    first.reset();
    second.reset();
}

void Decimator::process (const float* inL, const float* inR, float* outL, float* outR, int numOut)
{
    if (factor == 1)
    {
        for (int i = 0; i < numOut; ++i) { outL[i] = inL[i]; outR[i] = inR[i]; }
        return;
    }
    if (factor == 2)
    {
        halfband::decimate2 (first, inL, inR, outL, outR, numOut);
        return;
    }
    while (numOut > 0)
    {
        float tl[2 * halfband::kChunk], tr[2 * halfband::kChunk];
        const int n = std::min (numOut, halfband::kChunk);
        halfband::decimate2 (first, inL, inR, tl, tr, 2 * n);
        halfband::decimate2 (second, tl, tr, outL, outR, n);
        inL += 4 * n; inR += 4 * n; outL += n; outR += n; numOut -= n;
    }
}

//==============================================================================
void Interpolator::prepare (int f)
{
    factor = f >= 4 ? 4 : f >= 2 ? 2 : 1;
    first.design (halfband::kAttenuationDb, halfband::kInnerTransition);
    second.design (halfband::kAttenuationDb, halfband::kOuterTransition);
    reset();
}

void Interpolator::reset()
{
    first.reset();
    second.reset();
}

void Interpolator::process (const float* inL, const float* inR, float* outL, float* outR, int numIn)
{
    if (factor == 1)
    {
        for (int i = 0; i < numIn; ++i) { outL[i] = inL[i]; outR[i] = inR[i]; }
        return;
    }
    if (factor == 2)
    {
        halfband::interpolate2 (first, inL, inR, outL, outR, numIn);
        return;
    }
    while (numIn > 0)
    {
        float tl[2 * halfband::kChunk], tr[2 * halfband::kChunk];
        const int n = std::min (numIn, halfband::kChunk);
        halfband::interpolate2 (first, inL, inR, tl, tr, n);
        halfband::interpolate2 (second, tl, tr, outL, outR, 2 * n);
        inL += n; inR += n; outL += 4 * n; outR += 4 * n; numIn -= n;
    }
}

//==============================================================================
/** Elliptic, 8th order: 0.01 dB of ripple up to the edge, 50 dB down from 1.2 times the edge on. The bilinear
    transform puts the edge of the prototype below, (s^2 + zero) / (s^2 + b s + c) at s = i, where it belongs. */
void BandLimiter::prepare (double sampleRate)
{
    active = sampleRate > 2.1 * kEdgeHz;
    reset();
    if (! active) return;

    constexpr double prototype[4][3] { { 1.420483569, 0.079674205, 1.094277759 }, { 1.716424639, 0.306711652, 1.014283948 },
                                       { 3.080271418, 0.738099263, 0.816717929 }, { 20.954910837, 1.297608434, 0.549637738 } };
    const double w = std::tan (kPiD * kEdgeHz / sampleRate);
    for (size_t i = 0; i < sections.size(); ++i)
    {
        const auto [zero, b, c] = prototype[i];
        const double scale = 1.0 / (1.0 + w * (b + w * c)), level = scale * c / zero; // unity gain for the lows
        sections[i].b0 = f32x4::set1 ((float) (level * (1.0 + w * w * zero)));
        sections[i].b1 = f32x4::set1 ((float) (level * 2.0 * (w * w * zero - 1.0)));
        sections[i].a1 = f32x4::set1 ((float) (scale * 2.0 * (w * w * c - 1.0)));
        sections[i].a2 = f32x4::set1 ((float) (scale * (1.0 + w * (w * c - b))));
    }
}

void BandLimiter::reset()
{
    for (auto& s : sections) s.s1 = s.s2 = f32x4::zero();
}

void BandLimiter::process (float* left, float* right, int n)
{
    if (! active) return;
    for (int i = 0; i < n; ++i)
    {
        f32x4 x = f32x4::set (left[i], right[i], 0.0f, 0.0f);
        for (auto& s : sections)
        {
            const f32x4 y = mulAdd (s.b0, x, s.s1);
            s.s1 = mulAdd (s.b1, x, s.s2) - s.a1 * y;
            s.s2 = s.b0 * x - s.a2 * y;
            x = y;
        }
        alignas (16) float out[4];
        x.store (out);
        left[i] = out[0];
        right[i] = out[1];
    }
}

} // namespace miguelo
