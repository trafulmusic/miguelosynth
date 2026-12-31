// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt

#include "Compressor.h"

#include <cstdint>
#include <cstring>

namespace miguelo
{
namespace
{
constexpr int    kBlock = 64;
constexpr double kLevelSeconds = 0.003;
constexpr float  kKneeDb = 6.0f;
constexpr float  kMakeUp = 0.4f;
constexpr double kGlideSeconds = 0.008;
constexpr float  kSettled = 1.0e-3f;    // dB, inaudible when it snaps
constexpr float  kEntryAttackMs = 1.0f;
constexpr float  kMaxPower = 1.0e12f;   // keeps the detector alive if the input is not finite

/** One-pole coefficient that covers 63 % of the way in the given time. */
float onePole (double seconds, double sampleRate) { return 1.0f - (float) std::exp (-1.0 / (seconds * sampleRate)); }

// The level moves with every sample, so both conversions work on whole blocks: plain arithmetic that
// compilers turn into SIMD code. The polynomials are exact at both ends of an octave.

/** 10 log10 (power), within 0.0004 dB. Silence is about -380 dB. */
void powerToDb (const float* power, float* db, int n)
{
    for (int i = 0; i < n; ++i)
    {
        uint32_t bits;
        std::memcpy (&bits, power + i, sizeof (bits));
        const float exponent = (float) ((int32_t) (bits >> 23) - 127);
        bits = (bits & 0x007fffffu) | 0x3f800000u;
        float x;
        std::memcpy (&x, &bits, sizeof (x));
        x -= 1.0f;
        db[i] = 3.01029996f * (exponent + x * (1.43872576f + x * (-0.677784069f + x * (0.321189089f - x * 0.0821307762f))));
    }
}

/** 10^(db / 20), within 0.0001 dB. */
void dbToGain (const float* db, float* gain, int n)
{
    for (int i = 0; i < n; ++i)
    {
        const float octaves = std::clamp (db[i] * 0.166096405f, -120.0f, 120.0f);
        const int32_t whole = (int32_t) octaves - (int32_t) (octaves < 0.0f);
        const float x = octaves - (float) whole;
        const uint32_t bits = (uint32_t) (whole + 127) << 23;
        float scale;
        std::memcpy (&scale, &bits, sizeof (scale));
        gain[i] = scale * (1.0f + x * (0.693004007f + x * (0.241550291f + x * (0.0517428109f + x * 0.0137028903f))));
    }
}
} // namespace

//==============================================================================
float Compressor::Curve::reduction (float levelDb) const
{
    const float over = levelDb - threshold + 0.5f * kKneeDb;
    const float knee = std::clamp (over, 0.0f, kKneeDb);
    return slope * (knee * knee / (2.0f * kKneeDb) + std::max (over - kKneeDb, 0.0f));
}

Compressor::Curve Compressor::curveFor (const CompressorSettings& s)
{
    const float slope = 1.0f - 1.0f / s.ratio;
    return { s.thresholdDb + kReferenceDb, slope, s.gainDb - kMakeUp * slope * s.thresholdDb };
}

//==============================================================================
void Compressor::prepare (double newSampleRate)
{
    sampleRate = newSampleRate;
    fade.prepare (sampleRate);
    glideCoeff = onePole (kGlideSeconds, sampleRate);
    levelCoeff = onePole (kLevelSeconds, sampleRate);
    reset();
}

void Compressor::reset()
{
    fade.reset();
    running = false;
}

/** One sample of parameter smoothing. Returns false once everything is in place. */
bool Compressor::glide (const Curve& target)
{
    auto move = [this] (float& value, float goal)
    {
        value += glideCoeff * (goal - value);
        if (std::fabs (goal - value) < kSettled) value = goal;
        return value != goal;
    };
    const bool a = move (curve.threshold, target.threshold), b = move (curve.slope, target.slope), c = move (curve.gain, target.gain);
    return a || b || c;
}

void Compressor::process (float* left, float* right, int n, const CompressorSettings& s)
{
    if (! fade.begin (s.on))
    {
        running = false;
        return;
    }
    const Curve target = curveFor (s);
    if (! running)
    {
        running = true;
        curve = target;
        power = 0.0f;
        reduction = 0.0f;
    }

    const float attack = onePole (0.001 * s.attackMs, sampleRate);
    const float release = onePole (0.001 * s.releaseMs, sampleRate);
    // Make-up gain without its reduction would be a burst: catch up quickly when switched on mid-note
    const float entryAttack = s.on ? onePole (0.001 * std::min (s.attackMs, kEntryAttackMs), sampleRate) : attack;
    bool moving = true;

    while (n > 0)
    {
        const int block = std::min (n, kBlock);
        float level[kBlock], mix[kBlock], gain[kBlock];
        for (int i = 0; i < block; ++i)
        {
            power += levelCoeff * (std::min (kMaxPower, 0.5f * (left[i] * left[i] + right[i] * right[i])) - power);
            level[i] = power;
        }
        powerToDb (level, level, block);

        for (int i = 0; i < block; ++i)
        {
            if (moving)
            {
                const float before = curve.reduction (level[i]);
                moving = glide (target);
                reduction = std::max (0.0f, reduction + curve.reduction (level[i]) - before);
            }
            mix[i] = fade.next();
            const float wanted = curve.reduction (level[i]);
            reduction += (wanted < reduction ? release : mix[i] < 1.0f ? entryAttack : attack) * (wanted - reduction);
            gain[i] = curve.gain - reduction;
        }

        dbToGain (gain, gain, block);
        for (int i = 0; i < block; ++i)
        {
            const float g = 1.0f + mix[i] * (gain[i] - 1.0f);
            left[i] *= g;
            right[i] *= g;
        }
        left += block;
        right += block;
        n -= block;
    }
}

} // namespace miguelo
