// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt

#include "support/Analysis.h"
#include "support/MiniTest.h"
#include "engine/Lfo.h"

#include <chrono>

using namespace miguelo;

namespace
{
constexpr double kRate = 48000.0;
constexpr int kNumWaves = (int) LfoWave::Count;
const char* const kNames[kNumWaves] { "Sine", "Saw", "Ramp", "Triangle", "Pulse", "HalfPulse", "QuarterPulse", "TriSaw", "Lorenz", "Random", "S&H" };

Lfo makeLfo (uint32_t seed = 1)
{
    Lfo lfo;
    lfo.prepare (kRate);
    lfo.reset (0.0, seed);
    return lfo;
}

/** Output at an absolute position, slew ignored (1 Hz: it only lasts for 0.001 cycles). */
float valueAt (Lfo& lfo, LfoWave wave, double cycles)
{
    lfo.setPosition (cycles);
    return lfo.process (wave, 1.0f, 0);
}

/** One output per sample. */
std::vector<float> render (Lfo& lfo, LfoWave wave, float hz, int n)
{
    std::vector<float> x ((size_t) n);
    for (auto& v : x) v = lfo.process (wave, hz, 1);
    return x;
}

double largestStep (const std::vector<float>& x)
{
    double most = 0.0;
    for (size_t i = 1; i < x.size(); ++i) most = std::max (most, std::fabs ((double) x[i] - x[i - 1]));
    return most;
}

/** Steepest continuous slope of a shape per cycle (steps apart). */
double steepest (LfoWave wave)
{
    switch (wave)
    {
        case LfoWave::Sine:   return 2.0 * analysis::kPi;
        case LfoWave::TriSaw: return 16.0;
        case LfoWave::Lorenz: return 6.0;  // measured over 80000 cycles
        default:              return 4.0;
    }
}

bool hasSteps (LfoWave w)
{
    return w == LfoWave::Saw || w == LfoWave::Ramp || w == LfoWave::SampleHold
        || w == LfoWave::Pulse || w == LfoWave::HalfPulse || w == LfoWave::QuarterPulse;
}
} // namespace

TEST_CASE ("lfo: every shape follows its definition")
{
    struct Shape { LfoWave wave; double (*at) (double phase); };
    const Shape shapes[]
    {
        { LfoWave::Sine,         [] (double p) { return std::sin (2.0 * analysis::kPi * p); } },
        { LfoWave::Saw,          [] (double p) { return 1.0 - 2.0 * p; } },
        { LfoWave::Ramp,         [] (double p) { return p < 0.5 ? 2.0 * p : 2.0 * p - 2.0; } },
        { LfoWave::Triangle,     [] (double p) { return p < 0.25 ? 4.0 * p : p < 0.75 ? 2.0 - 4.0 * p : 4.0 * p - 4.0; } },
        { LfoWave::Pulse,        [] (double p) { return p < 0.5 ? 1.0 : -1.0; } },
        { LfoWave::HalfPulse,    [] (double p) { return p < 0.25 ? 1.0 : -1.0; } },
        { LfoWave::QuarterPulse, [] (double p) { return p < 0.125 ? 1.0 : -1.0; } },
        { LfoWave::TriSaw,       [] (double p) { return p < 0.875 ? 1.0 - p * 16.0 / 7.0 : 16.0 * p - 15.0; } }
    };
    auto lfo = makeLfo();
    for (const auto& s : shapes)
        for (double p : { 0.01, 0.06, 0.12, 0.13, 0.2, 0.249, 0.26, 0.4, 0.499, 0.51, 0.7, 0.9, 0.95, 0.999 })
            for (double cycle : { 0.0, 7.0, -3.0, 100000.0 })
            {
                CHECK_NEAR (valueAt (lfo, s.wave, cycle + p), s.at (p), 1.0e-5);
                CHECK_NEAR (lfo.phase(), p, 1.0e-9);
            }

    // process() returns the value at the end of the samples it skips
    lfo.reset (0.1, 1);
    CHECK_NEAR (lfo.process (LfoWave::Sine, 30.0f, 160), std::sin (2.0 * analysis::kPi * 0.2), 1.0e-6);
    CHECK_NEAR (lfo.phase(), 0.2, 1.0e-9);
    CHECK_NEAR (lfo.process (LfoWave::Saw, 30.0f, 480), 0.0, 1.0e-6);
    CHECK (lfo.value() == lfo.process (LfoWave::Saw, 30.0f, 0));
}

TEST_CASE ("lfo: after a reset the shape begins at its start value, whatever came before")
{
    const float start[] { 0.0f, 1.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0.0f, 0.0f }; // S&H is left out
    for (int w = 0; w < kNumWaves; ++w)
    {
        const auto wave = (LfoWave) w;
        auto used = makeLfo (77);
        for (int i = 0; i < 1234; ++i) used.process (wave, 3.0f, 16);
        used.reset (0.0, 5);
        auto fresh = makeLfo (5);
        const float expected = w < (int) std::size (start) ? start[w] : valueAt (fresh, wave, 0.25);
        CHECK (used.value() == 0.0f);
        CHECK_NEAR (used.process (wave, 2.0f, 0), expected, 1.0e-6);
        CHECK_NEAR (used.process (wave, 2.0f, 16), expected, 0.012); // one control block later
    }
}

TEST_CASE ("lfo: steps take one millisecond, everything else is smooth")
{
    for (int w = 0; w < kNumWaves; ++w)
    {
        const auto wave = (LfoWave) w;
        const float hz = 5.0f;
        auto lfo = makeLfo();
        const auto x = render (lfo, wave, hz, 4 * (int) kRate);
        const double limit = hasSteps (wave) ? 2.0 * 1.5 / 48.0 : steepest (wave) * hz / kRate;
        INFO ("%-12s largest change per sample %.5f, allowed %.5f", kNames[w], largestStep (x), limit);
        CHECK_LT (largestStep (x), 1.02 * limit);
        CHECK (std::all_of (x.begin(), x.end(), [] (float v) { return v >= -1.0f && v <= 1.0f; }));
    }

    // Samples per edge: 1 ms, but 1/16 of a cycle at most, so that the narrowest pulse still reaches both ends
    for (float hz : { 5.0f, 480.0f })
    {
        auto lfo = makeLfo();
        const auto x = render (lfo, LfoWave::QuarterPulse, hz, 4 * (int) kRate);
        const auto moving = std::count_if (x.begin(), x.end(), [] (float v) { return std::fabs (v) < 1.0f; });
        CHECK_NEAR ((double) moving / (4 * 2 * hz - 1), hz < 62.5f ? 47.5 : 6.0, 1.0); // there is none at the start
    }
}

TEST_CASE ("lfo: locked to the song, a position always sounds the same and nothing glitches")
{
    // The way the engine calls it: 16 samples at a time, position recomputed from the song every time
    const double cyclesPerBlock = 7.3 * 16.0 / kRate;
    Rng rng;
    for (int w = 0; w < kNumWaves; ++w)
    {
        const auto wave = (LfoWave) w;
        auto locked = makeLfo (9), jumping = makeLfo (9), running = makeLfo (9);
        double worstJump = 0.0, worstRun = 0.0;
        std::vector<float> x;
        for (int i = 0; i < 6000; ++i)
        {
            const double jitter = 1.0e-7 * rng.nextBipolar(); // hosts round their song position
            locked.setPosition (i * cyclesPerBlock + jitter);
            x.push_back (locked.process (wave, 7.3f, 16));
            const float free = running.process (wave, 7.3f, 16);
            const double alike = wave == LfoWave::Random ? 0.5 : 0.0073; // when the special start is over
            if (i * cyclesPerBlock > alike) worstRun = std::max (worstRun, (double) std::fabs (free - x.back()));

            if (i % 7 != 0) continue;
            jumping.setPosition (1000.0 * rng.next01()); // elsewhere, then straight to the same place
            jumping.process (wave, 7.3f, 16);
            jumping.setPosition (i * cyclesPerBlock + jitter);
            worstJump = std::max (worstJump, (double) std::fabs (jumping.process (wave, 7.3f, 16) - x.back()));
        }
        const double limit = hasSteps (wave) ? 2.0 * 1.5 / 3.0 : steepest (wave) * cyclesPerBlock;
        CHECK_LT (largestStep (x), 1.02 * limit);
        if (wave != LfoWave::Lorenz) CHECK (worstJump == 0.0);
        CHECK_LT (worstRun, 1.0e-3);

        // The host stops: carry on from here
        const float last = x.back();
        CHECK_LT (std::fabs (locked.process (wave, 7.3f, 16) - last), 1.02 * limit);
    }
}

TEST_CASE ("lfo: random values are uniform, independent and different for every seed")
{
    const int n = 20000;
    auto sequence = [&] (uint32_t seed)
    {
        auto lfo = makeLfo (seed);
        std::vector<double> v;
        for (int i = 0; i < n; ++i) v.push_back (valueAt (lfo, LfoWave::SampleHold, 0.5 * i + 0.25)); // a new one every half cycle
        return v;
    };
    auto correlation = [] (const std::vector<double>& a, const std::vector<double>& b, size_t lag)
    {
        double s = 0.0;
        for (size_t i = lag; i < a.size(); ++i) s += a[i] * b[i - lag];
        return 3.0 * s / (double) (a.size() - lag); // variance 1/3
    };
    const auto a = sequence (1), b = sequence (2);
    double mean = 0.0, squares = 0.0;
    int tails = 0;
    for (double v : a) { mean += v / n; squares += v * v / n; tails += std::fabs (v) > 0.9; }
    INFO ("mean %.4f, variance %.4f, neighbours %.4f, seeds %.4f", mean, squares, correlation (a, a, 1), correlation (a, b, 0));
    CHECK_NEAR (mean, 0.0, 0.02);
    CHECK_NEAR (squares, 1.0 / 3.0, 0.01);
    CHECK_NEAR (tails / (double) n, 0.1, 0.01);
    for (size_t lag = 1; lag <= 4; ++lag) CHECK_NEAR (correlation (a, a, lag), 0.0, 0.03);
    for (size_t lag = 0; lag <= 4; ++lag) CHECK_NEAR (correlation (a, b, lag), 0.0, 0.03);

    // Where the sequences begin is just as random
    std::vector<double> firsts;
    for (uint32_t seed = 0; seed < n; ++seed)
    {
        auto lfo = makeLfo (seed);
        firsts.push_back (valueAt (lfo, LfoWave::SampleHold, 0.25));
    }
    for (size_t lag = 1; lag <= 4; ++lag) CHECK_NEAR (correlation (firsts, firsts, lag), 0.0, 0.03);

    // Random goes from one of them to the next in straight lines
    auto lfo = makeLfo (3);
    for (int i = 0; i < 500; ++i)
    {
        const double from = valueAt (lfo, LfoWave::SampleHold, 0.5 * i + 0.25), to = valueAt (lfo, LfoWave::SampleHold, 0.5 * i + 0.75);
        for (double t : { 0.0, 0.1, 0.35, 0.5, 0.8, 0.97 })
            CHECK_NEAR (valueAt (lfo, LfoWave::Random, 0.5 * (i + t)), from + t * (to - from), 1.0e-5);
    }
}

TEST_CASE ("lfo: Lorenz is chaotic, follows the rate and uses the whole range")
{
    auto lfo = makeLfo (4), twiceAsFast = makeLfo (4), other = makeLfo (5);
    double low = 0.0, high = 0.0, sum = 0.0, drift = 0.0, apart = 0.0;
    int turns = 0;
    float last = 0.0f, direction = 0.0f;
    const int blocks = 200000; // 20 blocks per cycle
    const float hz = (float) (kRate / (16.0 * 20.0));
    for (int i = 0; i < blocks; ++i)
    {
        const float v = lfo.process (LfoWave::Lorenz, hz, 16);
        low = std::min (low, (double) v);
        high = std::max (high, (double) v);
        sum += v;
        if ((v - last) * direction < 0.0f) ++turns;
        direction = v - last;
        last = v;
        if (i < 200) apart = std::max (apart, (double) std::fabs (v - other.process (LfoWave::Lorenz, hz, 16)));
        if (i < 60) // the same at twice the rate and in finer steps; later on chaos magnifies every rounding error
        {
            for (int part = 0; part < 3; ++part) twiceAsFast.process (LfoWave::Lorenz, 2.0f * hz, 2);
            drift = std::max (drift, (double) std::fabs (v - twiceAsFast.process (LfoWave::Lorenz, 2.0f * hz, 2)));
        }
    }
    INFO ("range %.3f .. %.3f, mean %.3f, %.2f turning points per cycle", low, high, sum / blocks, turns / (blocks / 20.0));
    INFO ("in finer steps %.1e apart within 3 cycles, with another seed %.1f within 10", drift, apart);
    CHECK_LT (low, -0.9);
    CHECK_GT (high, 0.9);
    CHECK (low > -1.0 && high < 1.0); // never clipped
    CHECK_NEAR (sum / blocks, 0.0, 0.1);
    CHECK_NEAR (turns / (blocks / 20.0), 1.6, 0.2); // two per orbit, except when it changes sides
    CHECK_LT (drift, 0.002);
    CHECK_GT (apart, 0.3);
}

TEST_CASE ("lfo: finite and in range at any rate, block size, position and change of shape")
{
    Rng rng;
    auto lfo = makeLfo();
    bool ok = true;
    for (int i = 0; i < 200000; ++i)
    {
        const uint32_t dice = rng.nextU32() % 64, seed = rng.nextU32();
        if (dice == 0) lfo.reset (rng.next01(), seed);
        if (dice == 1) lfo.setPosition (1.0e6 * rng.nextBipolar());
        const float hz = dice == 2 ? 0.0f : dice == 3 ? 1.0e7f : 800.0f * (rng.next01() * rng.next01());
        const auto wave = (LfoWave) (rng.nextU32() % (uint32_t) kNumWaves);
        const float v = lfo.process (wave, hz, 1 + (int) (rng.nextU32() % 64));
        ok = ok && v >= -1.0f && v <= 1.0f && lfo.phase() >= 0.0 && lfo.phase() <= 1.0; // false for NaN as well
    }
    CHECK (ok);
}

TEST_CASE ("lfo: speed")
{
    for (int w = 0; w < kNumWaves; ++w)
    {
        std::vector<Lfo> lfos (64, makeLfo());
        float sum = 0.0f;
        const int rounds = 2000;
        const auto t0 = std::chrono::steady_clock::now();
        for (int i = 0; i < rounds; ++i)
            for (auto& l : lfos) sum += l.process ((LfoWave) w, 5.0f, 16);
        const double ns = std::chrono::duration<double, std::nano> (std::chrono::steady_clock::now() - t0).count() / (rounds * 64.0);
        INFO ("%-12s %5.1f ns per control block = %.2f %% of a core for 64 LFOs", kNames[w], ns, ns * 64.0 * 44100.0 / 16.0 * 1.0e-7);
        CHECK (std::isfinite (sum));
    }
}
