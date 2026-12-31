// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt

#include "Equalizer.h"

namespace miguelo
{
namespace
{
constexpr double kReferenceRate = 44100.0; // where the pole of the treble filter is exp (-2 pi f / fs)
constexpr double kGlideSeconds = 0.008, kGlideSamples = 350.0; // the longer one: big steps from block to block ring
constexpr float  kSettled = 1.0e-3f;   // dB or octaves, inaudible when it snaps
constexpr double kDamping = 1.4142135623730951;

double gainOf (double db) { return std::pow (10.0, db / 20.0); }

/** At the reference rate the integrator gain tan (pi corner / fs) is tanh (pi f / fs), which puts the pole at
    exp (-2 pi f / fs); at other rates the corner stays where that one is. */
double trebleCornerHz (double hz) { return kReferenceRate / kPiD * std::atan (std::tanh (kPiD * hz / kReferenceRate)); }

/** Integrator gain of the treble filters. */
double trebleIntegrator (double hz, double sampleRate) { return std::tan (kPiD * std::min (trebleCornerHz (hz) / sampleRate, 0.45)); }

/** Coefficients of y += rate * (x - y). The trapezoidal lowpass is the mean of two neighbouring values of y. */
double bassRate (double hz, double sampleRate) { return -std::expm1 (-2.0 * kPiD * hz / sampleRate); }
double trebleRate (double hz, double sampleRate)
{
    const double g = trebleIntegrator (hz, sampleRate);
    return 2.0 * g / (1.0 + g);
}
} // namespace

float Equalizer::trebleCorner (float knobHz) { return (float) trebleCornerHz (knobHz); }
float Equalizer::levelDb (float bassDb, float trebleDb) { return -0.5f * std::hypot (std::max (bassDb, 0.0f), std::max (trebleDb, 0.0f)); }

//==============================================================================
std::array<float, 4> Equalizer::Boosts::design (const Knobs& k, double sampleRate)
{
    return { (float) bassRate (std::exp2 (k[BassOctaves]), sampleRate), (float) (gainOf (std::max (k[BassDb], 0.0f)) - 1.0),
             (float) trebleRate (std::exp2 (k[TrebleOctaves]), sampleRate), (float) (gainOf (std::max (k[TrebleDb], 0.0f)) - 1.0) };
}

MIGUELO_INLINE f32x4 Equalizer::Boosts::tick (f32x4 x, const Coeffs& c)
{
    bass += c[BassRate] * (x - bass);
    const f32x4 last = treble;
    treble += c[TrebleRate] * (x - treble);
    return x + c[BassGain] * bass + c[TrebleGain] * (x - 0.5f * (last + treble));
}

//==============================================================================
/** Boosts::tick solved for x, which is the output here:
        x = Input * (y - BassState * bass + TrebleState * treble) */
std::array<float, 5> Equalizer::Cuts::design (const Knobs& k, double sampleRate)
{
    const double b = bassRate (std::exp2 (k[BassOctaves]), sampleRate), bassGain = gainOf (std::max (-k[BassDb], 0.0f)) - 1.0;
    const double t = trebleRate (std::exp2 (k[TrebleOctaves]), sampleRate), trebleGain = gainOf (std::max (-k[TrebleDb], 0.0f)) - 1.0;
    const double high = trebleGain * (1.0 - 0.5 * t);
    return { (float) b, (float) (bassGain * (1.0 - b)), (float) t, (float) high, (float) (1.0 / (1.0 + bassGain * b + high)) };
}

MIGUELO_INLINE f32x4 Equalizer::Cuts::tick (f32x4 x, const Coeffs& c)
{
    const f32x4 y = c[Input] * (x - c[BassState] * bass + c[TrebleState] * treble);
    bass += c[BassRate] * (y - bass);
    treble += c[TrebleRate] * (y - treble);
    return y;
}

//==============================================================================
/** Each shelf adds to its input what it lacks: (G - 1) of its own end and sqrt (2) (sqrt (G) - 1) of the band.
    A cut is the inverse of a boost, which has its poles where the boost has its zeros. */
std::array<float, 10> Equalizer::TwoPole::design (const Knobs& k, double sampleRate)
{
    std::array<float, 10> c {};
    auto shelf = [&c] (size_t first, double g, double db)
    {
        const double r = g + kDamping;
        c[first + G] = (float) g;
        c[first + R] = (float) r;
        c[first + D] = (float) (1.0 / (1.0 + g * r));
        c[first + Band] = (float) (kDamping * (gainOf (0.5 * db) - 1.0));
        c[first + End] = (float) (gainOf (db) - 1.0);
    };
    const double bass = std::tan (kPiD * std::exp2 (k[BassOctaves]) / sampleRate), treble = trebleIntegrator (std::exp2 (k[TrebleOctaves]), sampleRate);
    shelf (0, bass * gainOf (0.5 * std::max (-k[BassDb], 0.0f)), k[BassDb]);
    shelf (NumCoeffs / 2, treble * gainOf (0.5 * std::min (k[TrebleDb], 0.0f)), k[TrebleDb]);
    return c;
}

MIGUELO_INLINE f32x4 Equalizer::TwoPole::tick (f32x4 x, const Coeffs& c)
{
    // State-variable filters with trapezoidal integrators
    auto shelf = [&x, &c] (size_t first, f32x4& s1, f32x4& s2, bool lowShelf)
    {
        const f32x4 high = (x - c[first + R] * s1 - s2) * c[first + D];
        const f32x4 v1 = c[first + G] * high, band = v1 + s1;
        const f32x4 v2 = c[first + G] * band, low = v2 + s2;
        s1 = v1 + band;
        s2 = v2 + low;
        x += c[first + Band] * band + c[first + End] * (lowShelf ? low : high);
    };
    shelf (0, bass1, bass2, true);
    shelf (NumCoeffs / 2, treble1, treble2, false);
    return x;
}

//==============================================================================
template <typename Filter>
void Equalizer::Stage<Filter>::process (f32x4* x, int n, const Knobs& from, const Knobs& to, double rate)
{
    if (Filter::isFlat (from) && Filter::isFlat (to))
    {
        running = false;
        return;
    }
    if (! running)
    {
        running = true;
        filter = {};
        coeffs = Filter::design (from, rate);
    }
    typename Filter::Coeffs c, step;
    const bool moving = from != to;
    const auto next = moving ? Filter::design (to, rate) : coeffs;
    for (size_t i = 0; i < c.size(); ++i)
    {
        c[i] = f32x4::set1 (coeffs[i]);
        step[i] = f32x4::set1 ((next[i] - coeffs[i]) / (float) n);
    }
    coeffs = next;

    Filter f = filter; // a local copy stays in registers
    for (int i = 0; i < n; ++i)
    {
        if (moving)
            for (size_t k = 0; k < c.size(); ++k) c[k] += step[k];
        x[i] = f.tick (x[i], c);
    }
    filter = f;
}

//==============================================================================
void Equalizer::prepare (double newSampleRate)
{
    sampleRate = newSampleRate;
    for (auto* f : { &fade, &onePoleFade, &twoPoleFade }) f->prepare (sampleRate);
    reset();
}

void Equalizer::reset()
{
    fade.reset();
    running = false;
}

/** Moves the knobs towards their targets. Returns false when they were already there. */
bool Equalizer::glide (const Knobs& target, int n)
{
    if (knobs == target) return false;
    const float coeff = 1.0f - (float) std::exp (-n / std::max (kGlideSeconds * sampleRate, kGlideSamples));
    for (size_t i = 0; i < knobs.size(); ++i)
    {
        knobs[i] += coeff * (target[i] - knobs[i]);
        if (std::fabs (target[i] - knobs[i]) < kSettled) knobs[i] = target[i];
    }
    return true;
}

void Equalizer::process (float* left, float* right, int n, const EqSettings& s)
{
    if (! fade.begin (s.on))
    {
        running = false;
        return;
    }
    const Knobs target { s.bassDb, std::log2 (s.bassHz), s.trebleDb, std::log2 (s.trebleHz) };
    if (! running)
    {
        running = true;
        knobs = target;
        level = dbToGain (levelDb (knobs[BassDb], knobs[TrebleDb]));
        for (auto* f : { &onePoleFade, &twoPoleFade }) f->reset();
        boosts.reset();
        cuts.reset();
        twoPole.reset();
    }
    // Both modes run while one fades into the other
    const bool one = onePoleFade.begin (! s.twoPole), two = twoPoleFade.begin (s.twoPole);
    if (! one)
    {
        boosts.reset();
        cuts.reset();
    }
    if (! two) twoPole.reset();

    while (n > 0)
    {
        const int block = std::min (n, kBlock);
        const Knobs from = knobs;
        const bool moving = glide (target, block);
        const float nextLevel = moving ? dbToGain (levelDb (knobs[BassDb], knobs[TrebleDb])) : level;
        const float levelStep = (nextLevel - level) / (float) block;

        f32x4 dry[kBlock], wet[kBlock], other[kBlock];
        for (int i = 0; i < block; ++i) dry[i] = wet[i] = f32x4::set (left[i], right[i], 0.0f, 0.0f);
        if (one)
        {
            boosts.process (wet, block, from, knobs, sampleRate);
            cuts.process (wet, block, from, knobs, sampleRate);
        }
        if (two)
        {
            if (one) std::copy (dry, dry + block, other);
            twoPole.process (one ? other : wet, block, from, knobs, sampleRate);
        }
        if (one && two)
            for (int i = 0; i < block; ++i) wet[i] = onePoleFade.next() * wet[i] + twoPoleFade.next() * other[i];

        for (int i = 0; i < block; ++i)
        {
            level += levelStep;
            float out[4];
            (dry[i] + fade.next() * (level * wet[i] - dry[i])).store (out);
            left[i] = out[0];
            right[i] = out[1];
        }
        level = nextLevel;
        left += block;
        right += block;
        n -= block;
    }
}

} // namespace miguelo
