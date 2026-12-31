// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt

#include "Lfo.h"

#include <limits>

namespace miguelo
{
namespace
{
constexpr double kSlewSeconds = 0.001, kMaxSlewCycles = 1.0 / 16.0;
constexpr float kTriSawRise = 0.125f;

// Lorenz system with the classic parameters: |x| stays below 19.7, one orbit takes 0.75 time units
constexpr double kLorenzScale = 1.0 / 20.0, kLorenzTimePerCycle = 0.75, kLorenzMaxStep = 0.02;
constexpr int kLorenzMaxSteps = 64; // per call: enough for 800 Hz, bounds the CPU load beyond

/** From -1 to 1 in the given fraction of the cycle and back in the rest. */
float triangle (float phase, float rise)
{
    return phase < rise ? 2.0f * phase / rise - 1.0f : 1.0f - 2.0f * (phase - rise) / (1.0f - rise);
}
} // namespace

//==============================================================================
void Lfo::prepare (double sampleRate)
{
    rate = sampleRate;
    reset (0.0, seed);
}

void Lfo::reset (double phase, uint32_t newSeed)
{
    position = origin = phase;
    seed = newSeed;
    output = 0.0f;

    // Where the attractor crosses x = 0, upwards or downwards: close to the curve z = f (|y|)
    const float r = randomValue (-1.0);
    const double y = 1.5 + 3.0 * std::fabs (r);
    lorenz = { 0.0, r < 0.0f ? -y : y, 15.85 + y * (3.7 - 0.265 * y) };
}

void Lfo::setPosition (double cycles)
{
    position = cycles;
    origin = std::numeric_limits<double>::lowest();
}

float Lfo::process (LfoWave wave, float rateHz, int n)
{
    const double cycles = (double) rateHz * n / rate;
    position += cycles;
    if (wave == LfoWave::Lorenz)
    {
        advanceLorenz (cycles);
        output = (float) (lorenz.x * kLorenzScale);
    }
    else
        output = shape (wave, std::clamp (rateHz * kSlewSeconds, 1.0e-9, kMaxSlewCycles));

    return output = std::clamp (output, -1.0f, 1.0f);
}

float Lfo::value() const  { return output; }
double Lfo::phase() const { return position - std::floor (position); }

//==============================================================================
float Lfo::shape (LfoWave wave, double slewCycles) const
{
    const double cycle = std::floor (position), phase = position - cycle;
    const double half = std::floor (2.0 * position);
    const auto p = (float) phase;
    auto startingAt = [p] (float start) { return p + start < 1.0f ? p + start : p + start - 1.0f; };

    // How much of a step at the given position has been completed, 0..1 (smoothstep)
    auto done = [&] (double at)
    {
        if (at <= origin) return 1.0f;
        const auto t = (float) std::min (1.0, (position - at) / slewCycles);
        return t * t * (3.0f - 2.0f * t);
    };
    auto pulse = [&] (double width)
    {
        return phase < width ? 2.0f * done (cycle) - 1.0f : 1.0f - 2.0f * done (cycle + width);
    };

    switch (wave)
    {
        case LfoWave::Sine:         return std::sin (2.0f * kPi * p);
        case LfoWave::Saw:          return lerp (-1.0f, 1.0f - 2.0f * p, done (cycle));
        case LfoWave::Ramp:         return p < 0.5f ? 2.0f * p : lerp (1.0f, 2.0f * p - 2.0f, done (cycle + 0.5));
        case LfoWave::Triangle:     return triangle (startingAt (0.25f), 0.5f);
        case LfoWave::TriSaw:       return triangle (startingAt (kTriSawRise), kTriSawRise);
        case LfoWave::Pulse:        return pulse (0.5);
        case LfoWave::HalfPulse:    return pulse (0.25);
        case LfoWave::QuarterPulse: return pulse (0.125);
        case LfoWave::Random:       return lerp (half <= 2.0 * origin ? 0.0f : randomValue (half), randomValue (half + 1.0), (float) (2.0 * position - half));
        case LfoWave::SampleHold:   return lerp (randomValue (half - 1.0), randomValue (half), done (0.5 * half));
        default:                    return 0.0f;
    }
}

/** Uniform in -1..1, the same for the same half cycle and seed. The multipliers are the fractional digits
    of the golden ratio and of the square roots of 2 and 3. */
float Lfo::randomValue (double halfCycle) const
{
    uint64_t h = (uint64_t) (int64_t) halfCycle * 0x9E3779B97F4A7C15u + seed;
    h = (h ^ (h >> 32)) * 0x6A09E667F3BCC909u;
    h = (h ^ (h >> 32)) * 0xBB67AE8584CAA73Bu;
    return (float) (int32_t) (h >> 32) * (1.0f / 2147483648.0f);
}

//==============================================================================
Lfo::Point Lfo::lorenzFlow (Point p)
{
    return { 10.0 * (p.y - p.x), p.x * (28.0 - p.z) - p.y, p.x * p.y - (8.0 / 3.0) * p.z };
}

/** Fourth-order Runge-Kutta. */
void Lfo::advanceLorenz (double cycles)
{
    const double time = std::min (cycles * kLorenzTimePerCycle, kLorenzMaxSteps * kLorenzMaxStep);
    const int steps = 1 + (int) (time / kLorenzMaxStep);
    const double h = time / steps;
    auto moved = [] (Point p, Point slope, double by) { return Point { p.x + by * slope.x, p.y + by * slope.y, p.z + by * slope.z }; };

    for (int i = 0; i < steps; ++i)
    {
        const Point a = lorenzFlow (lorenz);
        const Point b = lorenzFlow (moved (lorenz, a, 0.5 * h));
        const Point c = lorenzFlow (moved (lorenz, b, 0.5 * h));
        const Point d = lorenzFlow (moved (lorenz, c, h));
        lorenz = moved (lorenz, { a.x + 2.0 * (b.x + c.x) + d.x, a.y + 2.0 * (b.y + c.y) + d.y, a.z + 2.0 * (b.z + c.z) + d.z }, h / 6.0);
    }
}

} // namespace miguelo
