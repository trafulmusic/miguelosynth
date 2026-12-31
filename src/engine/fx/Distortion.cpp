// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt

#include "Distortion.h"

namespace miguelo
{
namespace
{
constexpr double kGlideSeconds = 0.008;      // amount and mix
constexpr double kTypeFadeSeconds = 0.015;
constexpr double kDcBlockerHz = 5.0;
constexpr float kWetGain = 0.70710678f;      // of every type; the three curves add up to 12 dB at low amounts

/** Share of the way that a one-pole covers in the given number of samples. */
float onePole (double samples, double tauSeconds, double sampleRate) { return 1.0f - (float) std::exp (-samples / (tauSeconds * sampleRate)); }

MIGUELO_INLINE f32x4 splat (float x) { return f32x4::set1 (x); }

//==============================================================================
// Curves. Sampled at 4x, a strongly driven curve would still alias at -30 dB. Each function below
// returns instead the exact MEAN of its curve f while the input moves in a straight line from a to b,
// (F (b) - F (a)) / (b - a) with F' = f, arranged so that nothing cancels in float32. Those means,
// two per oversampled sample, are then merged by kMergeFir.

/** Bits of a float and back; the compiler turns this into a register move. */
MIGUELO_INLINE u32x4 toBits (f32x4 x)
{
    float f[4];
    uint32_t u[4];
    x.store (f);
    std::memcpy (u, f, sizeof (u));
    return u32x4::load (u);
}
MIGUELO_INLINE f32x4 fromBits (u32x4 x)
{
    float f[4];
    uint32_t u[4];
    x.store (u);
    std::memcpy (f, u, sizeof (f));
    return f32x4::load (f);
}

MIGUELO_INLINE f32x4 roundToInteger (f32x4 x) // |x| < 2^22
{
    const f32x4 magic = splat (12582912.0f); // 1.5 * 2^23: no bits left for the fraction
    return (x + magic) - magic;
}

/** f = (|x| + x^2) / (1 + |x| + x^2) with the sign of x,  F = |x| - 2/sqrt3 * atan (sqrt3 |x| / (2 + |x|)).
    With A = |a|, B = |b|, e = A + B + 2 A B and t = sqrt3 (B - A) / (2 + e) the mean becomes
    (a + b) / (A + B) * (e + 2 (1 - atan t / t)) / (2 + e), and 1 - atan t / t is a smooth function of t^2 <= 3. */
MIGUELO_INLINE f32x4 saturatorMean (f32x4 a, f32x4 b)
{
    const f32x4 xa = abs (a), xb = abs (b), sum = xa + xb + splat (1.0e-20f);
    const f32x4 e = mulAdd (xa * xb, splat (2.0f), sum), scale = splat (1.0f) / (e + splat (2.0f));
    const f32x4 r = (xb - xa) * scale, z = 3.0f * r * r;
    const f32x4 p = z * mulAdd (mulAdd (z, splat (0.0303507f), splat (0.25706862f)), z, splat (0.33333316f)); // error 2e-7
    const f32x4 q = mulAdd (mulAdd (mulAdd (z, splat (0.0359335f), splat (0.48546668f)), z, splat (1.37117566f)), z, splat (1.0f));
    return (a + b) / (sum * q) * (scale * mulAdd (e, q, p + p)); // in this order without denormals
}

/** f = x / (1 + x^2 / 4),  F = 2 ln (1 + x^2 / 4).
    With z = (B^2 - A^2) / (1 + A^2) >= 0, where A is the smaller and B the larger one of |a / 2| and
    |b / 2|, the mean becomes (a + b) / 2 / (1 + A^2) * ln (1 + z) / z. */
MIGUELO_INLINE f32x4 folderMean (f32x4 a, f32x4 b)
{
    a *= splat (0.5f);
    b *= splat (0.5f);
    const f32x4 one = splat (1.0f), two = splat (2.0f), xa = abs (a), xb = abs (b), low = min (xa, xb), high = max (xa, xb);
    const f32x4 scale = one / mulAdd (low, low, one), z = (high - low) * (high + low) * scale;

    // 1 + z = m * 2^n with 1 <= m < 2;  ln m = 2 atanh s,  s = (m - 1) / (m + 1)
    const f32x4 small = z < one;
    const u32x4 bits = toBits (z + one);
    const f32x4 n = select (small, f32x4::zero(), bits.shr (23).toFloatSigned() - splat (127.0f));
    const f32x4 mantissa = fromBits ((bits & u32x4::set1 (0x007fffffu)) + u32x4::set1 (0x3f800000u));
    const f32x4 above = select (small, z, mantissa - one), below = above + two, s = above / below, s2 = s * s;
    f32x4 series = mulAdd (s2, splat (0.28024466f), splat (0.2799914f)); // 2 atanh (s) / s, error 1e-8
    series = mulAdd (series, s2, splat (0.40021699f));
    series = mulAdd (series, s2, splat (0.66666413f));
    series = mulAdd (series, s2, two);
    const f32x4 numerator = select (small, series, mulAdd (n, splat (0.69314718f), s * series)); // over z the small s would cancel
    return (a + b) * scale * numerator / select (small, below, z);
}

/** Curves with corners need an interval: ends that are (nearly) equal are moved apart, inaudibly. */
MIGUELO_INLINE void separate (f32x4& a, f32x4& b)
{
    const f32x4 half = mulAdd (abs (a), splat (0.5e-6f), splat (0.5e-5f)), middle = 0.5f * (a + b);
    const f32x4 tooClose = abs (b - a) < 2.0f * half;
    a = select (tooClose, middle - half, a);
    b = select (tooClose, middle + half, b);
}

/** f = x limited to +-1,  F = |x| + c^2 / 2 - c with c = min (|x|, 1). */
MIGUELO_INLINE f32x4 clipperMean (f32x4 a, f32x4 b)
{
    separate (a, b);
    const f32x4 one = splat (1.0f), xa = abs (a), xb = abs (b), ca = min (xa, one), cb = min (xb, one);
    return ((xb - xa) + (cb - ca) * (0.5f * (ca + cb) - one)) / (b - a);
}

/** f = x rounded to an integer = x - r with |r| <= 0.5,  F = (x^2 - r^2) / 2. */
MIGUELO_INLINE f32x4 quantiserMean (f32x4 a, f32x4 b)
{
    separate (a, b);
    const f32x4 ra = a - roundToInteger (a), rb = b - roundToInteger (b);
    return 0.5f * ((a + b) - (rb - ra) * (rb + ra) / (b - a));
}

/** Merges the means into oversampled samples. Flat within 0.012 dB up to 20 kHz, the losses of the
    interpolated points and of the means included; -84 dB where an alias would land below 20 kHz. */
constexpr float kMergeFir[8] { -0.0272849f, -0.0451636f, 0.1340890f, 0.4377082f, 0.4377082f, 0.1340890f, -0.0451636f, -0.0272849f };

//==============================================================================
/** output = gain * f (drive * input) for a curve f with slope 1 at 0 and a maximum of 1. */
struct Drive { float drive, gain; };

Drive driveFor (float amount)
{
    const float clean = (1.0f - amount) * (1.0f - amount);
    return { 0.25f + 50.0f * amount * amount * amount, kWetGain * (1.0f + 3.0f * clean * clean) };
}

/** Steps of the quantiser per unit of its range of +-64/3. */
float quantiserResolution (float amount) { return std::exp2 (12.5f - 10.0f * amount); }
float quantiserStep (float amount)       { return 64.0f / 3.0f / quantiserResolution (amount); }

/** The steps are counted from the bottom of the range, so silence can lie anywhere within one. It does
    not come too close to an edge here, where the faintest noise would switch between two steps. */
float quantiserZero (float amount)
{
    const float steps = quantiserResolution (amount);
    return std::clamp (steps - std::round (steps), -0.47f, 0.47f);
}

float holdRate (float amount) { return 88200.0f * std::exp2 (-12.0f * amount); }

//==============================================================================
/** Linear movement of a parameter along the cells of a block, four at a time. */
struct Ramp
{
    f32x4 value, step;

    Ramp (float from, float to, int numCells)
    {
        const float d = (to - from) / (float) numCells;
        value = f32x4::set (from + 0.5f * d, from + 1.5f * d, from + 2.5f * d, from + 3.5f * d);
        step = splat (4.0f * d);
    }
    MIGUELO_INLINE f32x4 next()
    {
        const f32x4 v = value;
        value += step;
        return v;
    }
};

/** out = f (point before, point after) for every cell. */
template <typename Function>
MIGUELO_INLINE void forEachCell (const float* points, float* out, int numCells, Function f)
{
    for (int i = 0; i < numCells; i += 4) f (f32x4::load (points + i), f32x4::load (points + i + 1)).store (out + i);
}

template <typename Mean>
void renderDrive (const float* points, float* out, int numCells, const Drive& from, const Drive& to, Mean mean)
{
    Ramp drive (from.drive, to.drive, numCells), gain (from.gain, to.gain, numCells);
    forEachCell (points, out, numCells, [&] (f32x4 a, f32x4 b)
    {
        const f32x4 d = drive.next();
        return gain.next() * mean (a * d, b * d);
    });
}

void renderQuantiser (const float* points, float* out, int numCells, float fromStep, float toStep, float fromZero, float toZero)
{
    Ramp step (fromStep, toStep, numCells), zero (fromZero, toZero, numCells);
    forEachCell (points, out, numCells, [&] (f32x4 a, f32x4 b)
    {
        const f32x4 s = step.next(), inverse = splat (1.0f) / s, shift = zero.next();
        return s * kWetGain * quantiserMean (mulAdd (a, inverse, shift), mulAdd (b, inverse, shift));
    });
}

/** Moves from a to b, which also receives the result. */
void crossfade (const float* a, float* b, int numCells, float from, float to)
{
    Ramp position (from, to, numCells);
    for (int i = 0; i < numCells; i += 4)
    {
        const f32x4 x = f32x4::load (a + i);
        (x + position.next() * (f32x4::load (b + i) - x)).store (b + i);
    }
}
} // namespace

//==============================================================================
void Distortion::prepare (double newSampleRate)
{
    sampleRate = newSampleRate;
    oversampling = sampleRate < 88000.0 ? 4 : 2;
    limiter.prepare (sampleRate);
    up.prepare (oversampling);
    down.prepare (oversampling);
    fade.prepare (sampleRate);
    blockerCoeff = onePole (1.0, 1.0 / (kTwoPiD * kDcBlockerHz), sampleRate);
    reset();
}

void Distortion::reset()
{
    fade.reset();
    running = false;
}

void Distortion::start (const DistortionSettings& s)
{
    running = true;
    controls = { s.amount, s.mix, quantiserZero (s.amount) };
    type = s.type;
    holdPhase = 1.0f;
    limiter.reset();
    up.reset();
    down.reset();
    offset.fill (0.0f);
    for (auto& c : lastInputs) c.fill (0.0f);
    for (auto& c : lastCells) c.fill (0.0f);
}

void Distortion::process (float* left, float* right, int n, const DistortionSettings& s)
{
    if (! fade.begin (s.on))
    {
        running = false;
        return;
    }
    if (! running) start (s);

    while (n > 0)
    {
        const int block = std::min (n, kBlock);
        processBlock (left, right, block, s);
        left += block;
        right += block;
        n -= block;
    }
}

/** Where the controls will be after n samples. */
Distortion::Controls Distortion::advance (int n, const DistortionSettings& s) const
{
    const float coeff = onePole (n, kGlideSeconds, sampleRate);
    return { lerp (controls.amount, s.amount, coeff), lerp (controls.mix, s.mix, coeff), lerp (controls.zero, quantiserZero (s.amount), coeff),
             std::min (1.0f, controls.typeFade + (float) (n / (kTypeFadeSeconds * sampleRate))) };
}

void Distortion::processBlock (float* left, float* right, int n, const DistortionSettings& s)
{
    if (s.type != type && controls.typeFade >= 1.0f)
    {
        previousType = type;
        type = s.type;
        controls.typeFade = 0.0f;
        if (type == DistType::Decimate) holdPhase = 1.0f;
    }
    const Controls next = advance (n, s);
    const int numPoints = n * oversampling, numCells = 2 * numPoints;

    Stereo<kBlock> in;
    std::copy_n (left, n, in[0].begin());
    std::copy_n (right, n, in[1].begin());
    limiter.process (in[0].data(), in[1].data(), n);
    Oversampled os;
    up.process (in[0].data(), in[1].data(), os[0].data(), os[1].data(), n);
    Points points;
    interpolate (os, points, numPoints);

    Cells wet, other;
    render (type, points, wet, numCells, next);
    if (controls.typeFade < 1.0f)
    {
        render (previousType, points, other, numCells, next);
        for (size_t c = 0; c < 2; ++c) crossfade (other[c].data(), wet[c].data(), numCells, controls.typeFade, next.typeFade);
    }
    for (size_t c = 0; c < 2; ++c)
    {
        forEachCell (points[c].data(), other[c].data(), numCells, [] (f32x4 a, f32x4 b) { return 0.5f * (a + b); }); // dry
        crossfade (other[c].data(), wet[c].data(), numCells, controls.mix, next.mix);
    }
    controls = next;

    merge (wet, os, numPoints);
    down.process (os[0].data(), os[1].data(), os[0].data(), os[1].data(), n);

    float* const io[2] { left, right };
    for (int i = 0; i < n; ++i)
    {
        const float on = fade.next();
        for (size_t c = 0; c < 2; ++c)
        {
            const float y = os[c][(size_t) i] - offset[c];
            offset[c] += blockerCoeff * y;
            io[c][i] += on * (y - io[c][i]);
        }
    }
}

/** Cubic midpoints between the oversampled samples; everything comes out one of them later. */
void Distortion::interpolate (const Oversampled& in, Points& out, int numPoints)
{
    for (size_t c = 0; c < 2; ++c)
    {
        std::array<float, (size_t) (kInterpolatorHistory + kMaxPoints)> x;
        std::copy (lastInputs[c].begin(), lastInputs[c].end(), x.begin());
        std::copy_n (in[c].begin(), numPoints, x.begin() + kInterpolatorHistory);
        std::copy_n (x.begin() + numPoints, kInterpolatorHistory, lastInputs[c].begin());

        float* p = out[c].data();
        p[0] = x[1];
        for (size_t i = 0; i < (size_t) numPoints; ++i)
        {
            p[2 * i + 1] = (9.0f / 16.0f) * (x[i + 1] + x[i + 2]) - (1.0f / 16.0f) * (x[i] + x[i + 3]);
            p[2 * i + 2] = x[i + 2];
        }
    }
}

/** From cells back to oversampled samples. */
void Distortion::merge (const Cells& in, Oversampled& out, int numPoints)
{
    const f32x4 fir0 = f32x4::load (kMergeFir), fir1 = f32x4::load (kMergeFir + 4);
    for (size_t c = 0; c < 2; ++c)
    {
        std::array<float, (size_t) (kMergeHistory + kMaxCells)> x;
        std::copy (lastCells[c].begin(), lastCells[c].end(), x.begin());
        std::copy_n (in[c].begin(), 2 * numPoints, x.begin() + kMergeHistory);
        std::copy_n (x.begin() + 2 * numPoints, kMergeHistory, lastCells[c].begin());
        for (int i = 0; i < numPoints; ++i)
            out[c][(size_t) i] = mulAdd (fir0, f32x4::load (x.data() + 2 * i), fir1 * f32x4::load (x.data() + 2 * i + 4)).sum();
    }
}

/** One type over a block in which the controls move to the given ones. */
void Distortion::render (DistType t, const Points& in, Cells& out, int numCells, const Controls& to)
{
    if (t == DistType::Decimate)
    {
        renderHold (in, out, numCells, to.amount);
        return;
    }
    const Drive from = driveFor (controls.amount), towards = driveFor (to.amount);
    for (size_t c = 0; c < 2; ++c)
    {
        const float* const x = in[c].data();
        float* const y = out[c].data();
        switch (t)
        {
            case DistType::Foldback:
                renderDrive (x, y, numCells, from, towards, [] (f32x4 a, f32x4 b) { return folderMean (a, b); });
                break;
            case DistType::Clip:
                renderDrive (x, y, numCells, from, towards, [] (f32x4 a, f32x4 b) { return clipperMean (a, b); });
                break;
            case DistType::BitCrush:
                renderQuantiser (x, y, numCells, quantiserStep (controls.amount), quantiserStep (to.amount), controls.zero, to.zero);
                break;
            default:
                renderDrive (x, y, numCells, from, towards, [] (f32x4 a, f32x4 b) { return saturatorMean (a, b); });
                break;
        }
    }
}

/** Sample and hold at any rate: every cell gets the exact mean of the held signal, so that the steps
    can fall anywhere between two samples. */
void Distortion::renderHold (const Points& in, Cells& out, int numCells, float toAmount)
{
    const float cellSeconds = (float) (0.5 / (oversampling * sampleRate));
    // Not more than one: below 11 kHz, as headsets have it, the cells are longer than the shortest hold
    const auto holdsAt = [cellSeconds] (float amount) { return std::min (1.0f, holdRate (amount) * cellSeconds); };
    float holdsPerCell = holdsAt (controls.amount);
    const float rateStep = (holdsAt (toAmount) - holdsPerCell) / (float) numCells;

    for (size_t i = 0; i < (size_t) numCells; ++i)
    {
        holdsPerCell += rateStep;
        const float phase = holdPhase + holdsPerCell;
        if (phase < 1.0f)
        {
            out[0][i] = kWetGain * held[0];
            out[1][i] = kWetGain * held[1];
            holdPhase = phase;
            continue;
        }
        const float before = (1.0f - holdPhase) / holdsPerCell; // share of the cell that keeps the old value
        for (size_t c = 0; c < 2; ++c)
        {
            const float sample = lerp (in[c][i], in[c][i + 1], before);
            out[c][i] = kWetGain * lerp (sample, held[c], before);
            held[c] = sample;
        }
        holdPhase = phase - 1.0f;
    }
}

} // namespace miguelo
