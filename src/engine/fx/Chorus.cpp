// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt

#include "Chorus.h"

namespace miguelo
{
namespace
{
constexpr double kMinCentreMs = 1.0, kMaxCentreMs = 40.0;
constexpr float  kFeedbackTrim = 0.85f;
constexpr double kLoopLowPassHz = 30000.0;   // takes 0.3 dB at 10 kHz off every round
constexpr double kLoopHighPassHz = 20.0;     // no build-up of DC
constexpr float  kLoopCeiling = 8.0f;
constexpr float  kSilence = 1.0e-5f;         // -100 dBFS
constexpr float  kSlowGlideMs = 45.0f;       // delay, rate and depth: limits the pitch bend of a jump
constexpr float  kFastGlideMs = 5.0f;        // gains

float onePole (double hz, double rate) { return 1.0f - (float) std::exp (-kTwoPiD * hz / rate); }
}

double Chorus::swingMs (double delayMs, double rateHz, double depth)
{
    const double slower = std::max (0.0, 1.0 - 0.1076 * std::log (rateHz / 0.013)), square = depth * depth;
    return std::min (kFullSwingMs * square * square * slower, kMaxSwing * delayMs);
}

void Chorus::prepare (double newSampleRate)
{
    sampleRate = newSampleRate;
    oversampling = sampleRate < 88000.0 ? 2 : 1;
    internalRate = sampleRate * oversampling;
    up.prepare (oversampling);
    down.prepare (oversampling);
    fade.prepare (sampleRate);
    intake.prepare (internalRate);

    const int longest = (int) (0.001 * (kSecondTap + kMaxSwing) * kMaxCentreMs * internalRate) + 1;
    size = 1024;
    while (size < longest + kTaps) size *= 2;
    memory.assign ((size_t) (2 * (size + kTaps)), 0.0f);

    for (int i = 0; i < kNumGlides; ++i) glides[(size_t) i].prepare (sampleRate / kSegment, i <= Depth ? kSlowGlideMs : kFastGlideMs);
    lowCoeff = onePole (kLoopLowPassHz, internalRate);
    highCoeff = onePole (kLoopHighPassHz, internalRate);
    reset();
}

void Chorus::reset()
{
    clearState();
    fade.reset();
    intake.reset();
    filled = size; // nothing was sounding: no need to wait for the lines
    cleared = false;
}

void Chorus::clearState()
{
    up.reset();
    down.reset();
    std::fill (memory.begin(), memory.end(), 0.0f);
    low = high = loudest = f32x4::zero();
    lfoPhase = 0.0;
    pos = remaining = silentFor = filled = 0;
    intake.reset();
    intake.begin (false); // the lines fill from zero, or the first sample would echo as a click
    snap = cleared = true;
}

bool Chorus::isPrimed() const { return filled >= (int) reach + kTaps; }

//==============================================================================
/** Eight-point Lagrange interpolation of the four taps at once. At 88.2 kHz it loses 0.01 dB at
    15 kHz on average, so a moving tap sounds as bright as the dry signal. */
MIGUELO_INLINE f32x4 Chorus::readTaps()
{
    float delay[4], fraction[4];
    sweep.value.store (delay);
    sweep.value += sweep.slope;
    sweep.slope += sweep.curve;

    f32x4 a[4], b[4]; // the eight points of each tap, oldest first
    for (int k = 0; k < 4; ++k)
    {
        const int whole = (int) delay[k];
        fraction[k] = 1.0f - (delay[k] - (float) whole);
        const int oldest = (pos - sweep.whole[(size_t) k] - whole - kTaps / 2) & (size - 1);
        const float* points = memory.data() + (k & 1) * (size + kTaps) + oldest;
        a[k] = f32x4::load (points);
        b[k] = f32x4::load (points + 4);
    }
    transpose (a[0], a[1], a[2], a[3]);
    transpose (b[0], b[1], b[2], b[3]);

    // Points at -3..4, x in 0..1 between a[3] and b[0]. The points at m and 1 - m share the product of
    // all other pairs, and (x + n - 1) (x - n) = q - n (n - 1) with q = x^2 - x.
    const auto c = [] (float value) { return f32x4::set1 (value); };
    const f32x4 x = f32x4::load (fraction), q = x * x - x;
    const f32x4 q2 = q - c (2.0f), q6 = q - c (6.0f), q12 = q - c (12.0f), q6q12 = q6 * q12;
    const f32x4 pair1 = a[3] + x * (b[0] - a[3]);
    const f32x4 pair2 = (x + c (1.0f)) * b[1] - (x - c (2.0f)) * a[2];
    const f32x4 pair3 = (x + c (2.0f)) * b[2] - (x - c (3.0f)) * a[1];
    const f32x4 pair4 = (x + c (3.0f)) * b[3] - (x - c (4.0f)) * a[0];
    return q * (q6q12 * pair2 * (1.0f / 240.0f) - q2 * q12 * pair3 * (1.0f / 720.0f) + q2 * q6 * pair4 * (1.0f / 5040.0f))
         - q2 * q6q12 * pair1 * (1.0f / 144.0f);
}

MIGUELO_INLINE void Chorus::writeLines (float left, float right)
{
    float* a = memory.data();
    float* b = a + size + kTaps;
    a[pos] = left;
    b[pos] = right;
    if (pos < kTaps)
    {
        a[pos + size] = left;
        b[pos + size] = right;
    }
    pos = (pos + 1) & (size - 1);
}

//==============================================================================
void Chorus::trackSilence()
{
    float peaks[4];
    loudest.store (peaks);
    loudest = f32x4::zero();
    const bool silent = std::max ({ peaks[0], peaks[1], peaks[2], peaks[3] }) < kSilence;
    silentFor = silent ? std::min (silentFor + kSegment * oversampling, size) : 0;
}

/** Lays a parabola through the exact delays at the start, middle and end of the segment. */
void Chorus::startSweep (double newCentre, double newSwing, double cycles)
{
    if (snap)
    {
        centre = newCentre;
        swing = newSwing;
    }
    double at[3][4];
    for (int t = 0; t < 3; ++t)
    {
        const double part = 0.5 * t, angle = kTwoPiD * (lfoPhase + part * cycles);
        const double middle = centre + part * (newCentre - centre), amount = swing + part * (newSwing - swing);
        const double sine = amount * std::sin (angle), cosine = amount * std::cos (angle);
        at[t][0] = middle + sine;
        at[t][1] = middle + cosine;
        at[t][2] = kSecondTap * middle + std::sqrt (0.5) * (cosine - sine); // sine at + 135 degrees
        at[t][3] = kSecondTap * middle + std::sqrt (0.5) * (cosine + sine); // at + 45 degrees
    }
    centre = newCentre;
    swing = newSwing;
    lfoPhase += cycles;
    lfoPhase -= std::floor (lfoPhase);

    const double length = kSegment * oversampling;
    float value[4], slope[4], curve[4];
    for (int k = 0; k < 4; ++k)
    {
        const double a = at[0][k], b = at[1][k], c = at[2][k];
        const double linear = (4.0 * b - 3.0 * a - c) / length, square = 2.0 * (a - 2.0 * b + c) / (length * length);
        const int whole = (int) std::min ({ a, b, c }) - 1; // keeps value small and positive
        sweep.whole[(size_t) k] = whole;
        value[k] = (float) (a - whole);
        slope[k] = (float) (linear + square);
        curve[k] = (float) (2.0 * square);
    }
    sweep.value = f32x4::load (value);
    sweep.slope = f32x4::load (slope);
    sweep.curve = f32x4::load (curve);
}

void Chorus::startGains (float feedback, float width, float dual, float mix)
{
    const float quarter = 0.5f * kPi * mix, wet = std::sin (quarter) / (1.0f + kFeedbackTrim * feedback);
    const float first = 1.0f + (kDualLevel - 1.0f) * dual, second = kDualLevel * dual; // the taps of a channel
    const float own = 0.5f * (1.0f + width) * wet, other = 0.5f * (1.0f - width) * wet;
    const float loopFirst = kMaxLoopGain * feedback / (1.0f + dual), loopSecond = loopFirst * dual;

    const float inverseLength = 1.0f / (float) (kSegment * oversampling);
    dry.start (std::cos (quarter), inverseLength, snap);
    toLeft.start (f32x4::set (own * first, other * first, own * second, other * second), inverseLength, snap);
    toRight.start (f32x4::set (other * first, own * first, other * second, own * second), inverseLength, snap);
    toLoop.start (f32x4::set (loopFirst, loopFirst, loopSecond, loopSecond), inverseLength, snap);
}

void Chorus::startSegment (const ChorusSettings& s)
{
    // Asked before looking at the segment that just ended: a sound that began in it, together with these
    // settings (program change plus note), must not start with a swoop either.
    snap = snap || silentFor == size;
    trackSilence();

    const float targets[kNumGlides] { std::clamp (s.delayMs, (float) kMinCentreMs, (float) kMaxCentreMs), std::log2 (std::max (0.001f, s.rateHz)),
                                      s.depth, s.feedback, s.width, s.dual ? 1.0f : 0.0f, s.mix };
    float v[kNumGlides];
    for (int i = 0; i < kNumGlides; ++i)
    {
        auto& glide = glides[(size_t) i];
        if (snap) glide.snap (targets[i]);
        v[i] = glide.next (targets[i]);
    }

    const double rate = std::exp2 ((double) v[Rate]);
    startSweep (0.001 * internalRate * v[Delay], 0.001 * internalRate * swingMs (v[Delay], rate, v[Depth]), rate * kSegment / sampleRate);
    startGains (v[Feedback], v[Width], v[Dual], v[Mix]);
    reach = centre * (v[Dual] > 0.0f ? kSecondTap : 1.0) + swing;
    snap = false;
    remaining = kSegment;
}

void Chorus::render (float* left, float* right, int n)
{
    float l[2 * kSegment], r[2 * kSegment];
    up.process (left, right, l, r, n);
    const f32x4 one = f32x4::set1 (1.0f);
    for (int i = 0; i < n * oversampling; ++i)
    {
        const f32x4 taps = readTaps();

        float back[4], in[4];
        (taps * toLoop.advance()).store (back);
        low += (f32x4::set (back[0] + back[2], back[1] + back[3], 0.0f, 0.0f) - low) * lowCoeff;
        const f32x4 limited = low / sqrt (one + low * low * (1.0f / (kLoopCeiling * kLoopCeiling)));
        high += (limited - high) * highCoeff;
        const f32x4 written = f32x4::set (l[i], r[i], 0.0f, 0.0f) * intake.next() + (limited - high);
        loudest = max (loudest, abs (written));
        written.store (in);
        writeLines (in[0], in[1]);

        const float dryGain = dry.advance();
        l[i] = dryGain * l[i] + (toLeft.advance() * taps).sum();
        r[i] = dryGain * r[i] + (toRight.advance() * taps).sum();
    }
    down.process (l, r, l, r, n);
    for (int i = 0; i < n; ++i)
    {
        const float f = fade.next();
        left[i] += f * (l[i] - left[i]);
        right[i] += f * (r[i] - right[i]);
    }
}

void Chorus::process (float* left, float* right, int n, const ChorusSettings& settings)
{
    if (! fade.begin (settings.on && isPrimed()) && ! settings.on)
    {
        if (! cleared) clearState();
        return;
    }
    cleared = false;
    intake.begin (true);
    while (n > 0)
    {
        if (remaining == 0) startSegment (settings);
        const int m = std::min (n, remaining);
        render (left, right, m);
        filled = std::min (filled + m * oversampling, size);
        left += m;
        right += m;
        n -= m;
        remaining -= m;
    }
}

} // namespace miguelo
