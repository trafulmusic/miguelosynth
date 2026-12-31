// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt

#include "support/Analysis.h"
#include "support/MiniTest.h"
#include "engine/Decimator.h"

#include <chrono>

using namespace miguelo;

namespace
{
/** Output level in dB of a unit sine at freqHz pushed through a decimator (base rate 44.1 kHz). */
double decimatedLevel (int factor, double freqHz)
{
    const double rate = 44100.0 * factor;
    const int out = 8192;
    std::vector<float> in ((size_t) (out * factor)), l ((size_t) out), r ((size_t) out);
    for (size_t i = 0; i < in.size(); ++i) in[i] = (float) std::sin (2.0 * analysis::kPi * freqHz * (double) i / rate);
    Decimator d;
    d.prepare (factor);
    d.process (in.data(), in.data(), l.data(), r.data(), out);
    // Measure at the frequency where the tone ends up (aliases fold around multiples of 44.1 kHz)
    const double folded = std::fabs (std::remainder (freqHz, 44100.0));
    return analysis::toDb (analysis::toneAmplitude (l, 1024, 7168, folded, 44100.0));
}
}

TEST_CASE ("decimator: flat passband, 100 dB alias rejection")
{
    for (int factor : { 2, 4 })
    {
        for (double f : { 50.0, 1000.0, 5000.0, 12000.0, 18000.0, 19900.0 })
            CHECK_NEAR (decimatedLevel (factor, f), 0.0, 0.01);
        double worst = -300.0;
        for (double f = 24200.0; f < 22050.0 * factor; f += 517.0)
        {
            if (std::fabs (std::remainder (f, 44100.0)) > 20000.0) continue; // folds above 20 kHz: inaudible
            worst = std::max (worst, decimatedLevel (factor, f));
        }
        INFO ("%dx: worst alias into 0-20 kHz %.1f dB", factor, worst);
        CHECK_LT (worst, -100.0);
    }
}

TEST_CASE ("interpolator: unity gain, images rejected, round trip transparent")
{
    for (int factor : { 2, 4 })
    {
        const int n = 16384;
        const double f = 9973.0;
        std::vector<float> in ((size_t) n), upL ((size_t) (n * factor)), upR ((size_t) (n * factor)), l ((size_t) n), r ((size_t) n);
        for (int i = 0; i < n; ++i) in[(size_t) i] = (float) std::sin (2.0 * analysis::kPi * f * i / 44100.0);

        Interpolator up;
        Decimator down;
        up.prepare (factor);
        down.prepare (factor);
        up.process (in.data(), in.data(), upL.data(), upR.data(), n);
        down.process (upL.data(), upR.data(), l.data(), r.data(), n);

        const auto spec = analysis::spectrumDb (upL, (size_t) (2048 * factor), 8192 * (size_t) factor);
        const double binHz = 44100.0 * factor / (8192.0 * factor);
        double image = -300.0;
        for (size_t b = 0; b < spec.size(); ++b)
            if (std::fabs ((double) b * binHz - f) > 60.0) image = std::max (image, spec[b]);
        INFO ("%dx: worst image %.1f dB, round trip gain %.4f dB", factor, image, analysis::toDb (analysis::toneAmplitude (l, 4096, 8192, f, 44100.0)));
        CHECK_LT (image, -100.0);
        CHECK_NEAR (analysis::toDb (analysis::toneAmplitude (l, 4096, 8192, f, 44100.0)), 0.0, 0.01);
    }
}

TEST_CASE ("decimator: chunked and in-place processing match one big call")
{
    for (int factor : { 1, 2, 4 })
    {
        Rng rng;
        const int out = 1000;
        std::vector<float> in ((size_t) (out * factor)), a ((size_t) out), b ((size_t) out), tmp;
        for (auto& x : in) x = rng.nextBipolar();
        Decimator d1, d2;
        d1.prepare (factor);
        d2.prepare (factor);
        d1.process (in.data(), in.data(), a.data(), b.data(), out);
        std::vector<float> c = in, e = in;
        int pos = 0;
        for (int step = 1; pos < out; step = step % 37 + 5)
        {
            const int n = std::min (step, out - pos);
            d2.process (c.data() + pos * factor, e.data() + pos * factor, c.data() + pos * factor, e.data() + pos * factor, n);
            for (int i = 0; i < n; ++i) CHECK (c[(size_t) (pos * factor + i)] == a[(size_t) (pos + i)]);
            pos += n;
        }
    }
}

TEST_CASE ("band limiter: flat up to 20 kHz, and almost nothing from 24 kHz on")
{
    for (const double rate : { 32000.0, 44100.0, 48000.0, 64000.0, 88200.0, 96000.0, 192000.0, 384000.0 })
    {
        double low = 100.0, high = -100.0, beyond = -300.0;
        for (double f = 500.0; f < 0.495 * rate && f < 80000.0; f += f < 30000.0 ? 500.0 : 3100.0)
        {
            const size_t n = (size_t) (rate * 0.06);
            std::vector<float> l (n), r (n);
            for (size_t i = 0; i < n; ++i)
            {
                l[i] = (float) std::sin (2.0 * analysis::kPi * f * (double) i / rate);
                r[i] = -0.5f * l[i];
            }
            BandLimiter limiter;
            limiter.prepare (rate);
            for (size_t i = 0; i < n; i += 100) limiter.process (l.data() + i, r.data() + i, (int) std::min<size_t> (100, n - i));
            const double level = analysis::toDb (analysis::toneAmplitude (l, n / 3, n / 2, f, rate));
            CHECK_NEAR (analysis::toDb (analysis::toneAmplitude (r, n / 3, n / 2, f, rate) * 2.0), level, 0.01);
            if (f <= BandLimiter::kEdgeHz) { low = std::min (low, level); high = std::max (high, level); }
            else if (f >= 1.2 * BandLimiter::kEdgeHz) beyond = std::max (beyond, level);
        }
        INFO ("%.0f Hz: %.3f to %.3f dB, then %.0f dB", rate, low, high, beyond);
        CHECK_GT (low, -0.015);
        CHECK_LT (high, 0.015);
        CHECK_LT (beyond, -49.0);
    }
}

TEST_CASE ("decimator: speed")
{
    Decimator d;
    d.prepare (2);
    std::vector<float> in (128, 0.1f), l (64), r (64);
    const auto t0 = std::chrono::steady_clock::now();
    const int blocks = 40000;
    for (int i = 0; i < blocks; ++i) d.process (in.data(), in.data(), l.data(), r.data(), 64);
    const double ns = std::chrono::duration<double, std::nano> (std::chrono::steady_clock::now() - t0).count() / (blocks * 64.0);
    INFO ("2x stereo decimation: %.1f ns per output sample", ns);
    CHECK (l[0] != 123.0f);
}
