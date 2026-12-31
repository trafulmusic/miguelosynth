// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt

#include "support/Analysis.h"
#include "support/MiniTest.h"
#include "engine/fx/Chorus.h"
#include "engine/fx/Phaser.h"

#include <chrono>
#include <complex>

using namespace miguelo;
using analysis::toDb;

namespace
{
using Signal = std::vector<float>;
struct Stereo { Signal l, r; };

constexpr double kRates[] { 44100.0, 48000.0, 96000.0, 192000.0 };
constexpr double kFs = 44100.0;

size_t samples (double seconds, double rate) { return (size_t) std::lround (seconds * rate); }

Signal impulse (size_t n, float level)
{
    Signal x (n, 0.0f);
    x[0] = level;
    return x;
}
Signal sine (double freq, double rate, size_t n, double level)
{
    Signal x (n);
    for (size_t i = 0; i < n; ++i) x[i] = (float) (level * std::sin (2.0 * analysis::kPi * freq * (double) i / rate));
    return x;
}
Signal noise (size_t n, float level, uint32_t seed)
{
    Rng rng;
    rng.seed (seed);
    Signal x (n);
    for (auto& v : x) v = level * rng.nextBipolar();
    return x;
}
/** Four-note saw chord, slightly different in each ear, about -12 dBFS peak. */
Stereo sawChord (double rate, size_t n)
{
    Stereo x { Signal (n, 0.0f), Signal (n, 0.0f) };
    int voice = 0;
    for (double note : { 48.0, 52.0, 55.0, 60.0 })
        for (double detune : { -0.06, 0.07 })
        {
            const double inc = midiToHz (note + detune) / rate;
            double phase = 0.137 * ++voice;
            const float left = detune < 0.0 ? 0.045f : 0.02f, right = 0.065f - left;
            for (size_t i = 0; i < n; ++i)
            {
                phase += inc;
                phase -= std::floor (phase);
                const float s = (float) (2.0 * phase - 1.0);
                x.l[i] += left * s;
                x.r[i] += right * s;
            }
        }
    return x;
}

/** Runs x[from, to) through an effect in place, in chunks like the engine's. */
template <class Fx, class Settings>
void run (Fx& fx, const Settings& s, Stereo& x, size_t from, size_t to, size_t chunk = 64)
{
    for (size_t p = from; p < to; p += chunk)
        fx.process (x.l.data() + p, x.r.data() + p, (int) std::min (chunk, to - p), s);
}
template <class Fx, class Settings>
Stereo processed (const Settings& s, Stereo x, double rate, size_t chunk = 64)
{
    Fx fx;
    fx.prepare (rate);
    run (fx, s, x, 0, x.l.size(), chunk);
    return x;
}
template <class Fx, class Settings>
Signal processedMono (const Settings& s, const Signal& x, double rate)
{
    return processed<Fx> (s, { x, x }, rate).l;
}

/** Frequency response at one frequency from (part of) an impulse response. */
std::complex<double> responseAt (const Signal& h, double freq, double rate, size_t start = 0)
{
    const auto step = std::polar (1.0, -2.0 * analysis::kPi * freq / rate);
    std::complex<double> acc = 0.0, w = 1.0;
    for (size_t i = start; i < h.size(); ++i, w *= step) acc += w * (double) h[i];
    return acc;
}

/** Centre of gravity of an impulse response that begins at `start`: its delay in samples. */
double centroid (const Signal& h, size_t start)
{
    double mass = 0.0, moment = 0.0;
    for (size_t i = start; i < h.size(); ++i)
    {
        mass += h[i];
        moment += h[i] * (double) (i - start);
    }
    return moment / mass;
}

double correlation (const Stereo& x, size_t start)
{
    double lr = 0.0, ll = 0.0, rr = 0.0;
    for (size_t i = start; i < x.l.size(); ++i)
    {
        lr += (double) x.l[i] * x.r[i];
        ll += (double) x.l[i] * x.l[i];
        rr += (double) x.r[i] * x.r[i];
    }
    return lr / std::sqrt (ll * rr);
}
double stereoRms (const Stereo& x, size_t start) { return std::hypot (analysis::rms (x.l, start), analysis::rms (x.r, start)); }

/** Static phaser (LFO stopped), equal in both channels. */
PhaserSettings phaser (float centre, float spread, float feedback, float mix = 0.5f)
{
    PhaserSettings s;
    s.on = true;
    s.centerHz = centre;
    s.spread = spread;
    s.lrOffset = 0.0f;
    s.lfoGain = 0.0f;
    s.feedback = feedback;
    s.mix = mix;
    return s;
}
/** Single, so that the left output is one tap. */
ChorusSettings chorus (float delayMs, float rateHz, float depth, float mix = 0.5f)
{
    ChorusSettings s;
    s.on = true;
    s.delayMs = delayMs;
    s.rateHz = rateHz;
    s.depth = depth;
    s.dual = false;
    s.mix = mix;
    return s;
}

/** Position of a notch, searched within +-half an octave around a guess. */
template <class Level> double findNotch (Level level, double guess)
{
    double best = guess, lowest = 1.0e9;
    const auto look = [&] (double f) { if (const double here = level (f); here < lowest) { lowest = here; best = f; } };
    for (int i = -24; i <= 24; ++i) look (guess * std::exp2 (i / 48.0));
    for (double step = 1.0 / 96.0; step > 1.0e-5; step *= 0.6)
        for (double side : { -1.0, 1.0 }) look (best * std::exp2 (side * step));
    return best;
}
double findNotch (const Signal& h, double guess, double rate, size_t start = 0)
{
    return findNotch ([&] (double f) { return std::abs (responseAt (h, f, rate, start)); }, guess);
}
}

//==============================================================================
TEST_CASE ("phaser: response follows the curve of the circuits at every sample rate")
{
    struct Row { float centre, spread, feedback, offset, mix; };
    for (double rate : kRates)
        for (const Row& c : { Row { 480.0f, 0.0f, 0.0f, 0.0f, 1.0f }, Row { 480.0f, 0.25f, 0.0f, 0.1f, 1.0f }, Row { 480.0f, 0.25f, 0.5f, 0.1f, 1.0f }, Row { 480.0f, 0.25f, 1.0f, 0.1f, 1.0f },
                              Row { 2000.0f, 0.1f, 1.0f, -0.2f, 0.5f }, Row { 60.0f, 0.3f, 0.3f, 0.3f, 0.7f }, Row { 0.1f, 1.0f, 0.3f, 1.0f, 0.5f }, Row { 1.0e6f, 1.0f, 0.3f, -1.0f, 0.5f } })
        {
            auto s = phaser (c.centre, c.spread, c.feedback, c.mix);
            s.lrOffset = c.offset;
            const Signal x = impulse (samples (0.5, rate), 0.01f);
            const Stereo h = processed<Phaser> (s, { x, x }, rate);
            double low = 0.0, high = 0.0; // largest errors, notches below -20 dB left out
            for (double f = 30.0; f < 10000.0; f *= 1.03)
                for (bool right : { false, true })
                {
                    const double ideal = toDb (Phaser::gainAt (f, s, right));
                    if (ideal < -20.0) continue;
                    double& worst = f < 6000.0 ? low : high;
                    worst = std::max (worst, std::fabs (toDb (std::abs (responseAt (right ? h.r : h.l, f, rate)) / 0.01) - ideal));
                }
            INFO ("%6.0f Hz: centre %7.1f, spread %.2f, feedback %.1f, offset %+.1f, mix %.1f: off by up to %.2f dB below 6 kHz, %.2f dB up to 10 kHz", rate, c.centre, c.spread, c.feedback, c.offset, c.mix, low, high);
            // The curve belongs to stages that run at 88.2 kHz: exact there, close enough at the other rates
            CHECK_LT (low, rate < 45000.0 ? 0.1 : 0.8);
            CHECK_LT (high, rate < 45000.0 ? 0.1 : 2.0);
        }
}

TEST_CASE ("phaser: three notches down to silence around the centre")
{
    for (double rate : kRates)
        for (float spread : { 0.0f, 0.1f, 0.3f })
        {
            const auto s = phaser (600.0f, spread, 0.0f, 1.0f);
            const Signal h = processedMono<Phaser> (s, impulse (samples (0.5, rate), 0.01f), rate);
            char text[160] {};
            int used = 0;
            for (int i = -1; i <= 1; ++i)
            {
                // Two octaves of all-pass phase separate the notches even without spread
                const double guess = 600.0 * std::exp2 (i * std::hypot (9.75 * spread, 1.9));
                const double ideal = findNotch ([&] (double f) { return Phaser::gainAt (f, s, false); }, guess), notch = findNotch (h, guess, rate);
                const double depth = toDb (std::abs (responseAt (h, notch, rate)) / 0.01);
                used += std::snprintf (text + used, sizeof (text) - (size_t) used, "  %7.1f Hz %6.1f dB", notch, depth);
                CHECK_NEAR (1200.0 * std::log2 (notch / ideal), 0.0, 25.0);
                CHECK_LT (depth, -80.0);
                if (i == 0) CHECK_NEAR (ideal, 600.0, 1.0);
            }
            INFO ("%6.0f Hz: spread %.1f:%s", rate, spread, text);
        }
}

TEST_CASE ("phaser: feedback sharpens the peaks, stays bounded and dies away")
{
    const size_t n = 65536;
    for (float mix : { 0.5f, 1.0f })
        for (float feedback : { 0.0f, 0.5f, 1.0f })
        {
            const auto s = phaser (600.0f, 0.2f, feedback, mix);
            const Signal h = processedMono<Phaser> (s, impulse (n, 0.001f), kFs);
            std::vector<std::complex<double>> spec (n);
            for (size_t i = 0; i < n; ++i) spec[i] = 1000.0 * h[i];
            analysis::fft (spec);
            double top = -300.0, topHz = 0.0;
            for (size_t b = 1; b < n / 2; ++b)
                if (const double db = toDb (std::abs (spec[b])); db > top + 0.01) { top = db; topHz = (double) b * kFs / n; }
            const Signal white = noise (n, 1.0f, 3), y = processedMono<Phaser> (s, white, kFs);
            const double change = toDb (analysis::rms (y, 4410) / analysis::rms (white, 4410)), loudest = analysis::peak (y);
            // The stages do not turn the lowest frequencies, so there is a peak at the bottom end, too
            INFO ("mix %.1f, feedback %.1f: highest peak %+5.1f dB at %6.1f Hz, bottom end %+5.1f dB; full-scale noise changes by %+.1f dB, peak %.1f", mix, feedback, top, topHz, toDb (std::abs (spec[1])), change, loudest);
            CHECK_NEAR (toDb (std::abs (spec[1])), toDb (Phaser::gainAt (0.7, s, false)), 0.2);
            CHECK_LT (top, 11.0);
            CHECK_NEAR (change, 0.0, 3.0); // most of the white noise lies above the last notch, where dry and wet add up
            CHECK_LT (loudest, 5.0);
        }
    for (float centre : { 40.0f, 600.0f })
    {
        Signal burst = noise (88200, 0.5f, 7);
        std::fill (burst.begin() + 44100, burst.end(), 0.0f);
        const Signal y = processedMono<Phaser> (phaser (centre, 0.2f, 1.0f, 1.0f), burst, kFs);
        const double during = toDb (analysis::rms (y, 22050, 22050)), after = toDb (analysis::rms (y, 79380, 8820));
        INFO ("centre %3.0f Hz, feedback 1: noise %.1f dB, 0.9 s after it stops %.1f dB", centre, during, after);
        CHECK_LT (after, during - 60.0);
    }
}

TEST_CASE ("phaser: LFO moves both channels alike, the offset only the right one")
{
    // Impulses at the turning points of a very slow LFO see an almost static filter
    const double lfoHz = 0.05, quarter = 0.25 / lfoHz;
    const auto notchAt = [&] (const PhaserSettings& s, double seconds, double guess, bool right)
    {
        const size_t start = samples (seconds, kFs), n = start + samples (0.1, kFs);
        Stereo x { Signal (n, 0.0f), Signal (n, 0.0f) };
        x.l[start] = x.r[start] = 0.01f;
        x = processed<Phaser> (s, x, kFs);
        return std::log2 (findNotch (right ? x.r : x.l, guess, kFs, start) / 600.0);
    };
    auto s = phaser (600.0f, 0.2f, 0.0f);
    s.rateHz = (float) lfoHz;
    for (float gain : { 0.0f, 0.05f, 0.1f })
    {
        s.lfoGain = gain;
        const double swing = 20.0 * gain;
        for (bool right : { false, true })
        {
            const double high = notchAt (s, quarter, 600.0 * std::exp2 (swing), right), low = notchAt (s, 3.0 * quarter, 600.0 * std::exp2 (-swing), right);
            INFO ("LFO gain %.2f, %s: middle notch sweeps %+.2f..%+.2f octaves", gain, right ? "right" : "left", low, high);
            CHECK_NEAR (high, swing, 0.02);
            CHECK_NEAR (low, -swing, 0.02);
        }
    }
    s.lfoGain = 0.0f;
    for (float offset : { -0.2f, 0.1f })
    {
        s.lrOffset = offset;
        const double left = notchAt (s, 0.0, 600.0, false), right = notchAt (s, 0.0, 600.0 * std::exp2 (9.75 * offset), true);
        INFO ("offset %+.1f: middle notch left %+.2f, right %+.2f octaves", offset, left, right);
        CHECK_NEAR (left, 0.0, 0.01);
        CHECK_NEAR (right, 9.75 * offset, 0.01);
    }
}

TEST_CASE ("phaser: a moving filter adds no zipper noise")
{
    const size_t n = 131072, start = 22050;
    // LFO inside, and centre frequency moved from outside in steps of one chunk (engine modulation)
    auto s = phaser (800.0f, 0.2f, 0.3f);
    s.lfoGain = 0.15f;
    s.rateHz = 0.25f;
    const auto inside = analysis::spectrumDb (processedMono<Phaser> (s, sine (5000.0, kFs, n + start, 0.1), kFs), start, n);
    Phaser fx;
    fx.prepare (kFs);
    Stereo x { sine (5000.0, kFs, n + start, 0.1), Signal (n + start, 0.0f) };
    x.r = x.l;
    for (size_t p = 0; p < x.l.size(); p += 64)
    {
        const double lfo = std::sin (2.0 * analysis::kPi * 3.0 * (double) p / kFs);
        run (fx, phaser ((float) (800.0 * std::exp2 (2.0 * lfo)), 0.2f, 0.3f), x, p, std::min (p + 64, x.l.size()));
    }
    const auto outside = analysis::spectrumDb (x.l, start, n);
    const auto worst = [&] (const std::vector<double>& spec)
    {
        double top = -300.0;
        for (size_t b = 0; b < spec.size(); ++b)
            if (std::fabs ((double) b * kFs / (double) n - 5000.0) > 600.0) top = std::max (top, spec[b] + 20.0);
        return top;
    };
    INFO ("5 kHz sine, worst product away from the tone: own LFO %.1f dBc, centre moved by the engine %.1f dBc", worst (inside), worst (outside));
    CHECK_LT (worst (inside), -90.0);
    CHECK_LT (worst (outside), -75.0);
}

TEST_CASE ("phaser: a centre that falls to the bottom leaves no offset behind")
{
    const double rate = 48000.0;
    const size_t half = samples (0.5, rate);
    for (float feedback : { 0.0f, 0.3f, 1.0f })
    {
        Stereo x = sawChord (rate, 5 * half);
        for (auto* side : { &x.l, &x.r }) std::fill (side->begin() + (long) (2 * half), side->end(), 0.0f);
        Phaser fx;
        fx.prepare (rate);
        run (fx, phaser (500.0f, 0.4f, feedback), x, 0, half);
        run (fx, phaser (0.02f, 0.4f, feedback), x, half, x.l.size());
        const double rest = toDb (analysis::peak (x.l, 4 * half));
        INFO ("feedback %.1f: %.1f dBFS one second after the sound", feedback, std::max (-200.0, rest));
        CHECK_LT (rest, -60.0);
    }
}

//==============================================================================
TEST_CASE ("chorus: delay is exact at every sample rate")
{
    for (double rate : kRates)
        for (float ms : { 1.0f, 2.5f, 12.0f, 40.0f })
        {
            const Signal x = impulse (samples (0.1, rate), 0.01f);
            const Signal wet = processedMono<Chorus> (chorus (ms, 1.0f, 0.0f, 1.0f), x, rate), dry = processedMono<Chorus> (chorus (ms, 1.0f, 0.0f, 0.0f), x, rate);
            const auto phaseDelay = [&] (double f) { return -std::arg (responseAt (wet, f, rate) / responseAt (dry, f, rate)) / (2.0 * analysis::kPi * f); };
            // 10 Hz is unambiguous up to 50 ms, 1 kHz is precise
            const double coarse = phaseDelay (10.0), fine = phaseDelay (1000.0), delay = 1000.0 * (fine + std::round ((coarse - fine) * 1000.0) / 1000.0);
            if (ms > 1.0f && ms < 40.0f) INFO ("%6.0f Hz: delay %.1f ms measured as %.5f ms", rate, ms, delay);
            CHECK_NEAR (delay, ms, 0.0005);
        }
}

TEST_CASE ("chorus: moving taps stay as bright and clean as the dry signal")
{
    for (double rate : kRates)
    {
        const auto s = chorus (12.0f, 1.0f, 0.6f, 1.0f);
        char text[160] {};
        int used = 0;
        for (double f : { 100.0, 5000.0, 10000.0, 15000.0, 18000.0 })
        {
            const size_t start = samples (0.2, rate);
            const Signal y = processedMono<Chorus> (s, sine (f, rate, start + samples (1.0, rate), 0.25), rate); // one LFO cycle
            const double loss = toDb (analysis::rms (y, start) / (0.25 * std::sqrt (0.5)));
            used += std::snprintf (text + used, sizeof (text) - (size_t) used, "  %5.0f Hz %+.3f dB", f, loss);
            CHECK_NEAR (loss, 0.0, 0.2);
        }
        INFO ("%6.0f Hz, average over the sweep:%s", rate, text);
    }
    const size_t n = 131072, start = 22050;
    for (double f : { 1000.0, 10000.0 })
    {
        const auto spec = analysis::spectrumDb (processedMono<Chorus> (chorus (12.0f, 0.4f, 1.0f, 1.0f), sine (f, kFs, n + start, 0.5), kFs), start, n);
        double worst = -300.0;
        for (size_t b = 0; b < spec.size(); ++b)
            if (std::fabs ((double) b * kFs / (double) n - f) > 0.035 * f + 100.0) worst = std::max (worst, spec[b] + 6.02);
        INFO ("%5.0f Hz sine at full depth: worst product outside the vibrato %.1f dBc", f, worst);
        CHECK_LT (worst, -90.0);
    }
}

TEST_CASE ("chorus: swing grows with the fourth power of the depth and leaves room before zero")
{
    CHECK_NEAR (Chorus::swingMs (40.0, 0.013, 0.5), 2.5, 1.0e-6);
    CHECK_NEAR (Chorus::swingMs (12.0, 1.0, 0.6) / Chorus::swingMs (12.0, 1.0, 0.3), 16.0, 1.0e-6);
    struct Row { float ms, hz, depth; double swing; };
    for (const Row& c : { Row { 12.0f, 0.4f, 0.5f, 1.577 }, Row { 12.0f, 0.4f, 1.0f, 11.28 }, Row { 1.0f, 0.5f, 1.0f, 0.94 }, Row { 40.0f, 0.2f, 1.0f, 28.24 }, Row { 5.0f, 5.5f, 0.6f, 1.812 }, Row { 40.0f, 27.0f, 0.8f, 2.918 }, Row { 12.0f, 5.0f, 0.0f, 0.0 } })
    {
        // Delay range: impulses that leave the line at the turning points of the LFO
        const auto s = chorus (c.ms, c.hz, c.depth, 1.0f);
        const double period = 1.0 / c.hz, swing = Chorus::swingMs (c.ms, c.hz, c.depth);
        double measured[2] {};
        for (int turn = 0; turn < 2; ++turn)
        {
            const double turnAt = turn == 0 ? 0.75 : 0.25, turnTime = turnAt * period + std::ceil ((0.1 - turnAt * period) / period) * period;
            const size_t at = samples (turnTime - 0.001 * (c.ms + (turn == 0 ? -swing : swing)), kFs);
            Signal x (samples (turnTime + 0.1, kFs), 0.0f);
            x[at] = 1.0f;
            auto dry = s;
            dry.mix = 0.0f;
            measured[turn] = 1000.0 * (centroid (processedMono<Chorus> (s, x, kFs), at) - centroid (processedMono<Chorus> (dry, x, kFs), at)) / kFs;
        }
        INFO ("%4.0f ms, %4.1f Hz, depth %.1f: delay %6.2f..%6.2f ms", c.ms, c.hz, c.depth, measured[0], measured[1]);
        CHECK_NEAR (swing, c.swing, 0.01);
        CHECK_NEAR (measured[0], c.ms - swing, 0.02);
        CHECK_NEAR (measured[1], c.ms + swing, 0.02);
    }
}

TEST_CASE ("chorus: every tap has its own delay and phase")
{
    // An impulse comes out twice per channel: when does it leave the taps, and what was their delay then?
    auto s = chorus (12.0f, 2.0f, 0.6f, 1.0f);
    s.dual = true;
    const double swing = Chorus::swingMs (12.0, 2.0, 0.6);
    for (double seconds : { 0.1, 0.2, 0.33, 0.47 })
    {
        const size_t at = samples (seconds, kFs);
        Stereo x { Signal (at + 2205, 0.0f), Signal (at + 2205, 0.0f) };
        x.l[at] = x.r[at] = 1.0f;
        x = processed<Chorus> (s, x, kFs);
        char text[160] {};
        int used = 0;
        for (int tap = 0; tap < 4; ++tap)
        {
            const Signal& y = tap % 2 == 0 ? x.l : x.r;
            const double middle = tap < 2 ? 12.0 : 18.0, turns[] { 0.0, 0.25, 0.375, 0.125 };
            size_t out = at + samples (0.001 * (middle - 3.0), kFs);
            for (size_t i = out; i < at + samples (0.001 * (middle + 3.0), kFs); ++i) if (std::fabs (y[i]) > std::fabs (y[out])) out = i;
            const double left = (double) out - 4.0; // the oversampling filters take about four samples
            const double measured = 1000.0 * (left - (double) at) / kFs, expected = middle + swing * std::sin (2.0 * analysis::kPi * (2.0 * left / kFs + turns[tap]));
            used += std::snprintf (text + used, sizeof (text) - (size_t) used, "  %6.2f (%6.2f)", measured, expected);
            CHECK_NEAR (measured, expected, 0.05);
        }
        INFO ("impulse at %.2f s: delays of left 1, right 1, left 2, right 2 (expected) in ms:%s", seconds, text);
    }
}

TEST_CASE ("chorus: loudness holds for every mix, depth and for dual on or off")
{
    const Stereo x = sawChord (kFs, 132300);
    const double reference = stereoRms (x, 22050);
    for (float depth : { 0.1f, 0.5f, 1.0f })
        for (bool dual : { false, true })
        {
            char text[96] {};
            int used = 0;
            for (float mix : { 0.0f, 0.25f, 0.5f, 0.75f, 1.0f })
            {
                auto s = chorus (12.0f, 1.0f, depth, mix);
                s.dual = dual;
                const double change = toDb (stereoRms (processed<Chorus> (s, x, kFs), 22050) / reference);
                used += std::snprintf (text + used, sizeof (text) - (size_t) used, "  %+.1f", change);
                CHECK_NEAR (change, 0.0, 2.5);
            }
            INFO ("depth %.1f, %s taps: level change at mix 0 / .25 / .5 / .75 / 1 (dB):%s", depth, dual ? "four" : "two ", text);
        }
}

TEST_CASE ("chorus: feedback flanges, stays bounded and dies away")
{
    const size_t n = 131072;
    for (bool dual : { false, true })
        for (float feedback : { 0.0f, 0.3f, 0.6f, 1.0f })
        {
            auto s = chorus (2.0f, 1.0f, 0.0f, 1.0f);
            s.feedback = feedback;
            s.dual = dual;
            const Signal h = processedMono<Chorus> (s, impulse (n, 0.001f), kFs);
            const auto level = [&] (double f) { return toDb (1000.0 * std::abs (responseAt (h, f, kFs))); };
            double bottom = -300.0;
            for (double f = 0.5; f < 8.0; f += 0.5) bottom = std::max (bottom, level (f));
            const double loud = analysis::peak (processedMono<Chorus> (s, noise (44100, 1.0f, 3), kFs));
            // The average of both taps comes back: 500 Hz is in phase for the first (one period) and out of phase for the second one
            const double comb = 1.0 / (1.0 + 0.85 * feedback), peak = toDb (comb * (dual ? 1.5 : 1.0) / (1.0 - 0.98 * feedback));
            double top = -300.0; // the filters in the loop move the highest peak by a few cents and take half a dB off it
            for (double f = 990.0; f < 1010.0; f += 0.25) top = std::max (top, level (f));
            INFO ("%s, feedback %.1f: 500 Hz %+6.1f dB, peak at 1 kHz %+5.1f dB (expected %+5.1f), highest gain below 8 Hz %+.1f dB, full-scale noise comes out at %.2f", dual ? "dual  " : "single", feedback, level (500.0), top, peak, bottom, loud);
            CHECK_NEAR (top, peak, 0.8);
            if (dual) CHECK_LT (level (500.0), -40.0);
            CHECK_LT (bottom, dual ? 4.0 : 0.5);
            CHECK_LT (loud, 8.0);
        }
    auto s = chorus (5.0f, 0.3f, 0.3f, 1.0f);
    s.feedback = 1.0f;
    Signal burst = noise (132300, 0.5f, 7);
    std::fill (burst.begin() + 44100, burst.end(), 0.0f);
    const Signal y = processedMono<Chorus> (s, burst, kFs);
    const double during = toDb (analysis::rms (y, 22050, 22050)), after = toDb (analysis::rms (y, 123480, 8820));
    INFO ("5 ms, feedback 1: noise %.1f dB, 1.9 s after it stops %.1f dB", during, after);
    CHECK_LT (after, during - 60.0);
}

TEST_CASE ("chorus: delay changes glide while it sounds and are immediate after silence")
{
    const auto from = chorus (5.0f, 1.0f, 0.0f, 1.0f), to = chorus (30.0f, 1.0f, 0.0f, 1.0f);
    const auto delayAfter = [&] (bool sounding)
    {
        Chorus fx;
        fx.prepare (kFs);
        const size_t half = 11025, n = 2 * half;
        Stereo x { Signal (n, 0.0f), Signal (n, 0.0f) };
        for (size_t i = 0; i < (sounding ? half - 2048 : (size_t) 2048); ++i) x.l[i] = x.r[i] = 0.1f;
        x.l[half] += 1.0f;
        run (fx, from, x, 0, half);
        run (fx, to, x, half, n);
        size_t at = half;
        for (size_t i = half; i < n; ++i) if (std::fabs (x.l[i]) > std::fabs (x.l[at])) at = i;
        return 1000.0 * (double) (at - half) / kFs;
    };
    INFO ("jump from 5 to 30 ms: first impulse after it is delayed by %.1f ms while sounding, %.1f ms after silence", delayAfter (true), delayAfter (false));
    CHECK_LT (delayAfter (true), 15.0);
    CHECK_NEAR (delayAfter (false), 30.0, 0.2);
}

//==============================================================================
TEST_CASE ("modulation effects: width goes from mono to wide")
{
    // The phaser adds to its input, which keeps its own width: start from mono
    Stereo x = sawChord (kFs, 176400);
    x.r = x.l;
    double previousPhaser = 1.1, previousChorus = 1.1;
    for (float width : { 0.0f, 0.5f, 1.0f })
    {
        PhaserSettings p = phaser (800.0f, 0.4f, 0.3f, 1.0f);
        p.lfoGain = 0.4f;
        p.rateHz = 0.5f;
        p.lrOffset = 0.3f;
        p.width = width;
        ChorusSettings c = chorus (12.0f, 0.5f, 0.6f, 1.0f);
        c.width = width;
        double wet[2], half[2];
        for (int i = 0; i < 2; ++i)
        {
            c.dual = true;
            const Stereo y = i == 0 ? processed<Phaser> (p, x, kFs) : processed<Chorus> (c, x, kFs);
            p.mix = c.mix = 0.5f;
            wet[i] = correlation (y, 22050);
            half[i] = correlation (i == 0 ? processed<Phaser> (p, x, kFs) : processed<Chorus> (c, x, kFs), 22050);
            p.mix = c.mix = 1.0f;
            if (width <= 0.0f)
            {
                double difference = 0.0;
                for (size_t k = 0; k < y.l.size(); ++k) difference = std::max (difference, std::fabs ((double) y.l[k] - y.r[k]));
                CHECK_LT (difference, 1.0e-6);
            }
        }
        INFO ("width %.1f: correlation at mix 1 / 0.5: phaser %+.3f / %+.3f, chorus %+.3f / %+.3f", width, wet[0], half[0], wet[1], half[1]);
        CHECK_LT (wet[0], previousPhaser - 0.05);
        CHECK_LT (wet[1], previousChorus - 0.05);
        previousPhaser = wet[0];
        previousChorus = wet[1];
    }
    CHECK_LT (previousPhaser, 0.5);
    CHECK_LT (previousChorus, 0.5);
}

namespace
{
template <class Fx, class Settings>
void checkOffIsUntouched (Settings on)
{
    Settings off = on;
    off.on = false;
    const Stereo x { noise (22050, 0.5f, 1), noise (22050, 0.5f, 2) };
    const Stereo y = processed<Fx> (off, x, kFs);
    CHECK (y.l == x.l && y.r == x.r);

    Fx fx;
    fx.prepare (kFs);
    Stereo z = x;
    run (fx, on, z, 0, 8000);
    run (fx, off, z, 8000, z.l.size());
    const size_t gone = 8000 + 512; // fade of 10 ms plus one chunk
    CHECK (std::equal (z.l.begin() + (std::ptrdiff_t) gone, z.l.end(), x.l.begin() + (std::ptrdiff_t) gone));
    CHECK (std::equal (z.r.begin() + (std::ptrdiff_t) gone, z.r.end(), x.r.begin() + (std::ptrdiff_t) gone));
    CHECK (! std::equal (z.l.begin(), z.l.begin() + 8000, x.l.begin()));
}

/** Peak above 3 kHz in dBFS while a -6 dBFS sine at 110 Hz plays and the settings jump back and forth. */
template <class Fx, class Settings>
double clickLevel (const Settings& a, const Settings& b)
{
    const size_t part = 11025;
    double worst = 0.0;
    for (double phase : { 0.0, 0.25 })
    {
        Stereo x { sine (110.0, kFs, 5 * part, 0.5), {} };
        std::rotate (x.l.begin(), x.l.begin() + (std::ptrdiff_t) std::lround (phase * kFs / 110.0), x.l.end());
        x.r = x.l;
        Fx fx;
        fx.prepare (kFs);
        for (size_t i = 0; i < 4; ++i) run (fx, i % 2 == 0 ? a : b, x, i * part, (i + 1) * part);

        // Butterworth high-pass of order 8
        std::vector<double> y (x.l.begin(), x.l.begin() + (std::ptrdiff_t) (4 * part));
        const double k = std::tan (analysis::kPi * 3000.0 / kFs);
        for (double q : { 0.50980, 0.60134, 0.89998, 2.56292 })
        {
            const double norm = 1.0 / (1.0 + k / q + k * k), a1 = 2.0 * (k * k - 1.0) * norm, a2 = (1.0 - k / q + k * k) * norm;
            double s1 = 0.0, s2 = 0.0;
            for (auto& v : y)
            {
                const double in = v, out = norm * in + s1;
                s1 = -2.0 * norm * in - a1 * out + s2;
                s2 = norm * in - a2 * out;
                v = out;
            }
        }
        for (size_t i = part - 200; i < y.size(); ++i) worst = std::max (worst, std::fabs (y[i]));
    }
    return toDb (worst);
}

template <class Fx, class Settings, class EditA, class EditB>
void checkJump (const char* name, const Settings& base, EditA editA, EditB editB, double limitDb = -60.0)
{
    Settings a = base, b = base;
    editA (a);
    editB (b);
    const double level = clickLevel<Fx> (a, b);
    INFO ("%-34s %6.1f dBFS", name, level);
    CHECK_LT (level, limitDb);
}
}

TEST_CASE ("modulation effects: bit-identical when off")
{
    PhaserSettings p;
    p.on = true;
    checkOffIsUntouched<Phaser> (p);
    ChorusSettings c;
    c.on = true;
    c.feedback = 0.5f;
    checkOffIsUntouched<Chorus> (c);
}

TEST_CASE ("phaser: no clicks when settings jump")
{
    using S = PhaserSettings;
    const S base = phaser (800.0f, 0.4f, 0.3f);
    checkJump<Phaser> ("on / off", base, [] (S&) {}, [] (S& s) { s.on = false; });
    checkJump<Phaser> ("on / off, feedback 1", phaser (800.0f, 0.4f, 1.0f), [] (S&) {}, [] (S& s) { s.on = false; });
    checkJump<Phaser> ("centre 0.02 Hz / 10 MHz", base, [] (S& s) { s.centerHz = 0.02f; }, [] (S& s) { s.centerHz = 1.0e7f; });
    checkJump<Phaser> ("centre 40 / 12000 Hz", base, [] (S& s) { s.centerHz = 40.0f; }, [] (S& s) { s.centerHz = 12000.0f; });
    checkJump<Phaser> ("centre 400 / 800 Hz", base, [] (S& s) { s.centerHz = 400.0f; }, [] (S&) {});
    checkJump<Phaser> ("spread 0 / 1", base, [] (S& s) { s.spread = 0.0f; }, [] (S& s) { s.spread = 1.0f; });
    checkJump<Phaser> ("offset -1 / 1", base, [] (S& s) { s.lrOffset = -1.0f; }, [] (S& s) { s.lrOffset = 1.0f; });
    checkJump<Phaser> ("width 0 / 1, LFO gain 1", base, [] (S& s) { s.lfoGain = 1.0f; s.width = 0.0f; }, [] (S& s) { s.lfoGain = 1.0f; });
    checkJump<Phaser> ("LFO gain 0 / 1", base, [] (S&) {}, [] (S& s) { s.lfoGain = 1.0f; });
    checkJump<Phaser> ("LFO rate 0.01 / 20 Hz, gain 0.1", base, [] (S& s) { s.lfoGain = 0.1f; s.rateHz = 0.01f; }, [] (S& s) { s.lfoGain = 0.1f; s.rateHz = 20.0f; });
    checkJump<Phaser> ("feedback 0 / 1", base, [] (S& s) { s.feedback = 0.0f; }, [] (S& s) { s.feedback = 1.0f; });
    checkJump<Phaser> ("mix 0 / 1", base, [] (S& s) { s.mix = 0.0f; }, [] (S& s) { s.mix = 1.0f; });
    // Not a click but the resonance itself: what it holds at 200 Hz is carried up to 6 kHz
    checkJump<Phaser> ("centre 100 / 3000 Hz, feedback 1", phaser (100.0f, 0.4f, 1.0f), [] (S&) {}, [] (S& s) { s.centerHz = 3000.0f; }, -35.0);
}

TEST_CASE ("chorus: no clicks when settings jump")
{
    using S = ChorusSettings;
    const S base = chorus (12.0f, 0.4f, 0.4f);
    checkJump<Chorus> ("on / off", base, [] (S&) {}, [] (S& s) { s.on = false; });
    checkJump<Chorus> ("on / off, 2 ms, feedback 1", chorus (2.0f, 0.4f, 0.4f), [] (S& s) { s.feedback = 1.0f; }, [] (S& s) { s.on = false; }, -55.0); // the corners of the fade ring on
    checkJump<Chorus> ("on / off, 40 ms, depth 1, mix 1", chorus (40.0f, 0.4f, 1.0f, 1.0f), [] (S&) {}, [] (S& s) { s.on = false; }, -55.0);
    checkJump<Chorus> ("delay 1 / 40 ms", base, [] (S& s) { s.delayMs = 1.0f; }, [] (S& s) { s.delayMs = 40.0f; });
    checkJump<Chorus> ("delay 1 / 40 ms, feedback 0.7", base, [] (S& s) { s.delayMs = 1.0f; s.feedback = 0.7f; }, [] (S& s) { s.delayMs = 40.0f; s.feedback = 0.7f; });
    // Not a click but the glide itself: every round through the shrinking line raises the pitch, up to 3 kHz after 0.2 s
    checkJump<Chorus> ("delay 1 / 40 ms, feedback 1", base, [] (S& s) { s.delayMs = 1.0f; s.feedback = 1.0f; }, [] (S& s) { s.delayMs = 40.0f; s.feedback = 1.0f; }, -35.0);
    checkJump<Chorus> ("LFO rate 0.01 / 20 Hz, depth 1", base, [] (S& s) { s.depth = 1.0f; s.rateHz = 0.01f; }, [] (S& s) { s.depth = 1.0f; s.rateHz = 20.0f; });
    checkJump<Chorus> ("depth 0 / 1", base, [] (S& s) { s.depth = 0.0f; }, [] (S& s) { s.depth = 1.0f; });
    checkJump<Chorus> ("feedback 0 / 1", base, [] (S&) {}, [] (S& s) { s.feedback = 1.0f; });
    checkJump<Chorus> ("width 0 / 1", base, [] (S& s) { s.width = 0.0f; }, [] (S&) {});
    checkJump<Chorus> ("dual off / on", base, [] (S&) {}, [] (S& s) { s.dual = true; });
    checkJump<Chorus> ("mix 0 / 1", base, [] (S& s) { s.mix = 0.0f; }, [] (S& s) { s.mix = 1.0f; });
}

TEST_CASE ("chorus: switching on leaves no gap while the lines fill")
{
    auto on = chorus (40.0f, 0.5f, 0.5f, 1.0f), off = on;
    off.on = false;
    Stereo x { noise (22050, 0.5f, 5), noise (22050, 0.5f, 6) };
    const double level = analysis::rms (x.l);
    Chorus fx;
    fx.prepare (kFs);
    run (fx, off, x, 0, 4410);
    run (fx, on, x, 4410, x.l.size());
    double lowest = 1.0e9;
    for (size_t p = 0; p + 441 <= x.l.size(); p += 110) lowest = std::min (lowest, analysis::rms (x.l, p, 441));
    INFO ("40 ms, mix 1: lowest level over 10 ms while switching on %.1f dB", toDb (lowest / level));
    CHECK_GT (toDb (lowest / level), -5.0);
}

namespace
{
float pick (Rng& rng, float low, float high)
{
    const float x = rng.next01(); // the ends of the range are the interesting part
    return x < 0.25f ? low : x < 0.5f ? high : low + (high - low) * rng.next01();
}
void randomise (Rng& rng, PhaserSettings& s)
{
    s.on = rng.next01() > 0.1f;
    s.centerHz = 0.022f * std::exp2 (pick (rng, 0.0f, 28.8f));
    s.spread = pick (rng, 0.0f, 1.0f);
    s.lrOffset = pick (rng, -1.0f, 1.0f);
    s.width = pick (rng, 0.0f, 1.0f);
    s.rateHz = pick (rng, 0.01f, 20.0f);
    s.lfoGain = pick (rng, 0.0f, 1.0f);
    s.feedback = pick (rng, 0.0f, 1.0f);
    s.mix = pick (rng, 0.0f, 1.0f);
}
void randomise (Rng& rng, ChorusSettings& s)
{
    s.on = rng.next01() > 0.1f;
    s.delayMs = pick (rng, 1.0f, 40.0f);
    s.rateHz = pick (rng, 0.01f, 20.0f);
    s.depth = pick (rng, 0.0f, 1.0f);
    s.feedback = pick (rng, 0.0f, 1.0f);
    s.width = pick (rng, 0.0f, 1.0f);
    s.dual = rng.next01() > 0.5f;
    s.mix = pick (rng, 0.0f, 1.0f);
}

template <class Fx, class Settings>
void checkSurvivesAnything (const char* name)
{
    for (double rate : kRates)
    {
        Rng rng;
        rng.seed (17);
        Fx fx;
        fx.prepare (rate);
        double loudest = 0.0;
        bool finite = true;
        for (int round = 0; round < 400; ++round)
        {
            Settings s;
            randomise (rng, s);
            const size_t n = (size_t) (rng.next01() * 700.0f), kind = (size_t) round % 4; // including n = 0
            Stereo x { noise (n, 8.0f, rng.nextU32()), noise (n, 8.0f, rng.nextU32()) };
            for (size_t i = 0; i < n; ++i)
            {
                if (kind == 1) x.l[i] = x.r[i] = 8.0f;
                if (kind == 2) x.l[i] = std::copysign (8.0f, x.l[i]);
                if (kind == 3) x.l[i] = -(x.r[i] = (i / 97) % 2 == 0 ? 8.0f : -8.0f);
            }
            run (fx, s, x, 0, n, 1 + (size_t) (rng.next01() * 63.0f));
            finite = finite && analysis::allFinite (x.l) && analysis::allFinite (x.r);
            loudest = std::max ({ loudest, analysis::peak (x.l), analysis::peak (x.r) });
        }
        INFO ("%s at %6.0f Hz: input up to 8, settings jumping at random: output up to %.1f", name, rate, loudest);
        CHECK (finite);
        CHECK_LT (loudest, 60.0);
    }
}

template <class Fx, class Settings>
void checkChunkSizes (const Settings& s)
{
    const Stereo x { noise (12000, 0.3f, 1), noise (12000, 0.3f, 2) };
    const Stereo reference = processed<Fx> (s, x, kFs);
    for (size_t chunk : { (size_t) 1, (size_t) 7, (size_t) 33, (size_t) 1000 })
    {
        const Stereo y = processed<Fx> (s, x, kFs, chunk);
        CHECK (y.l == reference.l && y.r == reference.r);
    }
    // reset() must restore the state of a fresh instance
    Fx fx;
    fx.prepare (kFs);
    Stereo first = x, second = x;
    run (fx, s, first, 0, x.l.size());
    fx.reset();
    run (fx, s, second, 0, x.l.size());
    CHECK (second.l == reference.l && second.r == reference.r);
}

template <class Fx, class Settings>
double nanosecondsPerSample (const Settings& s, double rate)
{
    Fx fx;
    fx.prepare (rate);
    const Stereo x { noise (8192, 0.3f, 1), noise (8192, 0.3f, 2) };
    double best = 1.0e9;
    for (int i = 0; i < 40; ++i)
    {
        Stereo y = x;
        const auto start = std::chrono::steady_clock::now();
        run (fx, s, y, 0, y.l.size());
        best = std::min (best, std::chrono::duration<double, std::nano> (std::chrono::steady_clock::now() - start).count() / (double) y.l.size());
    }
    return best;
}
}

TEST_CASE ("modulation effects: finite and bounded for any input and any jump")
{
    checkSurvivesAnything<Phaser, PhaserSettings> ("phaser");
    checkSurvivesAnything<Chorus, ChorusSettings> ("chorus");
}

TEST_CASE ("modulation effects: result does not depend on the chunk size, reset starts afresh")
{
    PhaserSettings p = phaser (800.0f, 0.4f, 0.8f);
    p.lfoGain = 1.0f;
    p.rateHz = 5.0f;
    checkChunkSizes<Phaser> (p);
    ChorusSettings c = chorus (8.0f, 3.0f, 1.0f);
    c.dual = true;
    c.feedback = 0.6f;
    checkChunkSizes<Chorus> (c);
}

TEST_CASE ("modulation effects: speed")
{
    PhaserSettings p;
    p.on = true;
    ChorusSettings c;
    c.on = true;
    for (double rate : { 44100.0, 96000.0 })
    {
        const double phaserNs = nanosecondsPerSample<Phaser> (p, rate), chorusNs = nanosecondsPerSample<Chorus> (c, rate);
        INFO ("%6.0f Hz: phaser %.1f ns, chorus %.1f ns per stereo sample (%.2f %% and %.2f %% of real time)", rate, phaserNs, chorusNs, phaserNs * rate * 1.0e-7, chorusNs * rate * 1.0e-7);
        CHECK_GT (phaserNs, 0.0);
        CHECK_GT (chorusNs, 0.0);
    }
}
