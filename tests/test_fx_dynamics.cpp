// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt
// Distortion, compressor and equaliser.
#include "support/Analysis.h"
#include "support/MiniTest.h"
#include "engine/Simd.h"
#include "engine/fx/Compressor.h"
#include "engine/fx/Distortion.h"
#include "engine/fx/Equalizer.h"

#include <array>
#include <chrono>
#include <initializer_list>
#include <numeric>

using namespace miguelo;

namespace
{
using Signal = std::vector<float>;

constexpr double kRates[] { 44100.0, 48000.0, 96000.0, 192000.0 };
constexpr size_t kChunk = 64; // like the engine

//==============================================================================
// Signals

double fromDb (double db) { return std::pow (10.0, db / 20.0); }

Signal sine (double hz, double peakDb, double sampleRate, size_t n)
{
    Signal x (n);
    for (size_t i = 0; i < n; ++i) x[i] = (float) (fromDb (peakDb) * std::sin (2.0 * analysis::kPi * hz * (double) i / sampleRate));
    return x;
}

/** Partials with amplitudes 1 / k, every step-th of them: 1 = saw, 2 = square. */
Signal chord (std::initializer_list<double> notes, double peakDb, double sampleRate, size_t n, int step = 1)
{
    std::vector<double> sum (n, 0.0);
    double phase = 0.1;
    for (double note : notes)
    {
        phase += 0.37;
        for (int k = 1; k * note < 18000.0; k += step)
        {
            const std::complex<double> turn = std::polar (1.0, 2.0 * analysis::kPi * k * note / sampleRate);
            std::complex<double> z = std::polar (1.0 / k, 2.0 * analysis::kPi * k * phase);
            for (auto& s : sum) { s += z.imag(); z *= turn; }
        }
    }
    double peak = 0.0;
    for (double s : sum) peak = std::max (peak, std::fabs (s));
    Signal x (n);
    for (size_t i = 0; i < n; ++i) x[i] = (float) (sum[i] * fromDb (peakDb) / peak);
    return x;
}

/** The nearest frequency with a whole number of cycles in n samples. */
double onBin (double hz, double sampleRate, size_t n) { return std::round (hz * (double) n / sampleRate) * sampleRate / (double) n; }

//==============================================================================
// Processing

/** Left output of an effect whose settings may change with every chunk. */
template <typename Effect, typename SettingsAt>
Signal automate (Effect& fx, const Signal& in, SettingsAt settingsAt)
{
    Signal l = in, r = in;
    for (size_t pos = 0; pos < l.size(); pos += kChunk)
        fx.process (l.data() + pos, r.data() + pos, (int) std::min (kChunk, l.size() - pos), settingsAt (pos));
    return l;
}

Signal apply (const Signal& in, double sampleRate, const DistortionSettings& s) { Distortion fx; fx.prepare (sampleRate); return automate (fx, in, [&] (size_t) { return s; }); }
Signal apply (const Signal& in, double sampleRate, const CompressorSettings& s) { Compressor fx; fx.prepare (sampleRate); return automate (fx, in, [&] (size_t) { return s; }); }
Signal apply (const Signal& in, double sampleRate, const EqSettings& s)         { Equalizer fx;  fx.prepare (sampleRate); return automate (fx, in, [&] (size_t) { return s; }); }

DistortionSettings distortion (DistType type, float amount, float mix = 1.0f) { return { true, type, amount, mix }; }

constexpr DistType kTypes[] { DistType::Overdrive, DistType::Foldback, DistType::Clip, DistType::Decimate, DistType::BitCrush };
const char* nameOf (DistType t)
{
    static const char* const names[] { "overdrive", "foldback", "clip", "decimate", "bitcrush" };
    return names[(size_t) t];
}

/** What a type makes of a steady input, sample and hold aside. */
double idealOutput (DistType type, double amount, double x)
{
    const double root = std::sqrt (0.5);
    if (type == DistType::Decimate) return root * x;
    if (type == DistType::BitCrush)
    {
        const double steps = std::exp2 (12.5 - 10.0 * amount), step = 64.0 / 3.0 / steps;
        return root * step * std::round (x / step + steps - std::round (steps));
    }
    const double v = x * (1.0 + 200.0 * std::pow (amount, 3.0)) / 4.0, a = std::fabs (v), gain = root * (1.0 + 3.0 * std::pow (1.0 - amount, 4.0));
    return gain * (type == DistType::Clip ? std::clamp (v, -1.0, 1.0) : type == DistType::Foldback ? v / (1.0 + v * v / 4.0) : std::copysign ((a + a * a) / (1.0 + a + a * a), v));
}

//==============================================================================
// Measurements

/** What is left of a signal above 8 kHz (24 dB per octave): shows clicks in low sounds. */
Signal highBand (const Signal& x, double sampleRate)
{
    const double a = 1.0 / (1.0 + 2.0 * analysis::kPi * 8000.0 / sampleRate);
    std::array<double, 4> in {}, out {};
    Signal y (x.size());
    for (size_t i = 0; i < x.size(); ++i)
    {
        double v = x[i];
        for (size_t s = 0; s < 4; ++s)
        {
            out[s] = a * (out[s] + v - in[s]);
            in[s] = v;
            v = out[s];
        }
        y[i] = (float) v;
    }
    return y;
}

/** Peak of the high band in dBFS from one position to another. */
double highPeak (const Signal& x, double sampleRate, size_t from, size_t to) { return analysis::toDb (analysis::peak (highBand (x, sampleRate), from, to - from)); }

/** Response in dB at every bin of a linear effect. */
template <typename Settings>
std::vector<double> responseDb (const Settings& s, double sampleRate, size_t n, float impulse)
{
    Signal x (n, 0.0f);
    x[0] = impulse;
    x = apply (x, sampleRate, s);
    std::vector<std::complex<double>> h (x.begin(), x.end());
    analysis::fft (h);
    std::vector<double> db (n / 2);
    for (size_t i = 0; i < db.size(); ++i) db[i] = analysis::toDb (std::abs (h[i]) / impulse);
    return db;
}

template <typename Effect, typename SettingsAt>
double nanosecondsPerSample (double sampleRate, SettingsAt settingsAt)
{
    Effect fx;
    fx.prepare (sampleRate);
    const Signal in = chord ({ 220.0, 277.2, 329.6 }, -6.0, sampleRate, 8192);
    const int passes = 12;
    const auto start = std::chrono::steady_clock::now();
    for (int i = 0; i < passes; ++i) CHECK (analysis::allFinite (automate (fx, in, settingsAt)));
    return std::chrono::duration<double, std::nano> (std::chrono::steady_clock::now() - start).count() / (passes * (double) in.size());
}
}

//==============================================================================
TEST_CASE ("distortion: off is bit-identical, on and off do not click")
{
    const double rate = 44100.0;
    const Signal in = sine (110.0, -12.0, rate, 40000);
    for (auto type : kTypes)
    {
        Distortion fx;
        fx.prepare (rate);
        auto s = distortion (type, 0.3f);
        const Signal out = automate (fx, in, [&] (size_t pos) { s.on = pos >= 10240 && pos < 25600; return s; });
        CHECK (std::equal (in.begin(), in.begin() + 10240, out.begin()));
        CHECK (std::equal (in.begin() + 27000, in.end(), out.begin() + 27000));
        const double steady = highPeak (out, rate, 14000, 25000), on = highPeak (out, rate, 10240, 14000), off = highPeak (out, rate, 25600, 27000);
        INFO ("%-9s above 8 kHz: steady %.1f, switching on %.1f, off %.1f dBFS", nameOf (type), steady, on, off);
        CHECK_LT (std::max (on, off), std::max (steady + 3.0, -70.0));
    }
}

TEST_CASE ("distortion: changing type, amount and mix does not click")
{
    const double rate = 44100.0;
    const Signal in = sine (110.0, -12.0, rate, 40000);
    auto change = [&] (const char* what, const DistortionSettings& a, const DistortionSettings& b)
    {
        Distortion fx;
        fx.prepare (rate);
        const Signal out = automate (fx, in, [&] (size_t pos) { return pos < 20480 ? a : b; });
        const double before = highPeak (out, rate, 10000, 20000), after = highPeak (out, rate, 30000, 40000), during = highPeak (out, rate, 20480, 30000);
        INFO ("%-28s above 8 kHz: before %.1f, during %.1f, after %.1f dBFS", what, before, during, after);
        CHECK_LT (during, std::max (std::max (before, after) + 3.0, -70.0));
    };
    for (size_t i = 0; i < std::size (kTypes); ++i)
    {
        const auto from = kTypes[i], to = kTypes[(i + 1) % std::size (kTypes)];
        const float most = from == DistType::Decimate || from == DistType::BitCrush ? 0.6f : 1.0f; // higher up their steps grow beyond the sine
        change ((std::string (nameOf (from)) + " -> " + nameOf (to)).c_str(), distortion (from, 0.3f), distortion (to, 0.3f));
        change ((std::string (nameOf (from)) + " none -> much").c_str(), distortion (from, 0.0f), distortion (from, most));
        change ((std::string (nameOf (from)) + " mix 0 -> 1").c_str(), distortion (from, 0.6f, 0.0f), distortion (from, 0.6f, 1.0f));
    }
}

TEST_CASE ("distortion: dry and wet add up without comb filtering")
{
    for (double rate : { 44100.0, 96000.0 })
        for (float mix : { 0.0f, 0.5f, 1.0f })
        {
            const size_t n = 16384;
            const auto h = responseDb (distortion (DistType::Clip, 0.0f, mix), rate, n, 0.01f); // too quiet to be clipped
            const auto first = h.begin() + (long) (100.0 * n / rate), last = h.begin() + (long) (20000.0 * n / rate);
            const auto [low, high] = std::minmax_element (first, last);
            INFO ("%.0f Hz, mix %.1f: %.3f to %.3f dB between 100 Hz and 20 kHz", rate, mix, *low, *high);
            CHECK_LT (*high - *low, 0.05);
            CHECK_NEAR (*low, analysis::toDb (1.0 - mix + std::sqrt (0.5) * mix), 0.05);
        }
}

TEST_CASE ("distortion: every curve with its drive and level")
{
    const size_t n = 16384;
    const double rate = 44100.0, hz = onBin (1000.0, rate, n);
    constexpr int partials = 19;
    for (auto type : { DistType::Overdrive, DistType::Foldback, DistType::Clip, DistType::BitCrush })
        for (float amount : { 0.0f, 0.3f, 0.5f, 0.7f, 1.0f })
        {
            double worst = 0.0, loudest = 0.0, thd = 0.0;
            for (double level : { -24.0, -9.0, 3.0 })
            {
                std::array<std::complex<double>, partials + 1> ideal {};
                for (size_t i = 0; i < n; ++i)
                {
                    const double angle = 2.0 * analysis::kPi * ((double) i + 0.5) / (double) n, y = idealOutput (type, amount, fromDb (level) * std::sin (angle));
                    const std::complex<double> turn = std::polar (1.0, -angle);
                    std::complex<double> z = 2.0 / (double) n;
                    for (auto& x : ideal) { x += y * z; z *= turn; }
                }
                const Signal out = apply (sine (hz, level, rate, 8192 + n), rate, distortion (type, amount));
                double harmonics = 0.0;
                for (int k = 1; k <= partials; ++k)
                {
                    const double a = std::abs (ideal[(size_t) k]);
                    worst = std::max (worst, std::fabs (analysis::toneAmplitude (out, 8192, n, k * hz, rate) - a));
                    loudest = std::max (loudest, a);
                    if (k > 1) harmonics += a * a;
                }
                thd = std::sqrt (harmonics) / std::max (1.0e-9, std::abs (ideal[1]));
            }
            INFO ("%-9s %.1f: all harmonics within %6.1f dBFS of the formula; THD %6.1f dB at +3 dBFS", nameOf (type), amount, analysis::toDb (worst), analysis::toDb (thd));
            CHECK_LT (worst, 0.002 * loudest);
        }
}

TEST_CASE ("distortion: aliases of a full-scale 5 kHz sine")
{
    const size_t n = 16384;
    struct Case { DistType type; float amount; double limit; };
    for (double rate : { 44100.0, 48000.0, 96000.0 })
        for (const Case& c : { Case { DistType::Overdrive, 0.5f, -100.0 }, Case { DistType::Overdrive, 1.0f, -64.0 }, Case { DistType::Foldback, 0.5f, -100.0 },
                               Case { DistType::Foldback, 1.0f, -45.0 }, // peaks of a microsecond, with harmonics as loud as the sine
                               Case { DistType::Clip, 0.5f, -80.0 }, Case { DistType::Clip, 1.0f, -60.0 }, Case { DistType::BitCrush, 0.5f, -60.0 } })
        {
            const size_t bin = (size_t) (5000.0 * n / rate) | 1;
            const auto db = analysis::spectrumDb (apply (sine ((double) bin * rate / n, 0.0, rate, 8192 + n), rate, distortion (c.type, c.amount)), 8192, n);
            double alias = -300.0;
            for (size_t i = 8; (double) i * rate / n < 20000.0; ++i)
            {
                const size_t away = std::min (i % bin, bin - i % bin);
                if (away > 8) alias = std::max (alias, db[i] - db[bin]);
            }
            INFO ("%.0f Hz, %-9s %.1f: worst alias %.1f dB", rate, nameOf (c.type), c.amount, alias);
            CHECK_LT (alias, c.limit);
        }
}

TEST_CASE ("distortion: loudness, peaks and DC over the amount")
{
    const double rate = 44100.0;
    const size_t n = 65536, settled = 32768;
    const Signal quiet = chord ({ onBin (261.63, rate, settled), onBin (329.63, rate, settled), onBin (392.0, rate, settled) }, -12.0, rate, n);
    const Signal loudSaw = chord ({ 110.0 }, 0.0, rate, n), loudSquare = chord ({ 150.0 }, 0.0, rate, n, 2);
    for (auto type : kTypes)
    {
        std::string levels;
        double peak = 0.0, dc = 0.0;
        for (float amount : { 0.0f, 0.2f, 0.4f, 0.6f, 0.8f, 1.0f })
        {
            if (type == DistType::Decimate && amount > 0.7f) continue; // a few held values are no measure of the level
            const auto s = distortion (type, amount);
            const Signal out = apply (quiet, rate, s);
            Signal ideal = quiet;
            for (auto& x : ideal) x = (float) idealOutput (type, amount, x);
            const double offset = std::accumulate (ideal.begin() + settled, ideal.end(), 0.0) / (double) (n - settled); // blocked in the effect
            for (auto& x : ideal) x -= (float) offset;
            const double loudness = analysis::rms (out, settled), expected = analysis::rms (ideal, settled);
            char text[16];
            std::snprintf (text, sizeof (text), " %5.1f", analysis::toDb (loudness));
            levels += text;
            CHECK_NEAR (loudness, expected, 0.03 * expected + 1.0e-6);
            peak = std::max ({ peak, analysis::peak (apply (loudSaw, rate, s)), analysis::peak (apply (loudSquare, rate, s)) });
            double mean = 0.0;
            for (size_t i = settled; i < n; ++i) mean += out[i] / (double) (n - settled);
            dc = std::max (dc, std::fabs (mean));
        }
        INFO ("%-9s chord at -12 dBFS (%.1f RMS):%s dBFS RMS over the amount; full-scale input peaks at %.1f dBFS; DC %.1f dBFS", nameOf (type), analysis::toDb (analysis::rms (quiet, settled)), levels.c_str(), analysis::toDb (peak), analysis::toDb (dc));
        CHECK_LT (analysis::toDb (peak), type == DistType::BitCrush ? 11.0 : 4.0); // its largest step is almost 4 times full scale
        CHECK_LT (analysis::toDb (dc), -55.0);
    }
}

TEST_CASE ("distortion: silence stays silent")
{
    const double rate = 44100.0;
    Signal in = chord ({ 110.0 }, -6.0, rate, 66150);
    std::fill (in.begin() + 22050, in.end(), 0.0f);
    for (auto type : kTypes)
    {
        const Signal out = apply (in, rate, distortion (type, 1.0f));
        INFO ("%-9s %.1f dBFS one second after the sound", nameOf (type), analysis::toDb (analysis::peak (out, 66150 - 2000)));
        CHECK_LT (analysis::toDb (analysis::peak (out, 66150 - 2000)), -140.0);
    }
}

TEST_CASE ("distortion: decimate is an ideal sample and hold at any rate")
{
    const size_t n = 32768;
    for (double rate : { 44100.0, 96000.0 })
        for (float amount : { 0.3f, 0.55f, 0.8f })
        {
            const double hz = onBin (500.0, rate, n), hold = 88200.0 * std::exp2 (-12.0 * amount), gain = std::sqrt (0.5);
            const Signal out = apply (sine (hz, -6.0, rate, 8192 + n), rate, distortion (DistType::Decimate, amount));
            double worst = 0.0;
            for (int k = -3; k <= 3; ++k)
            {
                const double f = std::fabs (k * hold + hz), ideal = gain * fromDb (-6.0) * std::fabs (std::sin (analysis::kPi * hz / hold) / (analysis::kPi * (k + hz / hold)));
                if (f < 18000.0) worst = std::max (worst, std::fabs (analysis::toDb (analysis::toneAmplitude (out, 8192, n, f, rate) / ideal)));
            }
            INFO ("%.0f Hz, amount %.2f: held at %.0f Hz, images within %.3f dB of the theory", rate, amount, hold, worst);
            CHECK_LT (worst, 0.1);
        }
}

TEST_CASE ("distortion: decimate keeps its level at the low rates of a headset")
{
    for (double rate : { 8000.0, 9600.0, 11025.0 })
        for (float amount : { 0.0f, 0.02f, 0.05f })
        {
            const double peak = analysis::toDb (analysis::peak (apply (sine (440.0, -6.0, rate, 3 * (size_t) rate), rate, distortion (DistType::Decimate, amount))));
            INFO ("%.0f Hz, amount %.2f: %.1f dBFS", rate, amount, peak);
            CHECK_NEAR (peak, -9.0, 1.0);
        }
}

TEST_CASE ("distortion: same sound at every sample rate and chunk size")
{
    const double hz = 330.0;
    for (auto type : { DistType::Overdrive, DistType::Foldback, DistType::Clip, DistType::BitCrush })
    {
        std::array<double, 8> reference {};
        for (double rate : kRates)
        {
            const size_t start = (size_t) (0.2 * rate), length = (size_t) (0.3 * rate);
            const Signal out = apply (sine (hz, -9.0, rate, start + length), rate, distortion (type, 0.6f));
            double worst = 0.0;
            for (size_t k = 1; k < reference.size(); ++k)
            {
                const double a = analysis::toneAmplitude (out, start, length, (double) k * hz, rate);
                if (rate == kRates[0]) reference[k] = a;
                worst = std::max (worst, std::fabs (a - reference[k]) / reference[1]);
            }
            INFO ("%-9s %.0f Hz: harmonics differ by %.1f dB", nameOf (type), rate, analysis::toDb (worst));
            CHECK_LT (analysis::toDb (worst), -50.0);
        }
    }
    for (auto type : kTypes)
    {
        const Signal in = chord ({ 220.0, 331.0 }, -6.0, 44100.0, 6000), whole = apply (in, 44100.0, distortion (type, 0.5f));
        Distortion fx;
        fx.prepare (44100.0);
        Signal l = in, r = in;
        size_t step = 1;
        for (size_t pos = 0; pos < in.size(); pos += step, step = step * 7 % 61)
            fx.process (l.data() + pos, r.data() + pos, (int) std::min (step, in.size() - pos), distortion (type, 0.5f));
        double worst = 0.0;
        for (size_t i = 0; i < in.size(); ++i) worst = std::max (worst, std::fabs ((double) l[i] - whole[i]));
        INFO ("%-9s other chunk sizes: within %.1f dB", nameOf (type), analysis::toDb (worst));
        CHECK_LT (worst, 0.01);
    }
}

TEST_CASE ("distortion: speed")
{
    for (double rate : { 44100.0, 96000.0 })
        for (auto type : kTypes)
            INFO ("%.0f Hz, %-9s %.0f ns per stereo sample", rate, nameOf (type), nanosecondsPerSample<Distortion> (rate, [&] (size_t) { return distortion (type, 0.6f); }));
}

//==============================================================================
namespace
{
CompressorSettings compressor (float thresholdDb, float ratio, float attackMs = 10.0f, float releaseMs = 120.0f, float gainDb = 0.0f)
{
    return { true, thresholdDb, ratio, attackMs, releaseMs, gainDb };
}

/** Reduction in dB for a steady RMS level: a 0 dB threshold is at +10 dB RMS, the knee is 6 dB wide. */
double staticReductionDb (const CompressorSettings& s, double rmsDb)
{
    const double over = rmsDb - s.thresholdDb - 10.0;
    return (1.0 - 1.0 / s.ratio) * (over <= -3.0 ? 0.0 : over >= 3.0 ? over : (over + 3.0) * (over + 3.0) / 12.0);
}
double makeUpDb (const CompressorSettings& s) { return s.gainDb - 0.4 * (1.0 - 1.0 / s.ratio) * s.thresholdDb; }

/** The law in double precision: mean power over 3 ms, static curve, attack and release in dB. */
std::vector<double> idealGainDb (const Signal& l, const Signal& r, double sampleRate, const CompressorSettings& s)
{
    auto coeff = [&] (double ms) { return 1.0 - std::exp (-1000.0 / (ms * sampleRate)); };
    std::vector<double> db (l.size());
    double power = 0.0, reduction = 0.0;
    for (size_t i = 0; i < l.size(); ++i)
    {
        power += coeff (3.0) * (0.5 * ((double) l[i] * l[i] + (double) r[i] * r[i]) - power);
        const double wanted = staticReductionDb (s, 10.0 * std::log10 (power + 1.0e-30));
        reduction += coeff (wanted > reduction ? s.attackMs : s.releaseMs) * (wanted - reduction);
        db[i] = makeUpDb (s) - reduction;
    }
    return db;
}

/** Alternates between +level and -level, so that every sample shows the gain. */
Signal probe (double levelDb, size_t n)
{
    Signal x (n);
    for (size_t i = 0; i < n; ++i) x[i] = (float) ((i % 2 == 0 ? 1.0 : -1.0) * fromDb (levelDb));
    return x;
}
}

TEST_CASE ("compressor: static curve")
{
    for (double rate : kRates)
    {
        double worst = 0.0;
        for (auto s : { compressor (-20.0f, 4.0f), compressor (-40.0f, 100.0f, 1.0f, 50.0f), compressor (-10.0f, 1.5f, 5.0f, 50.0f, 6.0f), compressor (0.0f, 100.0f), compressor (-30.0f, 1.0f) })
            for (double in = -48.0; in <= 21.0; in += 3.0) // dB RMS
            {
                const size_t n = (size_t) (0.4 * rate);
                const Signal x = sine (997.0, in + 3.0103, rate, n), out = apply (x, rate, s);
                worst = std::max (worst, std::fabs (analysis::toDb (analysis::rms (out, n - n / 8) / analysis::rms (x, n - n / 8)) - makeUpDb (s) + staticReductionDb (s, in)));
            }
        INFO ("%.0f Hz: within %.3f dB of the ideal soft-knee curve", rate, worst);
        CHECK_LT (worst, 0.12); // the level of a sine moves by 0.1 dB within its cycle
    }
    for (double in : { -30.0, -20.0, -10.0, 0.0, 10.0, 20.0 })
        INFO ("-20 dB 4:1, %5.1f dB RMS in -> %6.2f dB RMS out", in, in + makeUpDb (compressor (-20.0f, 4.0f)) - staticReductionDb (compressor (-20.0f, 4.0f), in));
}

TEST_CASE ("compressor: gain over time follows the law")
{
    for (double rate : kRates)
        for (auto s : { compressor (-20.0f, 4.0f), compressor (-15.0f, 5.0f, 0.1f, 1.0f), compressor (-30.0f, 100.0f, 300.0f, 1000.0f), compressor (0.0f, 2.0f, 5.0f, 50.0f, -3.0f) })
        {
            // Two notes with different channels; rest of the time silence
            const size_t n = (size_t) (0.6 * rate);
            Signal l = chord ({ 110.0, 164.8, 220.0 }, 16.0, rate, n), r = chord ({ 110.0, 138.6, 440.0 }, 6.0, rate, n);
            for (size_t i = 0; i < n; ++i)
                if ((i > n / 4 && i < n / 2) || i > 3 * n / 4) l[i] = r[i] = 0.001f * l[i];
            const auto ideal = idealGainDb (l, r, rate, s);
            const Signal inL = l, inR = r;
            Compressor fx;
            fx.prepare (rate);
            for (size_t pos = 0; pos < n; pos += kChunk) fx.process (l.data() + pos, r.data() + pos, (int) std::min (kChunk, n - pos), s);
            double worst = 0.0;
            for (size_t i = 0; i < n; ++i)
                for (auto [in, out] : { std::pair (inL[i], l[i]), std::pair (inR[i], r[i]) })
                    if (std::fabs (in) > 1.0e-6f) worst = std::max (worst, std::fabs (analysis::toDb (std::fabs (out / in)) - ideal[i]));
            INFO ("%6.0f Hz, attack %5.1f ms, release %6.1f ms: within %.4f dB", rate, s.attackMs, s.releaseMs, worst);
            CHECK_LT (worst, 0.02);
        }
}

TEST_CASE ("compressor: attack and release times")
{
    for (double rate : { 44100.0, 192000.0 })
        for (auto s : { compressor (-10.0f, 5.0f, 0.1f, 1.0f), compressor (-10.0f, 5.0f, 10.0f, 120.0f), compressor (-10.0f, 5.0f, 100.0f, 300.0f), compressor (-10.0f, 5.0f, 300.0f, 1000.0f) })
        {
            // Quiet, then loud, then quiet again
            const size_t loudAt = 2000, quietAt = loudAt + (size_t) (0.001 * rate * (5.0 * s.attackMs + 30.0)), n = quietAt + (size_t) (0.001 * rate * (2.0 * s.releaseMs + 30.0));
            Signal in = probe (-50.0, n);
            const Signal loud = probe (10.0, n);
            std::copy (loud.begin() + (long) loudAt, loud.begin() + (long) quietAt, in.begin() + (long) loudAt);
            const Signal out = apply (in, rate, s);

            // Milliseconds until 63 % of the way from one gain to the other
            auto timeTo = [&] (size_t from, double startDb, double endDb)
            {
                const double level = startDb + (1.0 - std::exp (-1.0)) * (endDb - startDb);
                size_t i = from;
                while (i < n - 1 && (analysis::toDb (std::fabs (out[i] / in[i])) - level) * (endDb - startDb) < 0.0) ++i;
                return 1000.0 * (double) (i - from + 1) / rate;
            };
            const double open = makeUpDb (s), closed = open - staticReductionDb (s, 10.0);
            const double attack = timeTo (loudAt, open, closed), release = timeTo (quietAt, analysis::toDb (std::fabs (out[quietAt - 1])) - 10.0, open);
            INFO ("%.0f Hz: attack %5.1f ms -> %6.2f ms, release %6.1f ms -> %7.2f ms", rate, s.attackMs, attack, s.releaseMs, release);
            // The level detector adds a few ms: it needs 7 ms to fall by 10 dB
            CHECK_GT (attack, s.attackMs);
            CHECK_LT (attack, 1.02 * s.attackMs + 2.5);
            CHECK_GT (release, s.releaseMs);
            CHECK_LT (release, 1.02 * s.releaseMs + 6.0);
        }
}

TEST_CASE ("compressor: low distortion on bass at musical settings")
{
    const double rate = 44100.0;
    const size_t n = 32768;
    for (double note : { 55.0, 110.0, 220.0 })
        for (auto s : { compressor (-20.0f, 4.0f, 0.1f, 1.0f), compressor (-20.0f, 4.0f, 0.1f, 100.0f), compressor (-20.0f, 4.0f, 10.0f, 120.0f), compressor (-20.0f, 4.0f, 50.0f, 250.0f) })
        {
            const double hz = onBin (note, rate, n);
            const size_t bin = (size_t) std::lround (hz * n / rate);
            const auto db = analysis::spectrumDb (apply (sine (hz, 6.0, rate, 3 * n), rate, s), 2 * n, n);
            double harmonics = -300.0;
            for (size_t i = bin + 10; i < db.size(); ++i) harmonics = std::max (harmonics, db[i] - db[bin]);
            INFO ("%5.1f Hz, attack %4.1f ms, release %5.1f ms: loudest product %.1f dB", hz, s.attackMs, s.releaseMs, harmonics);
            if (s.releaseMs >= 100.0f) CHECK_LT (harmonics, s.attackMs < 1.0f ? -35.0 : -40.0); // the gain follows the wave only when told to
        }
}

TEST_CASE ("compressor: a 0 dB threshold leaves normal levels alone, make-up gain lifts quiet sounds, trim is exact")
{
    const double rate = 44100.0;
    for (const Signal& in : { sine (440.0, 9.0, rate, 20000), chord ({ 220.0, 277.2, 329.6 }, 9.0, rate, 20000) }) // up to 6 dB RMS
        CHECK (apply (in, rate, compressor (0.0f, 100.0f)) == in);

    const Signal quiet = sine (440.0, -50.0, rate, 20000);
    for (float threshold : { 0.0f, -10.0f, -20.0f, -30.0f, -40.0f })
    {
        const auto s = compressor (threshold, 100.0f);
        const double gain = analysis::toDb (analysis::peak (apply (quiet, rate, s), 5000) / analysis::peak (quiet, 5000));
        INFO ("threshold %5.1f dB, 100:1: a quiet tone changes by %+.2f dB, one with 0 dB RMS by %+.2f dB, with 10 dB RMS by %+.2f dB", threshold, gain, makeUpDb (s) - staticReductionDb (s, 0.0), makeUpDb (s) - staticReductionDb (s, 10.0));
        CHECK_NEAR (gain, makeUpDb (s), 0.002);
    }
    const Signal trimmed = apply (quiet, rate, compressor (0.0f, 4.0f, 10.0f, 100.0f, -6.0f));
    CHECK_NEAR (analysis::toDb (analysis::peak (trimmed, 5000) / analysis::peak (quiet, 5000)), -6.0, 0.001);
}

TEST_CASE ("compressor: both channels share one gain, slow attack keeps the punch")
{
    const double rate = 44100.0;
    const Signal inL = sine (440.0, 6.0, rate, 30000), inR = sine (310.0, -40.0, rate, 30000);
    auto gains = [&] (const Signal& a, const Signal& b)
    {
        Signal l = a, r = b;
        Compressor fx;
        fx.prepare (rate);
        for (size_t pos = 0; pos < l.size(); pos += kChunk) fx.process (l.data() + pos, r.data() + pos, (int) std::min (kChunk, l.size() - pos), compressor (-24.0f, 6.0f));
        return std::pair (analysis::toDb (analysis::rms (l, 20000) / analysis::rms (a, 20000)), analysis::toDb (analysis::rms (r, 20000) / analysis::rms (b, 20000)));
    };
    const auto [left, right] = gains (inL, inR);
    const double both = gains (inL, inL).first;
    INFO ("loud left, quiet right: gain left %.4f dB, right %.4f dB; loud on both sides %.4f dB", left, right, both);
    CHECK_NEAR (left, right, 0.001);
    CHECK_NEAR (left - both, (1.0 - 1.0 / 6.0) * 3.01, 0.01); // mean power of the channels

    Signal hits = sine (180.0, 10.0, rate, 44100);
    for (size_t i = 0; i < hits.size(); ++i) hits[i] *= (float) std::exp (-(double) (i % 22050) / 6000.0);
    auto punch = [&] (float attackMs)
    {
        const Signal out = apply (hits, rate, compressor (-24.0f, 6.0f, attackMs, 100.0f));
        return analysis::toDb (analysis::peak (out, 22050, 441) / analysis::rms (out, 22050 + 2205, 8820));
    };
    const double fast = punch (0.1f), slow = punch (30.0f);
    INFO ("first 10 ms of a hit over its body: attack 0.1 ms %.1f dB, 30 ms %.1f dB", fast, slow);
    CHECK_GT (slow, fast + 5.0);
}

TEST_CASE ("compressor: switching and turning knobs does not click")
{
    const double rate = 44100.0;
    const Signal in = sine (110.0, 6.0, rate, 40000);
    auto change = [&] (const char* what, const CompressorSettings& a, const CompressorSettings& b)
    {
        Compressor fx;
        fx.prepare (rate);
        const Signal out = automate (fx, in, [&] (size_t pos) { return pos < 20480 ? a : b; });
        INFO ("%-24s above 8 kHz: %.1f dBFS, peak %.2f dBFS", what, highPeak (out, rate, 10000, 40000), analysis::toDb (analysis::peak (out, 10000)));
        CHECK_LT (highPeak (out, rate, 10000, 40000), -65.0);
        if (! a.on) CHECK (std::equal (in.begin(), in.begin() + 20480, out.begin()));
        if (! b.on) CHECK (std::equal (in.begin() + 21000, in.end(), out.begin() + 21000));
    };
    CompressorSettings off;
    change ("on", off, compressor (-30.0f, 10.0f));
    change ("off", compressor (-30.0f, 10.0f), off);
    change ("threshold 0 -> -40 dB", compressor (0.0f, 100.0f), compressor (-40.0f, 100.0f));
    change ("ratio 1 -> 100", compressor (-20.0f, 1.0f), compressor (-20.0f, 100.0f));
    change ("gain -12 -> 12 dB", compressor (-20.0f, 4.0f, 10.0f, 120.0f, -12.0f), compressor (-20.0f, 4.0f, 10.0f, 120.0f, 12.0f));
    change ("fastest -> slowest times", compressor (-20.0f, 4.0f, 0.1f, 1.0f), compressor (-20.0f, 4.0f, 300.0f, 1000.0f));
}

TEST_CASE ("compressor: speed")
{
    INFO ("%.1f ns per stereo sample, %.1f with moving knobs", nanosecondsPerSample<Compressor> (44100.0, [] (size_t) { return compressor (-20.0f, 4.0f); }),
          nanosecondsPerSample<Compressor> (44100.0, [] (size_t pos) { return compressor (-20.0f - (float) (pos / kChunk % 8), 4.0f); }));
}

//==============================================================================
namespace
{
EqSettings equalizer (float bassDb, float bassHz, float trebleDb, float trebleHz, bool twoPole = false) { return { true, twoPole, bassDb, bassHz, trebleDb, trebleHz }; }

double boostLevelDb (const EqSettings& s) { return -0.5 * std::hypot (std::max (s.bassDb, 0.0f), std::max (s.trebleDb, 0.0f)); }

/** Corner of the treble path in Hz: the 28 kHz end of the knob works like 10.8 kHz. */
double trebleCorner (const EqSettings& s) { return 44100.0 / analysis::kPi * std::atan (std::tanh (analysis::kPi * s.trebleHz / 44100.0)); }

/** The 1-pole curve at 44.1 kHz: boosts with both poles at exp (-2 pi f / fs); cuts are their inverse. */
double onePoleEqDb (const EqSettings& s, double hz)
{
    const auto delay = std::polar (1.0, -2.0 * analysis::kPi * hz / 44100.0);
    const double b = std::exp (-2.0 * analysis::kPi * s.bassHz / 44100.0), t = std::exp (-2.0 * analysis::kPi * s.trebleHz / 44100.0);
    const auto low = (1.0 - b) / (1.0 - b * delay), high = 0.5 * (1.0 + t) * (1.0 - delay) / (1.0 - t * delay);
    auto boosted = [&] (double bassDb, double trebleDb)
    {
        return analysis::toDb (std::abs (1.0 + (fromDb (std::max (bassDb, 0.0)) - 1.0) * low + (fromDb (std::max (trebleDb, 0.0)) - 1.0) * high));
    };
    return boostLevelDb (s) + boosted (s.bassDb, s.trebleDb) - boosted (-s.bassDb, -s.trebleDb);
}

/** The 2-pole curve: two shelves with |H|^2 = (G^2 + w^4) / (1 + w^4), and the inverse for cuts. */
double twoPoleEqDb (const EqSettings& s, double hz, double sampleRate)
{
    auto warped = [&] (double f) { return std::tan (analysis::kPi * f / sampleRate); };
    auto shelf = [] (double w, double db)
    {
        const double w4 = w * w * w * w, g = fromDb (std::fabs (db));
        return std::copysign (10.0 * std::log10 ((g * g + w4) / (1.0 + w4)), db);
    };
    return boostLevelDb (s) + shelf (warped (hz) / warped (s.bassHz), s.bassDb) + shelf (warped (trebleCorner (s)) / warped (hz), s.trebleDb);
}

/** Shelves from one end of the knobs to the other. */
std::vector<EqSettings> shelves (bool twoPole)
{
    return { equalizer (15.0f, 13.75f, 0.0f, 3520.0f, twoPole), equalizer (-15.0f, 13.75f, 6.0f, 9000.0f, twoPole), equalizer (15.0f, 110.0f, 15.0f, 3520.0f, twoPole),
             equalizer (-9.0f, 880.0f, -15.0f, 440.0f, twoPole), equalizer (15.0f, 880.0f, 15.0f, 440.0f, twoPole), equalizer (6.0f, 300.0f, 15.0f, 28160.0f, twoPole),
             equalizer (0.0f, 110.0f, -15.0f, 28160.0f, twoPole), equalizer (3.0f, 60.0f, -15.0f, 12000.0f, twoPole) };
}

/** Largest difference in dB between the response and a curve from 20 Hz to 20 kHz. */
template <typename Curve>
double worstError (const EqSettings& s, double rate, Curve curve)
{
    const size_t n = rate > 50000.0 ? 131072 : 32768;
    const auto h = responseDb (s, rate, n, 1.0f);
    double worst = 0.0;
    for (size_t i = (size_t) std::ceil (20.0 * n / rate); (double) i * rate / n < 20000.0; ++i)
        worst = std::max (worst, std::fabs (h[i] - curve (s, (double) i * rate / n)));
    return worst;
}
}

TEST_CASE ("equalizer: 1 pole follows its curve")
{
    for (double rate : kRates)
    {
        double worst = 0.0;
        for (const auto& s : shelves (false)) worst = std::max (worst, worstError (s, rate, onePoleEqDb));
        INFO ("%6.0f Hz: within %.3f dB of the curve at 44.1 kHz", rate, worst);
        CHECK_LT (worst, rate == 44100.0 ? 0.01 : 1.3); // other rates keep the corners, but not the squeeze towards 22 kHz
    }
}

TEST_CASE ("equalizer: 2 poles have the same ends, twice the slope and no dips")
{
    for (double rate : kRates)
    {
        double worst = 0.0;
        for (const auto& s : shelves (true)) worst = std::max (worst, worstError (s, rate, [rate] (const EqSettings& e, double hz) { return twoPoleEqDb (e, hz, rate); }));
        INFO ("%6.0f Hz: within %.3f dB of the ideal shelves up to 20 kHz", rate, worst);
        CHECK_LT (worst, 0.02);
    }
    const double rate = 44100.0;
    const size_t n = 32768;
    auto at = [&] (const std::vector<double>& h, double hz) { return h[(size_t) std::lround (hz * n / rate)]; };
    for (auto s : { equalizer (12.0f, 880.0f, 0.0f, 3520.0f), equalizer (0.0f, 110.0f, 12.0f, 1000.0f), equalizer (12.0f, 110.0f, 12.0f, 440.0f), equalizer (-12.0f, 440.0f, 0.0f, 3520.0f) })
    {
        auto steep = s;
        steep.twoPole = true;
        const auto one = responseDb (s, rate, n, 1.0f), two = responseDb (steep, rate, n, 1.0f);
        INFO ("bass %+3.0f dB at %3.0f Hz, treble %+3.0f dB at %4.0f Hz: 1 pole %5.1f %5.1f %5.1f %5.1f %5.1f %5.1f dB, 2 poles %5.1f %5.1f %5.1f %5.1f %5.1f %5.1f dB at 20 Hz, 100 Hz, 220 Hz, 1 kHz, 4 kHz, 20 kHz",
              s.bassDb, s.bassHz, s.trebleDb, s.trebleHz, at (one, 20.0), at (one, 100.0), at (one, 220.0), at (one, 1000.0), at (one, 4000.0), at (one, 20000.0),
              at (two, 20.0), at (two, 100.0), at (two, 220.0), at (two, 1000.0), at (two, 4000.0), at (two, 20000.0));
        CHECK_NEAR (at (two, 3.0), s.bassDb + boostLevelDb (s), 0.02);
        CHECK_NEAR (two.back(), s.trebleDb + boostLevelDb (s), 0.02);
        // One shelf: monotonic. Two boosts: never below the direct signal
        const double direction = s.bassDb <= 0.0f ? 1.0 : -1.0;
        double step = 0.0, lowest = 100.0;
        for (size_t i = 2; i < two.size(); ++i)
        {
            step = std::max (step, direction * (two[i - 1] - two[i]));
            lowest = std::min (lowest, two[i] - boostLevelDb (s));
        }
        if (s.bassDb == 0.0f || s.trebleDb == 0.0f) CHECK_LT (step, 0.001);
        if (s.bassDb >= 0.0f) CHECK_GT (lowest, -0.001);
    }
}

TEST_CASE ("equalizer: bit-identical when off or flat, no clicks")
{
    const double rate = 44100.0;
    const Signal in = sine (110.0, -12.0, rate, 40000);
    for (bool twoPole : { false, true })
    {
        CHECK (apply (in, rate, equalizer (0.0f, 110.0f, 0.0f, 3520.0f, twoPole)) == in);
        CHECK (apply (in, rate, EqSettings { false, twoPole, 9.0f, 110.0f, 9.0f, 3520.0f }) == in);
    }
    auto change = [&] (const char* what, const EqSettings& a, const EqSettings& b)
    {
        Equalizer fx;
        fx.prepare (rate);
        const Signal out = automate (fx, in, [&] (size_t pos) { return pos < 20480 ? a : b; });
        INFO ("%-31s above 8 kHz: %.1f dBFS, peak %.2f dBFS", what, highPeak (out, rate, 10000, 40000), analysis::toDb (analysis::peak (out, 10000)));
        CHECK_LT (highPeak (out, rate, 10000, 40000), -70.0);
        CHECK_LT (analysis::peak (out, 10000), 1.5 * std::max (analysis::peak (out, 10000, 10000), analysis::peak (out, 30000)));
        if (! b.on) CHECK (std::equal (in.begin() + 21000, in.end(), out.begin() + 21000));
    };
    for (bool two : { false, true })
    {
        INFO ("%s", two ? "2 poles" : "1 pole");
        const auto loud = equalizer (15.0f, 110.0f, 15.0f, 3520.0f, two);
        change ("on", EqSettings(), loud);
        change ("off", loud, EqSettings());
        change ("gains -15 -> 15 dB", equalizer (-15.0f, 110.0f, -15.0f, 3520.0f, two), loud);
        change ("bass 13.75 -> 880 Hz", equalizer (15.0f, 13.75f, 0.0f, 3520.0f, two), equalizer (15.0f, 880.0f, 0.0f, 3520.0f, two));
        change ("treble 440 -> 28160 Hz", equalizer (0.0f, 110.0f, 15.0f, 440.0f, two), equalizer (0.0f, 110.0f, 15.0f, 28160.0f, two));
        change ("to the other mode", loud, equalizer (15.0f, 110.0f, 15.0f, 3520.0f, ! two));
    }
}

TEST_CASE ("equalizer: float32 is quiet enough at 14 Hz and 192 kHz")
{
    const double rate = 192000.0;
    const size_t n = 65536;
    const double hz = onBin (1000.0, rate, n);
    for (bool twoPole : { false, true })
    {
        const auto db = analysis::spectrumDb (apply (sine (hz, -6.0, rate, 3 * n), rate, equalizer (15.0f, 13.75f, 0.0f, 3520.0f, twoPole)), 2 * n, n);
        double noise = 0.0;
        for (size_t i = 8; (double) i * rate / n < 20000.0; ++i)
            if (std::fabs ((double) i * rate / n - hz) > 30.0) noise += std::pow (10.0, db[i] / 10.0) / 1.9; // noise bandwidth of the window
        INFO ("%s: noise below 20 kHz: %.1f dBFS", twoPole ? "2 poles" : "1 pole", 10.0 * std::log10 (noise));
        CHECK_LT (10.0 * std::log10 (noise), -120.0);
    }
}

TEST_CASE ("equalizer: boosts keep the loudness")
{
    const double rate = 44100.0;
    const Signal in = chord ({ 65.4, 130.8, 196.0, 261.6, 329.6 }, -12.0, rate, 44100);
    for (bool twoPole : { false, true })
        for (auto [bass, treble] : { std::pair (6.0f, 0.0f), std::pair (15.0f, 0.0f), std::pair (0.0f, 6.0f), std::pair (0.0f, 15.0f), std::pair (15.0f, 15.0f) })
        {
            const Signal out = apply (in, rate, equalizer (bass, 110.0f, treble, 3520.0f, twoPole));
            const double change = analysis::toDb (analysis::rms (out, 22050) / analysis::rms (in, 22050));
            INFO ("%s, bass %+3.0f dB, treble %+3.0f dB: RMS %+.1f dB, peak %+.1f dB", twoPole ? "2 poles" : "1 pole", bass, treble, change, analysis::toDb (analysis::peak (out, 22050) / analysis::peak (in, 22050)));
            CHECK_LT (std::fabs (change), 7.6); // half of the boost at most
        }
}

TEST_CASE ("equalizer: speed")
{
    for (bool twoPole : { false, true })
        INFO ("%s: %.1f ns per stereo sample, %.1f with moving knobs", twoPole ? "2 poles" : "1 pole", nanosecondsPerSample<Equalizer> (44100.0, [=] (size_t) { return equalizer (6.0f, 110.0f, 4.0f, 3520.0f, twoPole); }),
              nanosecondsPerSample<Equalizer> (44100.0, [=] (size_t pos) { return equalizer (6.0f, 110.0f, (float) (pos / kChunk % 8), 3520.0f, twoPole); }));
}

//==============================================================================
namespace
{
/** Loud noise, DC, silence and new random settings in every chunk; then the effect must work as if new. */
template <typename Effect, typename RandomSettings>
void torture (const char* name, double limit, RandomSettings randomSettings)
{
    for (double rate : kRates)
    {
        Rng rng { 7 };
        Effect fx;
        fx.prepare (rate);
        double peak = 0.0;
        bool finite = true;
        for (int block = 0; block < 1500; ++block)
        {
            Signal l (kChunk), r (kChunk);
            const int kind = block / 25 % 4;
            for (size_t i = 0; i < kChunk; ++i)
            {
                l[i] = kind == 0 ? 8.0f * rng.nextBipolar() : kind == 1 ? 8.0f : kind == 2 ? 0.0f : -8.0f;
                r[i] = kind == 0 ? 8.0f * rng.nextBipolar() : kind == 1 ? -8.0f : kind == 2 ? 1.0e-20f : 1.0e-6f;
            }
            fx.process (l.data(), r.data(), 1 + (int) (rng.next01() * 63.9f), randomSettings (rng));
            finite = finite && analysis::allFinite (l) && analysis::allFinite (r);
            peak = std::max ({ peak, analysis::peak (l), analysis::peak (r) });
        }
        INFO ("%-10s %6.0f Hz: peak %.1f for inputs up to 8", name, rate, peak);
        CHECK (finite);
        CHECK_LT (peak, limit);
    }
}
}

TEST_CASE ("dynamics effects: the channels do not leak into each other")
{
    const Signal in = chord ({ 220.0, 331.0 }, -6.0, 44100.0, 8192), silence (in.size(), 0.0f);
    auto check = [&] (auto fx, const auto& settings, bool linked = false)
    {
        const Signal both = apply (in, 44100.0, settings);
        fx.prepare (44100.0);
        Signal l = in, r = silence;
        for (size_t pos = 0; pos < in.size(); pos += kChunk) fx.process (l.data() + pos, r.data() + pos, (int) kChunk, settings);
        if (! linked) CHECK (l == both);
        CHECK_LT (analysis::toDb (analysis::peak (r)), -140.0);
    };
    for (auto type : kTypes) check (Distortion(), distortion (type, 0.7f));
    check (Compressor(), compressor (-20.0f, 4.0f), true);
    for (bool twoPole : { false, true }) check (Equalizer(), equalizer (9.0f, 110.0f, -6.0f, 3520.0f, twoPole));
}

TEST_CASE ("dynamics effects: finite and bounded for any input and any jump of the settings")
{
    auto between = [] (Rng& rng, float a, float b) { return a + (b - a) * rng.next01(); };
    torture<Distortion> ("distortion", 30.0, [&] (Rng& rng) { return DistortionSettings { rng.next01() < 0.95f, kTypes[(size_t) (rng.next01() * 4.99f)], rng.next01(), rng.next01() }; });
    torture<Compressor> ("compressor", 8.0 * fromDb (12.0 + 16.0), [&] (Rng& rng)
    {
        return CompressorSettings { rng.next01() < 0.95f, between (rng, -40.0f, 0.0f), between (rng, 1.0f, 100.0f), between (rng, 0.1f, 300.0f), between (rng, 1.0f, 1000.0f), between (rng, -12.0f, 12.0f) };
    });
    torture<Equalizer> ("equalizer", 100.0, [&] (Rng& rng)
    {
        return EqSettings { rng.next01() < 0.95f, rng.next01() < 0.5f, between (rng, -15.0f, 15.0f), between (rng, 13.75f, 880.0f), between (rng, -15.0f, 15.0f), between (rng, 440.0f, 28160.0f) };
    });
}
