// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt

#include "support/Analysis.h"
#include "support/MiniTest.h"
#include "engine/Envelope.h"

#include <chrono>

using namespace miguelo;

namespace
{
constexpr double kRate = 48000.0; // 48 samples per ms

Adsr makeAdsr (float a, float d, float s, float r, double rate = kRate)
{
    Adsr env;
    env.prepare (rate);
    env.setParams (a, d, s, r);
    return env;
}

/** n samples in blocks of up to 64, like the voices do. */
std::vector<float> render (Adsr& env, int n)
{
    std::vector<float> x ((size_t) n);
    for (int pos = 0; pos < n; pos += 64) env.process (x.data() + pos, std::min (64, n - pos));
    return x;
}

/** What is left of a segment after the given part of its time: two time constants, then exactly zero. */
double left (double part) { return (std::exp (-2.0 * part) - std::exp (-2.0)) / (1.0 - std::exp (-2.0)); }

double largestStep (const std::vector<float>& x, float before)
{
    double most = std::fabs ((double) x[0] - before);
    for (size_t i = 1; i < x.size(); ++i) most = std::max (most, std::fabs ((double) x[i] - x[i - 1]));
    return most;
}
} // namespace

TEST_CASE ("adsr: the attack is rounded and reaches full level exactly on time")
{
    for (float ms : { 1.0f, 10.0f, 250.0f, 10000.0f })
    {
        auto env = makeAdsr (ms, 1000.0f, 0.5f, 100.0f);
        env.gateOn (true);
        const auto n = (size_t) (ms * 48.0f);
        const auto x = render (env, (int) n + 2);
        INFO ("%5.0f ms: %.3f after a quarter, %.3f after half, %.3f after three quarters of the time",
              ms, x[n / 4 - 1], x[n / 2 - 1], x[3 * n / 4 - 1]);
        CHECK (x[n - 1] == 1.0f);
        CHECK (x[n - 2] < 1.0f && x[n] < 1.0f);
        CHECK_NEAR (x[n / 2 - 1], 1.0 - left (0.5), 0.001);
        bool rising = x[0] > 0.0f;
        for (size_t i = 1; i < n; ++i) rising = rising && x[i] >= x[i - 1];
        CHECK (rising);
        // Every eighth of the time brings less than the one before
        float before = 0.0f, gain = 1.0f;
        for (size_t i = 1; i <= 8; ++i)
        {
            const float now = x[i * n / 8 - 1];
            CHECK_LT (now - before, gain);
            gain = now - before;
            before = now;
        }
    }
}

TEST_CASE ("adsr: times of zero act on the very next sample")
{
    auto env = makeAdsr (0.0f, 0.0f, 0.25f, 0.0f);
    CHECK (! env.isActive() && env.next() == 0.0f);
    env.gateOn (true);
    CHECK (env.isActive() && ! env.isReleasing());
    CHECK (env.next() == 1.0f);
    CHECK (env.next() == 0.25f);
    CHECK (env.next() == 0.25f);
    env.gateOff();
    CHECK (env.isReleasing());
    CHECK (env.next() == 0.0f);
    CHECK (! env.isActive() && ! env.isReleasing());
    env.gateOff();
    env.kill (5.0f);
    CHECK (! env.isActive());
}

TEST_CASE ("adsr: decay and release are exponential and land on their target exactly on time")
{
    for (float ms : { 2.0f, 60.0f, 600.0f, 15000.0f })
        for (float sustain : { 0.0f, 0.3f, 0.9f })
        {
            auto env = makeAdsr (0.0f, ms, sustain, ms);
            env.gateOn (true);
            CHECK (env.next() == 1.0f);

            const auto n = (size_t) (ms * 48.0f);
            const auto decay = render (env, (int) n + 1);
            const double travel = 1.0 - sustain;
            CHECK (decay[n - 1] == sustain && decay[n] == sustain);
            CHECK (decay[n - 2] >= sustain);
            CHECK_NEAR (decay[n - 2], sustain, 0.35 * travel / (double) n + 1.0e-6);
            for (size_t k = 1; k <= 4; ++k)
                CHECK_NEAR ((decay[k * n / 6 - 1] - sustain) / travel, left ((double) k / 6.0), 0.001);

            env.gateOff();
            if (sustain == 0.0f) { CHECK (! env.isActive()); continue; } // silent already
            const auto release = render (env, (int) n + 1);
            CHECK (release[n - 1] == 0.0f && release[n - 2] > 0.0f);
            CHECK_LT (release[n - 2], 0.35 * sustain / (double) n);
            CHECK_NEAR (release[n / 3 - 1] / sustain, left (1.0 / 3.0), 0.001);
            CHECK (! env.isActive());
        }
}

TEST_CASE ("adsr: gates during attack, decay and release continue from the current value")
{
    auto env = makeAdsr (100.0f, 100.0f, 0.6f, 100.0f);
    env.gateOn (true);
    float last = render (env, 1200).back(); // 25 of 100 ms
    CHECK_NEAR (last, 1.0 - left (0.25), 0.001);

    env.gateOff();
    auto x = render (env, 1600);
    CHECK_LT (largestStep (x, last), 0.001);
    CHECK_NEAR (x.back(), left (1.0 / 3.0) * last, 0.001);

    last = x.back();
    env.gateOn (false);
    x = render (env, 4799);
    CHECK (x[0] > last);
    CHECK_LT (largestStep (x, last), 0.001);
    CHECK (*std::max_element (x.begin(), x.end()) == 1.0f); // sooner than from zero

    last = x.back();
    CHECK (last < 1.0f);
    env.gateOn (false);
    x = render (env, 4800);
    CHECK (x[0] > last && *std::max_element (x.begin(), x.end()) == 1.0f);

    env.gateOn (true);
    CHECK_LT (env.next(), 0.001); // from zero when asked to
}

TEST_CASE ("adsr: a new time bends the running segment, a new sustain level is approached smoothly")
{
    // Attack: 50 of 100 ms done, the rest at double speed
    auto env = makeAdsr (100.0f, 100.0f, 0.5f, 100.0f);
    env.gateOn (true);
    float last = render (env, 2400).back();
    env.setParams (50.0f, 100.0f, 0.5f, 100.0f);
    auto x = render (env, 1200);
    CHECK_LT (largestStep (x, last), 0.001);
    CHECK (x[1198] < 1.0f && x[1199] == 1.0f);

    // Decay: the same, and a sustain level above the current value turns it around
    last = render (env, 2400).back();
    env.setParams (50.0f, 50.0f, 0.5f, 100.0f);
    x = render (env, 1200);
    CHECK_LT (largestStep (x, last), 0.001);
    CHECK (x[1198] > 0.5f && x[1199] == 0.5f);

    // Sustain: a full-scale jump of the knob is over in 20 ms without a step in the sound
    last = 0.5f;
    for (float level : { 1.0f, 0.0f, 0.7f })
    {
        env.setParams (50.0f, 50.0f, level, 100.0f);
        x = render (env, 960);
        INFO ("sustain %.1f -> %.1f: largest step %.4f", last, level, largestStep (x, last));
        CHECK_LT (largestStep (x, last), 0.0075 * std::fabs (level - last));
        CHECK (x.back() == level);
        last = level;
    }

    // Times of other stages do not touch the current one
    env.gateOff();
    auto undisturbed = env;
    env.setParams (1.0f, 2.0f, 0.1f, 100.0f);
    CHECK (render (env, 5000) == render (undisturbed, 5000));
}

TEST_CASE ("adsr: kill is a straight line to zero from any stage")
{
    for (int stage = 0; stage < 4; ++stage)
    {
        auto env = makeAdsr (20.0f, 50.0f, 0.5f, 80.0f);
        env.gateOn (true);
        if (stage < 3) env.advance (stage == 0 ? 400 : stage == 1 ? 1500 : 10000); // attack, decay, sustain
        else           { env.advance (10000); env.gateOff(); env.advance (300); }  // release
        const float from = env.value();
        env.kill (5.0f);
        CHECK (env.isActive() && env.isReleasing());
        const auto x = render (env, 241);
        double deviation = 0.0;
        for (size_t i = 0; i < 240; ++i) deviation = std::max (deviation, std::fabs (x[i] - from * (1.0 - (double) (i + 1) / 240.0)));
        INFO ("from %.3f: %.1e off a straight line", from, deviation);
        CHECK_LT (deviation, 5.0e-5);
        CHECK (x[238] > 0.0f && x[239] == 0.0f && x[240] == 0.0f);
        CHECK (! env.isActive());
    }
    auto env = makeAdsr (0.0f, 50.0f, 0.5f, 80.0f);
    env.gateOn (true);
    env.next();
    env.kill (0.0f);
    CHECK (env.next() == 0.0f && ! env.isActive());
}

TEST_CASE ("adsr: next, process and advance agree through random gates and parameter jumps")
{
    Rng rng;
    auto randomTime = [&rng] { return rng.next01() < 0.2f ? 0.0f : 300.0f * (rng.next01() * rng.next01()); };
    double worstBlock = 0.0, worstSkip = 0.0;
    auto a = makeAdsr (0.0f, 0.0f, 1.0f, 0.0f), b = a, c = a;
    bool sameState = true, inRange = true;

    for (int round = 0; round < 3000; ++round)
    {
        const uint32_t event = rng.nextU32() % 7;
        const float t1 = randomTime(), t2 = randomTime(), t3 = randomTime(), level = rng.next01();
        for (auto* e : { &a, &b, &c })
        {
            if (event == 0) e->gateOn (true);
            if (event == 1) e->gateOn (false);
            if (event == 2) e->gateOff();
            if (event == 3) e->kill (t1);
            if (event >= 4) e->setParams (t1, t2, level, t3);
        }
        const int n = 1 + (int) (4000.0f * (rng.next01() * rng.next01()));
        std::vector<float> x ((size_t) n), y ((size_t) n);
        for (auto& v : x) v = a.next();
        for (int pos = 0; pos < n;)
        {
            const int block = std::min (n - pos, 1 + (int) (rng.nextU32() % 64));
            b.process (y.data() + pos, block);
            pos += block;
        }
        const float skipped = c.advance (n);
        for (size_t i = 0; i < x.size(); ++i)
        {
            worstBlock = std::max (worstBlock, (double) std::fabs (x[i] - y[i]));
            inRange = inRange && y[i] >= 0.0f && y[i] <= 1.0f; // false for NaN as well
        }
        worstSkip = std::max (worstSkip, (double) std::fabs (x.back() - skipped));
        sameState = sameState && a.isActive() == c.isActive() && a.isReleasing() == b.isReleasing();
    }
    INFO ("largest difference to next(): process %.1e, advance %.1e", worstBlock, worstSkip);
    CHECK_LT (worstBlock, 1.0e-6);
    CHECK_LT (worstSkip, 1.0e-6);
    CHECK (sameState);
    CHECK (inRange);
}

TEST_CASE ("adsr: the slowest segments stay accurate at the highest rates")
{
    // 15 s at 4 x 192 kHz: the value moves by 1e-9 per sample at the end
    const double rate = 768000.0;
    const int n = 15 * 768000;
    auto env = makeAdsr (10000.0f, 15000.0f, 0.2f, 15000.0f, rate);
    env.gateOn (true);
    env.advance (7679999);
    CHECK (env.value() <= 1.0f && env.next() == 1.0f);

    auto skipping = env;
    double worst = 0.0;
    float block[64];
    for (int i = 0; i < n / 64; ++i)
    {
        env.process (block, 64);
        worst = std::max (worst, (double) std::fabs (block[63] - skipping.advance (64)));
    }
    INFO ("after %d samples: %.9f, largest difference to the closed form %.1e", n, block[63], worst);
    CHECK (block[63] == 0.2f && block[62] >= 0.2f);
    CHECK_LT (worst, 1.0e-6);
}

TEST_CASE ("adsr: speed")
{
    std::vector<Adsr> envs (32, makeAdsr (1.0f, 15000.0f, 0.5f, 100.0f, 176400.0));
    for (auto& e : envs) e.gateOn (true);
    float block[64], sum = 0.0f;
    const int rounds = 4000;
    auto t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < rounds; ++i)
        for (auto& e : envs) { e.process (block, 64); sum += block[63]; }
    const std::chrono::duration<double, std::nano> blocks = std::chrono::steady_clock::now() - t0;
    const double perSample = blocks.count() / (rounds * 32.0 * 64.0);
    INFO ("%.2f ns per sample = %.2f %% of a core for 32 envelopes at 176.4 kHz", perSample, perSample * 32.0 * 176400.0 * 1.0e-7);

    t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < rounds; ++i)
        for (auto& e : envs) sum += e.advance (16);
    const std::chrono::duration<double, std::nano> skips = std::chrono::steady_clock::now() - t0;
    INFO ("%.1f ns per advance (16)", skips.count() / (rounds * 32.0));
    CHECK (sum > 0.0f);
}
