// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt

#include "Envelope.h"
#include "Simd.h"

namespace miguelo
{
namespace
{
// Distance from the target to the asymptote relative to the travel, one per Stage (see Envelope.h)
constexpr double kOvershoot[] { 0.1565, 0.1565, 0.001, 0.1565, 1.0e4 };

constexpr float kSustainGlideMs = 20.0f; // about 3 ms time constant: no zipper noise, no lag
constexpr double kMaxSamples = 1.0e9;    // keeps samplesLeft inside an int for any time and rate
} // namespace

//==============================================================================
void Adsr::prepare (double sampleRate)
{
    rate = sampleRate;
    reset();
    slopes[(size_t) Stage::Sustain].ms = kSustainGlideMs;
    for (int s = 0; s < kNumMovingStages; ++s) updateSlope ((Stage) s);
}

void Adsr::reset()
{
    stage = Stage::Idle;
    v = target = 0.0;
    samplesLeft = 0;
}

void Adsr::setParams (float attackMs, float decayMs, float sustain, float releaseMs)
{
    setTime (Stage::Attack, attackMs);
    setTime (Stage::Decay, decayMs);
    setTime (Stage::Release, releaseMs);

    if (sustainLevel != sustain)
    {
        sustainLevel = sustain;
        if (stage == Stage::Decay || stage == Stage::Sustain) enter (stage);
    }
}

void Adsr::setTime (Stage s, float ms)
{
    if (slopes[(size_t) s].ms == ms) return;
    slopes[(size_t) s].ms = ms;
    updateSlope (s);
    if (s == stage) updateSamplesLeft();
}

void Adsr::updateSlope (Stage s)
{
    auto& sl = slopes[(size_t) s];
    const double samples = std::min (kMaxSamples, std::max (1.0, 0.001 * sl.ms * rate));
    sl.lambda = std::log1p (1.0 / kOvershoot[(size_t) s]) / samples;

    const double k1 = std::exp (-sl.lambda), k2 = k1 * k1;
    sl.keep1 = k1;
    sl.keep4 = k2 * k2;
    sl.rise = { (float) (1.0 - k1), (float) (1.0 - k2), (float) (1.0 - k2 * k1), (float) (1.0 - k2 * k2) };
}

//==============================================================================
void Adsr::gateOn (bool fromZero)
{
    if (fromZero) v = 0.0;
    enter (Stage::Attack);
}

void Adsr::gateOff()
{
    if (isActive() && ! isReleasing()) enter (Stage::Release);
}

void Adsr::kill (float fadeMs)
{
    if (! isActive()) return;
    setTime (Stage::Kill, fadeMs);
    enter (Stage::Kill);
}

/** Starts a segment at the current value. */
void Adsr::enter (Stage newStage)
{
    stage = newStage;
    if (stage == Stage::Attack)
    {
        // Always the same asymptote: starting half way up takes the corresponding part of the time
        target = 1.0;
        asymptote = 1.0 + kOvershoot[(size_t) stage];
    }
    else
    {
        target = stage == Stage::Decay || stage == Stage::Sustain ? sustainLevel : 0.0;
        asymptote = target + kOvershoot[(size_t) stage] * (target - v);
        if (std::fabs (target - v) < 1.0e-9) { land(); return; } // there already
    }
    updateSamplesLeft();
}

void Adsr::updateSamplesLeft()
{
    const double samples = std::log ((asymptote - v) / (asymptote - target)) / slope().lambda;
    samplesLeft = std::max (1, (int) std::ceil (samples - 1.0e-6)); // whole numbers come out a hair too big
}

/** The segment is over: exactly on the target, on to the next stage. */
void Adsr::land()
{
    v = target;
    samplesLeft = 0;
    if (stage == Stage::Attack)       enter (Stage::Decay);
    else if (stage == Stage::Decay)   stage = Stage::Sustain;
    else if (stage != Stage::Sustain) stage = Stage::Idle;
}

//==============================================================================
bool Adsr::isActive() const    { return stage != Stage::Idle; }
bool Adsr::isReleasing() const { return stage == Stage::Release || stage == Stage::Kill; }
float Adsr::value() const      { return (float) v; }

float Adsr::next()
{
    float out;
    process (&out, 1);
    return out;
}

void Adsr::process (float* out, int n)
{
    while (n > 0 && samplesLeft > 0)
    {
        const int run = std::min (n, samplesLeft);
        follow (out, run);
        out += run;
        n -= run;
        samplesLeft -= run;
        if (samplesLeft == 0)
        {
            land();
            out[-1] = (float) v;
        }
    }
    std::fill_n (out, n, (float) v);
}

float Adsr::advance (int n)
{
    while (n > 0 && samplesLeft > 0)
    {
        const int run = std::min (n, samplesLeft);
        n -= run;
        samplesLeft -= run;
        if (samplesLeft == 0) land();
        else                  v = asymptote + (v - asymptote) * std::exp (-slope().lambda * run);
    }
    return (float) v;
}

/** The curve of the current segment, n <= samplesLeft. The state runs in double precision: a slow
    segment moves by less per sample than a float can resolve. */
void Adsr::follow (float* out, int n)
{
    const auto& s = slope();
    const f32x4 rise = f32x4::load (s.rise.data());
    double distance = asymptote - v;
    int i = 0;
    for (; i + 4 <= n; i += 4)
    {
        mulAdd (f32x4::set1 ((float) distance), rise, f32x4::set1 ((float) (asymptote - distance))).store (out + i);
        distance *= s.keep4;
    }
    for (; i < n; ++i)
    {
        distance *= s.keep1;
        out[i] = (float) (asymptote - distance);
    }
    v = asymptote - distance;
}

} // namespace miguelo
