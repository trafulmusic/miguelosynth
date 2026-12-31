// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt

#include "Phaser.h"

#include <complex>

namespace miguelo
{
namespace
{
constexpr float  kGlideMs = 5.0f;
constexpr double kSettleSeconds = 0.003;
constexpr float  kModelRate = 88200.0f;      // one sample of it is the delay in the loops
constexpr float  kBendHz = 8000.0f;
constexpr float  kLeakHz = 3.0f;             // stages below that leak, or they would hold an offset for minutes

/** The chain is mixed in a little lower with feedback, which contains the peaks. */
float wetGain (float mix, float loopGain) { return mix * std::pow (1.0f - loopGain, 0.75f); }

/** Common gain that keeps the level of white noise: H is a power series in A, and the average of |H|^2 over a
    full circle of A is the sum of its squared coefficients. */
float levelGain (float wet, float loopGain)
{
    const float w2 = wet * wet, k2 = loopGain * loopGain, q = 1.0f / (1.0f - k2);
    return 1.0f / std::sqrt (1.0f + w2 * q * (4.0f + q * (4.0f * wet * loopGain + w2 * q * (1.0f + k2))));
}
}

void Phaser::prepare (double newSampleRate)
{
    sampleRate = newSampleRate;
    oversampling = sampleRate < 88000.0 ? 2 : 1;
    internalRate = (float) (sampleRate * oversampling);
    loopDelay = std::clamp ((int) std::lround (internalRate / kModelRate), 1, (int) chain.size());
    bend = std::tan (kPi * kBendHz / internalRate) / std::tan (kPi * kBendHz / kModelRate);
    up.prepare (oversampling);
    down.prepare (oversampling);
    fade.prepare (sampleRate);
    for (auto& g : glides) g.prepare (sampleRate / kSegment, kGlideMs);
    reset();
}

void Phaser::reset()
{
    clearState();
    fade.reset();
    settling = 0; // nothing was sounding: no need to hide the start
    cleared = false;
}

void Phaser::clearState()
{
    up.reset();
    down.reset();
    states.fill (f32x4::zero());
    chain.fill (f32x4::zero());
    out = f32x4::zero();
    dryLeft = dryRight = 0.0f;
    lfoPhase = 0.0;
    remaining = 0;
    settling = (int) (kSettleSeconds * sampleRate);
    snap = cleared = true;
}

//==============================================================================
/** First-order all-pass (c + z^-1) / (1 + c z^-1), turned by 90 degrees at 2^octave Hz. The bilinear transform
    bends its curve near the top of the spectrum, differently at every sample rate. The stages above 8 kHz are
    therefore tuned so that at 8 kHz they always have the bend that belongs to kModelRate. */
float Phaser::coefficient (float octave) const
{
    const float hz = std::min (std::exp2 (octave), kMaxStageHz);
    const float t = hz < kBendHz ? std::tan (kPi * hz / internalRate) : bend * std::tan (kPi * hz / kModelRate);
    return (t - 1.0f) / (t + 1.0f);
}

void Phaser::startSegment (const PhaserSettings& s)
{
    const float targets[kNumGlides] { std::log2 (std::max (1.0e-3f, s.centerHz)), kSpreadOctaves * s.spread, kSpreadOctaves * s.lrOffset, s.width,
                                      kSweepOctaves * s.lfoGain, kMaxLoopGain * s.feedback, s.mix };
    float v[kNumGlides];
    for (int i = 0; i < kNumGlides; ++i)
    {
        auto& glide = glides[(size_t) i];
        if (snap) glide.snap (targets[i]);
        v[i] = glide.next (targets[i]);
    }

    lfoPhase += (double) s.rateHz * kSegment / sampleRate;
    lfoPhase -= std::floor (lfoPhase);
    const float centre = v[Centre] + v[Sweep] * (float) std::sin (kTwoPiD * lfoPhase);

    const float inverseLength = 1.0f / (float) (kSegment * oversampling);
    const auto keepAt = [this] (float octave) { return 1.0f - 2.0f * kPi * std::max (0.0f, kLeakHz - std::exp2 (octave)) / internalRate; };
    for (int pair = 0; pair < 3; ++pair)
    {
        const float octave = centre + (float) (pair - 1) * v[Spread];
        const float l = coefficient (octave), r = coefficient (octave + v[Offset]);
        stages[(size_t) pair].start (f32x4::set (l, r, l, r), inverseLength, snap);
        const float keepL = keepAt (octave), keepR = keepAt (octave + v[Offset]);
        keep[(size_t) pair] = f32x4::set (keepL, keepR, keepL, keepR);
    }
    const float wetTarget = wetGain (v[Mix], v[Feedback]);
    loop.start (v[Feedback], inverseLength, snap);
    wet.start (wetTarget, inverseLength, snap);
    gain.start (levelGain (wetTarget, v[Feedback]), inverseLength, snap);
    side.start (v[Width], inverseLength, snap);

    snap = false;
    remaining = kSegment;
}

/** The second circuit hears the first one a sample late, so that the four chains run side by side. A stage
    remembers its input like the capacitor of the analogue circuit holds its voltage: moving it does not
    disturb what is slower than the movement. And like that one it leaks: a stage that moves to the bottom of
    the range would stand still with whatever voltage it has. */
void Phaser::render (float* left, float* right, int n)
{
    float l[2 * kSegment], r[2 * kSegment], previous[4];
    up.process (left, right, l, r, n);
    const f32x4 one = f32x4::set1 (1.0f);
    for (int i = 0; i < n * oversampling; ++i)
    {
        out.store (previous);
        const f32x4 x = f32x4::set (l[i], r[i], previous[0], previous[1]);
        f32x4 v = x + chain[(size_t) loopDelay - 1] * loop.advance();
        for (size_t pair = 0; pair < 3; ++pair)
        {
            const f32x4 c = stages[pair].advance(), held = one - c;
            for (size_t k = 2 * pair; k < 2 * pair + 2; ++k)
            {
                const f32x4 y = v * c + states[k] * held;
                states[k] = (v + y - states[k]) * keep[pair];
                v = y;
            }
        }
        chain[1] = chain[0];
        chain[0] = v;
        out = x + v * wet.advance();

        const float g = gain.advance(), addL = g * previous[2] - dryLeft, addR = g * previous[3] - dryRight;
        const float mid = 0.5f * (addL + addR), sideways = 0.5f * (addL - addR) * side.advance();
        const float newLeft = l[i], newRight = r[i];
        l[i] = dryLeft + mid + sideways;
        r[i] = dryRight + mid - sideways;
        dryLeft = newLeft;
        dryRight = newRight;
    }
    down.process (l, r, l, r, n);
    for (int i = 0; i < n; ++i)
    {
        const float f = fade.next();
        left[i] += f * (l[i] - left[i]);
        right[i] += f * (r[i] - right[i]);
    }
}

void Phaser::process (float* left, float* right, int n, const PhaserSettings& settings)
{
    if (! fade.begin (settings.on && settling == 0) && ! settings.on)
    {
        if (! cleared) clearState();
        return;
    }
    cleared = false;
    while (n > 0)
    {
        if (remaining == 0) startSegment (settings);
        const int m = std::min (n, remaining);
        render (left, right, m);
        left += m;
        right += m;
        n -= m;
        remaining -= m;
        settling = std::max (0, settling - m);
    }
}

double Phaser::gainAt (double hz, const PhaserSettings& s, bool right, double lfo)
{
    const auto bent = [] (double f) { return std::tan (kPiD * std::min (f / kModelRate, 0.499)); };
    const double middle = std::log2 (s.centerHz) + kSweepOctaves * s.lfoGain * lfo + (right ? kSpreadOctaves * s.lrOffset : 0.0f);
    std::complex<double> allPass = 1.0;
    for (int pair = -1; pair <= 1; ++pair)
    {
        const std::complex<double> w (0.0, bent (hz) / bent (std::min (std::exp2 (middle + kSpreadOctaves * s.spread * pair), (double) kMaxStageHz)));
        const auto stage = (1.0 - w) / (1.0 + w);
        allPass *= stage * stage;
    }
    const float loopGain = kMaxLoopGain * s.feedback, wetLevel = wetGain (s.mix, loopGain);
    const auto late = std::polar ((double) loopGain, -kTwoPiD * hz / kModelRate);
    return (double) levelGain (wetLevel, loopGain) * std::norm (1.0 + (double) wetLevel * allPass / (1.0 - late * allPass));
}

} // namespace miguelo
