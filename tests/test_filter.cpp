// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt

#include "support/Analysis.h"
#include "support/MiniTest.h"
#include "engine/Filter.h"

#include <array>
#include <chrono>

using namespace miguelo;

namespace
{
using Signal = std::vector<float>;

constexpr double kRate = 88200.0; // 44.1 kHz with 2x oversampling

struct Patch { FilterBlock filter; bool warm = false; };

Patch patch (FilterType type, bool slope24, double cutoffHz, double reso = 0.0, double drive = 0.0, bool warm = false)
{
    return { { type, slope24, (float) cutoffHz, (float) reso, (float) drive }, warm };
}

/** Left channel of part A in blocks of 32; patchAt (i) gives the settings of the block that starts at sample i. */
template <typename PatchAt>
Signal runWith (Signal x, double rate, PatchAt&& patchAt)
{
    VoiceFilter filter;
    for (size_t i = 0; i < x.size(); i += 32)
    {
        const Patch p = patchAt (i);
        float other[3][32] {};
        filter.process (p.filter, {}, p.warm, rate, &x[i], other[0], other[1], other[2], (int) std::min<size_t> (32, x.size() - i));
    }
    return x;
}

Signal run (Signal x, double rate, const Patch& p) { return runWith (std::move (x), rate, [&p] (size_t) { return p; }); }

Signal silence (double seconds, double rate = kRate) { return Signal ((size_t) (seconds * rate)); }

Signal sine (double freq, double amplitude, double seconds, double rate = kRate)
{
    Signal x = silence (seconds, rate);
    for (size_t i = 0; i < x.size(); ++i) x[i] = (float) (amplitude * std::sin (2.0 * analysis::kPi * freq * (double) i / rate));
    return x;
}

/** Magnitude in dB of every bin of a 16384 point FFT, for a signal small enough to keep the filter linear. */
constexpr size_t kPoints = 16384;
std::vector<double> response (const Patch& p, double rate = kRate)
{
    constexpr float size = 0.001f;
    Signal impulse (kPoints), nothing (kPoints);
    impulse[0] = size;
    const Signal a = run (impulse, rate, p), b = run (nothing, rate, p); // the difference removes the seed
    std::vector<std::complex<double>> h (kPoints);
    for (size_t i = 0; i < kPoints; ++i) h[i] = ((double) a[i] - b[i]) / size;
    analysis::fft (h);
    std::vector<double> db (kPoints / 2);
    for (size_t i = 0; i < db.size(); ++i) db[i] = analysis::toDb (std::abs (h[i]));
    return db;
}
double binHz (size_t bin) { return (double) bin * kRate / (double) kPoints; }
double at (const std::vector<double>& db, double freq) { return db[(size_t) std::lround (freq * (double) kPoints / kRate)]; }

/** Gain in front of the saturation. */
double inputGain (double drive) { return std::max (0.154, 3.85 * drive); }

/** Level of quiet signals: without drive 0 dB, more for a band pass; with drive louder, a high pass less so. */
double quietGain (const FilterBlock& f)
{
    const double low = inputGain (f.drive) * std::pow (0.154, f.drive - 1.0), over = inputGain (f.drive) - 0.154;
    return f.type == FilterType::LowPass ? low : f.type == FilterType::HighPass ? low / (1.0 + 1.4 * over) : low * (f.slope24 ? 3.2 : 1.5) / (1.0 + 0.2 * over);
}

/** The ladder in dB for small signals: four equal poles with feedback k around them. x = frequency / cutoff. */
double prototype (const FilterBlock& f, double x)
{
    const auto p = 1.0 / std::complex<double> (1.0, x); // one stage
    const auto h = f.type == FilterType::LowPass  ? std::pow (p, f.slope24 ? 4 : 2)
                 : f.type == FilterType::HighPass ? std::pow (1.0 - p, f.slope24 ? 3 : 2)
                                                  : std::pow (p * (1.0 - p), f.slope24 ? 2 : 1);
    return analysis::toDb (std::abs (h / (1.0 + 3.5 * f.reso * std::pow (p, 4))) * quietGain (f));
}

/** The high and band passes are made of one-pole smoothers at 88.2 kHz. Four of them and a delay of 1.5 samples close the loop,
    tuned so that it resonates at the cutoff and oscillates from the same resonance on, whatever the cutoff. */
struct Smoothers
{
    static constexpr double fs = 88200.0;
    using Complex = std::complex<double>;
    explicit Smoothers (const FilterBlock& f)
    {
        const double w = 2.0 * analysis::kPi * f.cutoffHz / fs;
        double low = 0.0, high = 1.0;
        for (int i = 0; i < 60; ++i)
        {
            pole = 0.5 * (low + high);
            (4.0 * std::atan2 (pole * std::sin (w), 1.0 - pole * std::cos (w)) + 1.5 * w < analysis::kPi ? low : high) = pole;
        }
        k = 3.5 * f.reso * 0.25 / std::abs (loop (f.cutoffHz));
    }
    static Complex average (double freq) { return 0.5 * (1.0 + std::polar (1.0, -2.0 * analysis::kPi * freq / fs)); } // of a sample and the last one
    Complex smoother (double freq) const { return (1.0 - pole) / (1.0 - pole * std::polar (1.0, -2.0 * analysis::kPi * freq / fs)); }
    Complex loop (double freq) const { return std::pow (smoother (freq), 4) * std::pow (average (freq), 3); }
    double pole = 0.0, k = 0.0;
};

/** Their responses in dB: smoothers subtracted from each other. */
double smoothers (const FilterBlock& f, double freq)
{
    const Smoothers m (f);
    const auto e = m.smoother (freq), t = e * Smoothers::average (freq);
    const auto high = f.slope24 ? 1.0 - 3.0 * e + 3.0 * e * t - e * e * t : 1.0 - 2.0 * e + e * t;
    const auto band = f.slope24 ? e * e * (1.0 - e) * (1.0 - t) : e * (1.0 - t);
    return analysis::toDb (std::abs ((f.type == FilterType::HighPass ? high : band) / (1.0 + m.k * m.loop (freq))) * quietGain (f));
}

constexpr FilterType kTypes[] { FilterType::LowPass, FilterType::BandPass, FilterType::HighPass };
const char* name (FilterType t) { return t == FilterType::LowPass ? "LP" : t == FilterType::BandPass ? "BP" : "HP"; }

/** Frequency of a clean tone from its first and last rising zero crossings. */
double pitch (const Signal& x, size_t start, double rate)
{
    double first = -1.0, last = -1.0;
    int periods = -1;
    for (size_t i = start; i + 1 < x.size(); ++i)
        if (x[i] < 0.0f && x[i + 1] >= 0.0f)
        {
            last = (double) i + x[i] / ((double) x[i] - x[i + 1]);
            if (++periods == 0) first = last;
        }
    return periods > 0 ? rate * periods / (last - first) : 0.0;
}

/** Amplitude of a tone and its harmonics 2 to 9 relative to it, in percent. */
struct Tone { double level, distortion, second; };
Tone analyse (const Signal& x, double freq, double rate = kRate)
{
    const size_t start = x.size() / 2, n = x.size() - start;
    const double level = analysis::toneAmplitude (x, start, n, freq, rate);
    double sum = 0.0, second = 0.0;
    for (int h = 2; h < 10 && h * freq < 0.48 * rate; ++h)
    {
        const double a = analysis::toneAmplitude (x, start, n, h * freq, rate);
        if (h == 2) second = a;
        sum += a * a;
    }
    return { level, 100.0 * std::sqrt (sum) / level, 100.0 * second / level };
}

/** Largest second difference: tiny for a low sine, the height of the jump for a click. */
double kink (const Signal& x, size_t start, size_t end)
{
    double worst = 0.0;
    for (size_t i = start; i < end; ++i) worst = std::max (worst, std::fabs ((double) x[i + 1] - 2.0 * x[i] + x[i - 1]));
    return worst;
}
}

TEST_CASE ("filter: small signals see the four-pole ladder")
{
    for (const auto type : kTypes)
        for (const bool slope24 : { false, true })
        {
            double worst = 0.0, warped = 0.0;
            for (const double cutoff : { 50.0, 200.0, 1000.0, 4000.0, 10000.0, 18000.0 })
                for (const double reso : { 0.0, 0.5, 0.95 })
                {
                    if (reso * 200.0 > cutoff) continue; // rings for longer than the transform sees
                    const Patch p = patch (type, slope24, cutoff, reso, cutoff > 1000.0 ? 0.5 : 0.0);
                    const auto db = response (p);
                    // The bilinear transform bends the frequency axis; it is exact at the cutoff
                    const auto bent = [] (double hz) { return std::tan (analysis::kPi * hz / kRate); };
                    for (size_t bin = 4; binHz (bin) < 10000.0; ++bin)
                    {
                        const double exact = type == FilterType::LowPass ? prototype (p.filter, bent (binHz (bin)) / bent (cutoff)) : smoothers (p.filter, binHz (bin));
                        const double analogue = prototype (p.filter, binHz (bin) / cutoff);
                        if (exact < -60.0) continue; // the taps cancel to about -100 dB in single precision
                        worst = std::max (worst, std::fabs (db[bin] - exact));
                        if (cutoff < (type == FilterType::LowPass ? 11000.0 : 1500.0) && analogue > -20.0) warped = std::max (warped, std::fabs (db[bin] - analogue));
                    }
                }
            INFO ("%s %d dB/oct: within %.3f dB of the digital ladder, %.2f dB of the analogue one up to 10 kHz", name (type), slope24 ? 24 : 12, worst, warped);
            CHECK_LT (worst, 0.2);
            CHECK_LT (warped, type == FilterType::LowPass ? 2.0 : 3.0); // the smoothers ring a little higher
        }
}

/** The same ladder as differential equations with the saturation, in small steps: harmonics 1, 3 and 5 of a sine in dB. */
std::array<double, 3> driven (const Patch& p, double freq, double amplitude)
{
    const double w = 2.0 * analysis::kPi * p.filter.cutoffHz, k = 3.5 * p.filter.reso, in = inputGain (p.filter.drive), out = quietGain (p.filter) / in;
    const auto bend = [] (double v) { return std::fabs (v) < 3.0 ? v * (27.0 + v * v) / (27.0 + 9.0 * v * v) : std::copysign (1.0, v); };
    const auto inner = [&] (double v) { return p.warm ? bend (v) : v; }; // without Warm Drive only the two ends of the ladder bend
    using State = std::array<double, 4>;
    const auto slope = [&] (double phase, const State& y) -> State
    {
        const double x = in * amplitude * std::sin (2.0 * analysis::kPi * phase) - k * y[3];
        return { w * (bend (x) - inner (y[0])), w * (inner (y[0]) - inner (y[1])), w * (inner (y[1]) - inner (y[2])), w * (inner (y[2]) - bend (y[3])) };
    };
    const auto ahead = [] (const State& y, const State& d, double t) { return State { y[0] + t * d[0], y[1] + t * d[1], y[2] + t * d[2], y[3] + t * d[3] }; };
    constexpr int steps = 2000, settle = 40; // per period, periods
    const double h = 1.0 / (freq * steps);
    State y {};
    std::complex<double> sum[3] {};
    for (int i = 0; i < (settle + 1) * steps; ++i)
    {
        const double phase = (double) i / steps;
        for (int j = 0; i >= settle * steps && j < 3; ++j) sum[j] += y[p.filter.slope24 ? 3 : 1] * std::polar (2.0 / steps, -2.0 * analysis::kPi * phase * (2 * j + 1));
        const State a = slope (phase, y), b = slope (phase + 0.5 / steps, ahead (y, a, 0.5 * h)), c = slope (phase + 0.5 / steps, ahead (y, b, 0.5 * h)), d = slope (phase + 1.0 / steps, ahead (y, c, h));
        for (size_t q = 0; q < 4; ++q) y[q] += h / 6.0 * (a[q] + 2.0 * b[q] + 2.0 * c[q] + d[q]);
    }
    return { analysis::toDb (out * std::abs (sum[0])), analysis::toDb (out * std::abs (sum[1])), analysis::toDb (out * std::abs (sum[2])) };
}

TEST_CASE ("filter: tells its response for the display")
{
    double worst = 0.0;
    for (auto type : { FilterType::Bypass, FilterType::LowPass, FilterType::BandPass, FilterType::HighPass })
        for (const bool slope24 : { false, true })
            for (const double cutoff : { 100.0, 1000.0, 9000.0, 21000.0 })
                for (const double reso : { 0.0, 0.5, 1.0 })
                    for (const double drive : { 0.0, 0.5 })
                    {
                        if (reso > 0.9 && cutoff < 500.0) continue; // rings on longer than the measurement takes
                        const Patch p = patch (type, slope24, cutoff, reso, drive);
                        const auto measured = response (p);
                        for (double freq = 50.0; freq < 20000.0; freq *= 1.3)
                        {
                            const auto bin = (size_t) std::lround (freq * (double) kPoints / kRate);
                            const double told = analysis::toDb (VoiceFilter::gainAt (binHz (bin), p.filter, kRate));
                            if (told > -70.0) worst = std::max (worst, std::fabs (told - measured[bin]));
                        }
                    }
    INFO ("within %.2f dB of the measured response", worst);
    CHECK_LT (worst, 0.3);
}

TEST_CASE ("filter: driven signals see the saturating ladder")
{
    for (const bool warm : { false, true })
    {
        double worst[3] {};
        for (const bool slope24 : { false, true })
            for (const double drive : { 0.0, 0.1, 0.4, 1.0 })
                for (const double reso : { 0.0, 0.7 })
                    for (const double freq : { 100.0, 700.0 })
                    {
                        const Patch p = patch (FilterType::LowPass, slope24, 1000.0, reso, drive, warm);
                        const auto exact = driven (p, freq, 0.8);
                        const Signal y = run (sine (freq, 0.8, 0.5), kRate, p);
                        for (size_t j = 0; j < 3; ++j)
                            if (exact[j] > exact[0] - 70.0)
                                worst[j] = std::max (worst[j], std::fabs (analysis::toDb (analysis::toneAmplitude (y, y.size() / 2, y.size() / 2, (2.0 * (double) j + 1.0) * freq, kRate)) - exact[j]));
                    }
        INFO ("warm %s: harmonics 1, 3 and 5 within %.2f, %.2f and %.2f dB of the differential equations", warm ? "on " : "off", worst[0], worst[1], worst[2]);
        CHECK_LT (worst[0], 0.1);
        CHECK_LT (worst[1], 0.5);
        CHECK_LT (worst[2], 1.0);
    }
}

/** The ladder of any type solved exactly for every sample at 88.2 kHz, saturation and late loop included. */
Signal solved (const Signal& input, const Patch& p)
{
    const FilterBlock& f = p.filter;
    const bool late = f.type != FilterType::LowPass; // the loop of the smoothers. Their gain as a trapezoidal stage is t
    const Smoothers m (f);
    const double t = (1.0 - m.pole) / (1.0 + m.pole), g = late ? t : std::tan (analysis::kPi * f.cutoffHz / kRate), k = late ? m.k : 3.5 * f.reso, lead = late ? t : 0.0;
    const double in = inputGain (f.drive), out = quietGain (f) / in;
    const auto bend = [] (double v) { return std::fabs (v) < 3.0 ? v * (27.0 + v * v) / (27.0 + 9.0 * v * v) : std::copysign (1.0, v); };
    const auto stage = [&] (double y, double memory, double driven, bool bends) // y + g saturate (y) = memory + g driven, by Newton's method
    {
        const double sum = memory + g * driven;
        if (! bends) return sum / (1.0 + g);
        for (int i = 0; i < 6; ++i)
        {
            const double slope = (bend (y + 1.0e-6) - bend (y - 1.0e-6)) / 2.0e-6;
            y -= (y + g * bend (y) - sum) / (1.0 + g * slope);
        }
        return y;
    };
    double s[4] {}, x0 = 0.0, y[4] {};
    Signal result (input.size());
    for (size_t n = 0; n < input.size(); ++n)
    {
        const double x = in * input[n];
        double low = x - 100.0, high = x + 100.0;
        for (int i = 0; i < 36; ++i)
        {
            x0 = 0.5 * (low + high);
            double driven = bend (x0);
            for (int q = 0; q < 4; ++q)
            {
                y[q] = stage (y[q], s[q], driven, p.warm || q == 3);
                driven = p.warm ? bend (y[q]) : y[q];
            }
            (x0 + k * ((1.0 - lead) * y[3] + lead * y[2]) < x ? low : high) = x0;
        }
        for (int q = 0; q < 4; ++q) s[q] = 2.0 * y[q] - s[q];

        // A smoother E of what a stage T gets and gives, once and twice; then one and two stages further on
        const auto e = [t] (double before, double after) { return t * before + (1.0 - t) * after; };
        const double e1 = e (x0, y[0]), et = e (y[0], y[1]), ett = e (y[1], y[2]), ettt = e (y[2], y[3]), ee = e (e1, et), eet = e (et, ett), eett = e (ett, ettt);
        const double mix = f.type == FilterType::LowPass ? y[f.slope24 ? 3 : 1]
                         : f.type == FilterType::HighPass ? (f.slope24 ? x0 - 3.0 * e1 + 3.0 * et - eet : x0 - 2.0 * e1 + et)
                                                          : (f.slope24 ? ee - e (ee, eet) - eet + e (eet, eett) : e1 - et);
        result[n] = (float) (out * mix);
    }
    return result;
}

TEST_CASE ("filter: two rounds are enough for the solver")
{
    Signal saw = silence (0.012);
    for (size_t i = 0; i < saw.size(); ++i) saw[i] = (float) (1.0 - 2.0 * std::fmod ((double) i * 220.0 / kRate, 1.0));
    for (const bool warm : { false, true })
    {
        double worst[3] { -300.0, -300.0, -300.0 };
        for (const auto type : kTypes)
            for (const bool slope24 : { false, true })
                for (const double drive : { 0.0, 0.2, 1.0 })
                    for (const double cutoff : { 700.0, 6000.0 })
                    {
                        const Patch p = patch (type, slope24, cutoff, 0.7, drive, warm);
                        const Signal exact = solved (saw, p), y = run (saw, kRate, p);
                        Signal error = y;
                        for (size_t i = 0; i < y.size(); ++i) error[i] -= exact[i];
                        double& w = worst[drive < 0.1 ? 0 : drive < 0.5 ? 1 : 2];
                        w = std::max (w, analysis::toDb (analysis::rms (error, 500) / analysis::rms (exact, 500)));
                    }
        INFO ("warm %s: a saw with resonance 0.7 and drive 0, 0.2 and 1 is within %.0f, %.0f and %.0f dB of the exact solution", warm ? "on " : "off", worst[0], worst[1], worst[2]);
        CHECK_LT (worst[0], -80.0);
        CHECK_LT (worst[1], -36.0);
        CHECK_LT (worst[2], -25.0);
    }
}

TEST_CASE ("filter: the level over the drive")
{
    for (const auto type : kTypes)
        for (const bool slope24 : { false, true })
        {
            // Quiet signals keep their level without drive and get louder with it, high passes less than the others
            double quiet[5];
            const double cutoff = type == FilterType::LowPass ? 8000.0 : 1000.0, freq = type == FilterType::LowPass ? 200.0 : type == FilterType::HighPass ? 8000.0 : 1000.0;
            for (int i = 0; i < 5; ++i)
            {
                const Patch p = patch (type, slope24, cutoff, 0.0, 0.25 * i);
                quiet[i] = analysis::toDb (analyse (run (sine (freq, 0.001, 0.1), kRate, p), freq).level / 0.001);
                CHECK_NEAR (quiet[i], type == FilterType::LowPass ? prototype (p.filter, freq / cutoff) : smoothers (p.filter, freq), 0.1);
            }
            INFO ("%s%d, drive 0 0.25 0.5 0.75 1: quiet signals %+.1f %+.1f %+.1f %+.1f %+.1f dB", name (type), slope24 ? 24 : 12, quiet[0], quiet[1], quiet[2], quiet[3], quiet[4]);
            CHECK_GT (quiet[2], quiet[0] + (type == FilterType::HighPass ? 2.0 : 9.0));
            CHECK_GT (quiet[4], quiet[0] - 5.0);
        }

    // Loud ones do not: the more drive, the less is made up for
    double loud[5];
    for (int i = 0; i < 5; ++i) loud[i] = analysis::toDb (analysis::peak (run (sine (200.0, 10.0, 0.1), kRate, patch (FilterType::LowPass, true, 8000.0, 0.0, 0.25 * i)), 4410));
    INFO ("LP24, drive 0 0.25 0.5 0.75 1: very loud signals reach %+.1f %+.1f %+.1f %+.1f %+.1f dBFS", loud[0], loud[1], loud[2], loud[3], loud[4]);
    for (int i = 2; i < 5; ++i) CHECK_LT (loud[i], loud[i - 1] - 3.0);
}

TEST_CASE ("filter: high and band passes are the same in Hz at every rate")
{
    for (const auto type : { FilterType::BandPass, FilterType::HighPass })
        for (const bool slope24 : { false, true })
            for (const double rate : { 44100.0, 96000.0, 192000.0, 352800.0 })
            {
                double worst = 0.0;
                for (const double cutoff : { 100.0, 1000.0, 5000.0, 12000.0 })
                {
                    const Patch p = patch (type, slope24, cutoff, 0.3);
                    const auto db = response (p, rate);
                    for (double freq = std::max (150.0, 0.25 * cutoff); freq < (rate < 50000.0 ? 5000.0 : 12000.0); freq *= 1.1)
                        worst = std::max (worst, std::fabs (db[(size_t) std::lround (freq * (double) kPoints / rate)] - smoothers (p.filter, freq)));
                }
                INFO ("%s %d dB/oct at %6.0f Hz: within %.2f dB of the response at 88200 Hz", name (type), slope24 ? 24 : 12, rate, worst);
                CHECK_LT (worst, rate < 50000.0 ? 4.5 : 1.5); // without oversampling the bilinear transform bends more
            }
}

TEST_CASE ("filter: corner and slopes")
{
    for (const bool slope24 : { false, true })
    {
        const double slope = slope24 ? 24.0 : 12.0, poles = slope24 ? 3.0 : 2.0; // of the high pass
        const auto low = response (patch (FilterType::LowPass, slope24, 300.0));
        const auto high = response (patch (FilterType::HighPass, slope24, 300.0));
        const auto lowBand = response (patch (FilterType::BandPass, slope24, 300.0)), highBand = response (patch (FilterType::BandPass, slope24, 1500.0));
        const auto below = [] (const std::vector<double>& db) { return db[40] - db[20]; };    // 108 to 215 Hz
        const auto above = [] (const std::vector<double>& db) { return db[400] - db[800]; };  // 2.2 to 4.3 kHz
        INFO ("%2.0f dB/oct: LP %.2f dB/oct, %.2f dB at the cutoff; HP %.2f dB, an octave below %.2f dB; BP %.2f and %.2f dB/oct, peak %.2f dB", slope,
              above (low), at (low, 300.0), at (high, 300.0), at (high, 150.0), below (highBand), above (lowBand), at (highBand, 1500.0));
        CHECK_NEAR (above (low), slope, 1.0);
        CHECK_NEAR (below (highBand), 0.5 * slope, 0.5);
        CHECK_NEAR (above (lowBand), 0.5 * slope, 0.5);
        CHECK_NEAR (at (low, 300.0), -0.5 * slope, 0.15); // each pole takes 3 dB
        CHECK_NEAR (at (high, 300.0), -3.0 * poles, 0.3);
        CHECK_NEAR (at (high, 150.0), -7.0 * poles, 0.8);
        CHECK_NEAR (at (low, 10.0), 0.0, 0.05);
        CHECK_NEAR (at (high, 10000.0), 0.0, 0.3);
        CHECK_NEAR (at (highBand, 1500.0), analysis::toDb (slope24 ? 0.8 : 0.75), 0.6);
    }
}

TEST_CASE ("filter: a high pass lets through a trace of the low end, less only beyond the highest cutoff")
{
    for (const bool slope24 : { false, true })
        for (const double cutoff : { 3000.0, 6000.0, 12000.0, 22028.0, 44056.0, 176224.0 })
        {
            // The averages in the mix of 12 dB/oct come half a sample of 88.2 kHz too late, those of 24 dB/oct a whole one.
            // The ladder stops at 22 kHz, from there on the output falls by 12 dB for every octave of the cutoff
            const double freq = 60.0, delay = (slope24 ? 1.0 : 0.5) / 88200.0, octaves = std::log2 (std::max (1.0, cutoff / 22028.0));
            const double trace = analysis::toDb (2.0 * analysis::kPi * freq * delay) - 12.04 * octaves, level = analysis::toDb (analyse (run (sine (freq, 0.2, 0.5), kRate, patch (FilterType::HighPass, slope24, cutoff)), freq).level / 0.2);
            INFO ("HP%d at %6.0f Hz: a tone of 60 Hz comes out at %.1f dB, expected %.1f", slope24 ? 24 : 12, cutoff, level, trace);
            CHECK_NEAR (level, trace, 1.0);
        }
}

TEST_CASE ("filter: the peak rises with resonance")
{
    for (const auto type : kTypes)
        for (const bool slope24 : { false, true })
        {
            double last = -100.0, gain[5];
            for (int i = 0; i < 5; ++i)
            {
                gain[i] = at (response (patch (type, slope24, 1000.0, 0.24 * i)), 1000.0);
                CHECK_GT (gain[i], last + 0.5);
                last = gain[i];
            }
            INFO ("%s%d gain at the cutoff, resonance 0 0.24 0.48 0.72 0.96: %5.1f %5.1f %5.1f %5.1f %5.1f dB",
                  name (type), slope24 ? 24 : 12, gain[0], gain[1], gain[2], gain[3], gain[4]);
            CHECK_LT (last, 30.0);
        }
}

TEST_CASE ("filter: a silent input oscillates only beyond resonance 1.14")
{
    const auto level = [] (FilterType type, double cutoff, double reso, bool slope24)
    {
        const Signal y = run (silence (0.5), kRate, patch (type, slope24, cutoff, reso));
        return analysis::toDb (analysis::peak (y, y.size() - 2000));
    };
    for (const auto type : kTypes)
        for (const bool slope24 : { false, true })
            for (const double cutoff : { 2000.0, 10000.0 })
            {
                const auto at = [&] (double reso) { return level (type, cutoff, reso, slope24); };
                INFO ("%s%d at %5.0f Hz: level at resonance 1.1 1.2 1.5 2.0: %.0f %.1f %.1f %.1f dBFS", name (type), slope24 ? 24 : 12, cutoff, at (1.1), at (1.2), at (1.5), at (2.0));
                CHECK_LT (at (1.1), -100.0);
                CHECK_GT (at (1.2), -10.0);
                CHECK_LT (at (1.2), at (2.0));
                CHECK_LT (at (2.0), 20.0);
            }
    CHECK_LT (analysis::peak (run (silence (0.1), kRate, patch (FilterType::LowPass, true, 1000.0))), 2.0e-3); // the trace that starts it
}

TEST_CASE ("filter: the oscillation follows the cutoff, so it can be played")
{
    for (const auto type : kTypes)
        for (const double rate : { 88200.0, 352800.0 })
            for (const bool warm : { false, true })
                for (const double reso : { 1.3, 1.5, 2.0 })
                {
                    double lowest = 1.0e9, highest = -1.0e9, distortion = 0.0;
                    for (const double freq : { 100.0, 440.0, 1000.0, 2000.0, 5000.0 })
                    {
                        const Signal y = run (silence (std::max (0.5, 200.0 / freq), rate), rate, /* it takes its time to build up */ patch (type, true, freq, reso, 0.0, warm));
                        const double measured = pitch (y, y.size() / 2, rate), cents = 1200.0 * std::log2 (measured / freq);
                        lowest = std::min (lowest, cents);
                        highest = std::max (highest, cents);
                        distortion = std::max (distortion, analyse (y, measured, rate).distortion);
                    }
                    INFO ("%s at %6.0f Hz, warm %s, resonance %.1f: %+.0f to %+.0f cents from the cutoff between 100 Hz and 5 kHz, distortion %.1f %%", name (type), rate, warm ? "on " : "off", reso, lowest, highest, distortion);
                    CHECK_LT (highest - lowest, warm ? 15.0 : 5.0); // in tune with itself
                    CHECK_LT (highest, 5.0);
                    CHECK_GT (lowest, ! warm ? -12.0 : reso < 1.4 ? -55.0 : -125.0); // saturating stages are slower: warm oscillations get flat with resonance
                    if (type != FilterType::HighPass) CHECK_LT (distortion, type == FilterType::LowPass ? 2.0 : 15.0); // a high pass lets the bent waves of the first stage through
                }
}

TEST_CASE ("filter: clean without drive, thicker with it, thicker still when warm")
{
    const double freq = 200.0;
    const Signal x = sine (freq, 1.0, 0.25);
    for (const bool warm : { false, true })
    {
        double distortion[5], level[5];
        for (int i = 0; i < 5; ++i)
        {
            const Tone tone = analyse (run (x, kRate, patch (FilterType::LowPass, true, 4000.0, 0.0, 0.25 * i, warm)), freq);
            distortion[i] = tone.distortion;
            level[i] = analysis::toDb (tone.level);
            CHECK_LT (tone.second, 0.002); // symmetric
            if (i > 0) CHECK_GT (distortion[i], 1.05 * distortion[i - 1]);
        }
        INFO ("warm %s, drive 0 0.25 0.5 0.75 1: distortion %.3f %.2f %.1f %.1f %.1f %%, level %+.1f %+.1f %+.1f %+.1f %+.1f dB", warm ? "on " : "off",
              distortion[0], distortion[1], distortion[2], distortion[3], distortion[4], level[0], level[1], level[2], level[3], level[4]);
        CHECK_LT (distortion[0], warm ? 0.5 : 0.1);
        CHECK_GT (distortion[4], warm ? 28.0 : 20.0);
        CHECK_NEAR (level[0], 0.0, 0.2);
        CHECK_LT (level[4], 15.0); // drive is meant to make it louder
    }
    const Patch half = patch (FilterType::LowPass, true, 4000.0, 0.0, 0.3), warmHalf { half.filter, true };
    CHECK_GT (analyse (run (x, kRate, warmHalf), freq).distortion, 1.5 * analyse (run (x, kRate, half), freq).distortion);
}

TEST_CASE ("filter: levels over the whole range of drive and resonance")
{
    Signal saw = silence (0.4);
    for (size_t i = 0; i < saw.size(); ++i) saw[i] = (float) (2.0 * std::fmod ((double) i * 110.0 / kRate, 1.0) - 1.0);
    const auto levels = [&saw] (FilterType type, double reso, double drive, bool warm)
    {
        const Signal y = run (saw, kRate, patch (type, true, 1500.0, reso, drive, warm));
        return std::pair { analysis::toDb (analysis::rms (y, y.size() / 2)), analysis::peak (y) };
    };
    for (const auto type : kTypes)
        for (const bool warm : { false, true })
        {
            const double reference = levels (type, 0.0, 0.0, warm).first;
            double lowest = 100.0, highest = -100.0, peak = 0.0;
            for (const double reso : { 0.0, 0.3, 0.6, 0.85 })
                for (const double drive : { 0.0, 0.3, 0.6, 1.0 })
                {
                    const auto [rms, top] = levels (type, reso, drive, warm);
                    lowest = std::min (lowest, rms - reference);
                    highest = std::max (highest, rms - reference);
                    peak = std::max (peak, top);
                }
            INFO ("%s warm %s: rms %+.1f to %+.1f dB over resonance 0 to 0.85 and drive 0 to 1, peak %.2f",
                  name (type), warm ? "on " : "off", lowest, highest, peak);
            CHECK_GT (lowest, -11.0);
            CHECK_LT (highest, 30.0);
            CHECK_LT (peak, 14.0);
        }
}

TEST_CASE ("filter: precise at 20 Hz and 352.8 kHz")
{
    const double rate = 352800.0;
    for (const bool slope24 : { false, true })
    {
        const Patch p = patch (FilterType::LowPass, slope24, 20.0);
        const Signal constant = run (Signal ((size_t) rate, 0.5f), rate, p);
        CHECK_NEAR (constant.back(), 0.5, 2.0e-3);

        Signal y = run (sine (20.0, 0.1, 1.0, rate), rate, p);
        // Fit the sine over ten periods; what remains is noise and distortion
        const size_t start = y.size() / 2, n = y.size() - start;
        std::complex<double> sum = 0.0;
        const auto phasor = [rate] (size_t i) { return std::polar (1.0, 2.0 * analysis::kPi * 20.0 * (double) i / rate); };
        for (size_t i = start; i < y.size(); ++i) sum += (double) y[i] * std::conj (phasor (i)) * 2.0 / (double) n;
        Signal rest (y.begin() + (std::ptrdiff_t) start, y.end());
        for (size_t i = 0; i < n; ++i) rest[i] -= (float) (sum * phasor (start + i)).real();
        const double gain = analysis::toDb (std::abs (sum) / 0.1), noise = analysis::toDb (analysis::rms (rest) / (std::abs (sum) * std::sqrt (0.5)));
        INFO ("%d dB/oct: %.3f dB at the cutoff, noise and distortion %.0f dB below the signal", slope24 ? 24 : 12, gain, -noise);
        CHECK_NEAR (gain, slope24 ? -12.04 : -6.02, 0.05);
        CHECK_LT (noise, -65.0);
    }
}

TEST_CASE ("filter: bounded for any input and any jump of the settings")
{
    // With everything the engine can ask for, and with far more: modulation adds to the resonance, and several voices' worth of signal
    struct Case { double rate; int hold; float loudest, mostReso, limit; }; // hold: blocks between jumps
    for (const Case& c : { Case { 8000.0, 1, 20.0f, 3.0f, 2000.0f }, Case { 8000.0, 50, 20.0f, 3.0f, 2000.0f },
                           Case { 44100.0, 1, 4.0f, 2.0f, 300.0f }, Case { 44100.0, 50, 4.0f, 2.0f, 300.0f },
                           Case { 88200.0, 1, 4.0f, 2.0f, 300.0f }, Case { 88200.0, 50, 4.0f, 2.0f, 300.0f },
                           Case { 88200.0, 1, 20.0f, 3.0f, 2000.0f }, Case { 88200.0, 50, 20.0f, 3.0f, 2000.0f },
                           Case { 352800.0, 1, 4.0f, 2.0f, 300.0f }, Case { 352800.0, 50, 4.0f, 2.0f, 300.0f },
                           Case { 768000.0, 1, 20.0f, 3.0f, 2000.0f }, Case { 768000.0, 50, 20.0f, 3.0f, 2000.0f } })
    {
        const double rate = c.rate;
        const int hold = c.hold;
        Rng rng;
        VoiceFilter filter;
        FilterBlock parts[2];
        bool warm = false, finite = true;
        float amplitude = 1.0f, worst = 0.0f;
        for (int block = 0; block < 12000; ++block)
        {
            if (block % hold == 0)
            {
                for (auto& p : parts)
                {
                    p.type = (FilterType) (rng.nextU32() & 3);
                    p.slope24 = rng.next01() < 0.5f;
                    p.cutoffHz = 8.0f * std::pow (3400.0f, rng.next01()); // 8 Hz to 27 kHz
                    p.reso = c.mostReso * rng.next01();
                    p.drive = std::clamp (1.6f * rng.next01() - 0.3f, 0.0f, 1.0f);
                }
                warm = rng.next01() < 0.5f;
                amplitude = c.loudest * rng.next01();
            }
            float x[4][kMaxInternalBlock];
            const int n = 1 + (int) (rng.nextU32() % kMaxInternalBlock);
            for (auto& lane : x)
                for (int i = 0; i < n; ++i) lane[i] = amplitude * rng.nextBipolar();
            filter.process (parts[0], parts[1], warm, rate, x[0], x[1], x[2], x[3], n);
            for (const auto& lane : x)
                for (int i = 0; i < n; ++i)
                {
                    finite = finite && std::isfinite (lane[i]);
                    worst = std::max (worst, std::fabs (lane[i]));
                }
        }
        INFO ("%6.0f Hz, new settings every %2d blocks, noise up to +-%.0f, resonance up to %.0f: peak %.2f", rate, hold, (double) c.loudest, (double) c.mostReso, (double) worst);
        CHECK (finite);
        CHECK_LT (worst, c.limit);
    }
}

TEST_CASE ("filter: switches and jumps do not click")
{
    using T = FilterType;
    struct Change { const char* name; Patch before, after; };
    const Change changes[] {
        { "LP12 to LP24",      patch (T::LowPass, false, 1000.0),           patch (T::LowPass, true, 1000.0) },
        { "LP24 to HP24",      patch (T::LowPass, true, 1000.0),            patch (T::HighPass, true, 1000.0) },
        { "HP12 to BP24",      patch (T::HighPass, false, 100.0),           patch (T::BandPass, true, 200.0) },
        { "LP24 to bypass",    patch (T::LowPass, true, 1000.0),            patch (T::Bypass, true, 1000.0) },
        { "bypass to HP12",    patch (T::Bypass, false, 1000.0),            patch (T::HighPass, false, 1000.0) },
        { "warm on",           patch (T::LowPass, true, 1000.0, 0.5, 0.5),  patch (T::LowPass, true, 1000.0, 0.5, 0.5, true) },
        { "warm off",          patch (T::LowPass, true, 1000.0, 0.5, 0.5, true), patch (T::LowPass, true, 1000.0, 0.5, 0.5) },
        { "drive 0 to 1",      patch (T::LowPass, true, 1000.0),            patch (T::LowPass, true, 1000.0, 0.0, 1.0) },
        { "drive 1 to 0",      patch (T::LowPass, true, 1000.0, 0.0, 1.0),  patch (T::LowPass, true, 1000.0) },
        { "resonance 0 to .8", patch (T::LowPass, true, 1000.0),            patch (T::LowPass, true, 1000.0, 0.8) },
        { "cutoff 8 k to 100", patch (T::LowPass, true, 8000.0),            patch (T::LowPass, true, 100.0) } };
    const Signal x = sine (150.0, 0.8, 0.4);
    const size_t change = x.size() / 64 * 32 + 1600;
    for (const auto& c : changes)
    {
        // Switches jump. Knobs glide like in the engine: a time constant of 6 ms, one step per block
        const auto between = [&c] (float t)
        {
            Patch now = c.after;
            now.filter.cutoffHz = c.before.filter.cutoffHz * std::pow (c.after.filter.cutoffHz / c.before.filter.cutoffHz, t);
            now.filter.reso = lerp (c.before.filter.reso, c.after.filter.reso, t);
            now.filter.drive = lerp (c.before.filter.drive, c.after.filter.drive, t);
            return now;
        };
        const Signal y = runWith (x, kRate, [&] (size_t i)
        {
            return i < change ? c.before : between (1.0f - (float) std::exp (-(double) (i - change + 32) / (0.006 * kRate)));
        });
        const Signal before = run (x, kRate, c.before), after = run (x, kRate, c.after);
        Signal cut = before;
        std::copy (after.begin() + (std::ptrdiff_t) change, after.end(), cut.begin() + (std::ptrdiff_t) change);
        const size_t end = change + 2000;
        double top = std::max (analysis::peak (before, change, 2000), analysis::peak (after, change, 2000));
        for (const float t : { 0.25f, 0.5f, 0.75f }) top = std::max (top, analysis::peak (run (x, kRate, between (t)), change, 2000)); // half the drive is louder than all of it
        INFO ("%-18s kink %.4f (steady %.4f, plain switch %.3f), peak %.2f (steady %.2f)", c.name, kink (y, change, end),
              std::max (kink (before, change, end), kink (after, change, end)), kink (cut, change, end), analysis::peak (y, change, 2000), top);
        CHECK_LT (kink (y, change, end), 0.03);
        CHECK_LT (analysis::peak (y, change, 2000), 1.2 * std::max (top, 0.8));
    }
}

TEST_CASE ("filter: fast modulation is smooth")
{
    // The cutoff follows a 50 Hz LFO over four octaves; nothing of it may appear at the rate of the blocks
    const Signal y = runWith (sine (100.0, 0.5, 0.8), kRate, [] (size_t i)
    {
        const double lfo = 0.5 + 0.5 * std::sin (2.0 * analysis::kPi * 50.0 * (double) (i + 32) / kRate);
        return patch (FilterType::LowPass, true, 250.0 * std::pow (16.0, lfo), 0.5);
    });
    const auto spectrum = analysis::spectrumDb (y, 4096, 65536);
    double worst = -300.0;
    for (size_t bin = 0; bin < spectrum.size(); ++bin)
        if (std::fabs ((double) bin * kRate / 65536.0 - kRate / 32.0) < 260.0) worst = std::max (worst, spectrum[bin]);
    INFO ("around the block rate: %.1f dBFS", worst);
    CHECK_LT (worst, -80.0);
}

TEST_CASE ("filter: a new note starts with its settings, bypass is exact")
{
    const Signal ones (64, 1.0f);
    CHECK_LT (std::fabs (run (ones, kRate, patch (FilterType::LowPass, true, 20.0))[0]), 0.01);  // no fade from the dry signal
    CHECK_GT (run (ones, kRate, patch (FilterType::HighPass, false, 20.0))[0], 0.5);              // no latency
    CHECK (run (sine (440.0, 3.0, 0.05), kRate, patch (FilterType::Bypass, true, 100.0, 1.0, 1.0, true)) == sine (440.0, 3.0, 0.05));
}

TEST_CASE ("filter: the four signals do not touch each other")
{
    using Lanes = std::array<Signal, 4>;
    const auto noise = [] (size_t only) // in one lane, or in all of them if there is no such lane
    {
        Rng rng;
        Lanes x;
        for (size_t c = 0; c < 4; ++c)
        {
            x[c].resize (6400);
            for (auto& v : x[c]) v = rng.nextBipolar() * (only == c || only > 3 ? 3.0f : 0.0f);
        }
        return x;
    };
    const auto render = [] (Lanes x, const Patch& a, const Patch& b)
    {
        VoiceFilter filter;
        for (size_t i = 0; i < x[0].size(); i += 64)
            filter.process (a.filter, b.filter, true, kRate, &x[0][i], &x[1][i], &x[2][i], &x[3][i], 64);
        return x;
    };
    const Patch a = patch (FilterType::LowPass, true, 900.0, 1.2, 0.5), b = patch (FilterType::HighPass, true, 300.0, 0.3, 1.0);
    const Signal nothing (6400);
    const Lanes silent = render ({ nothing, nothing, nothing, nothing }, a, b);
    for (size_t loud = 0; loud < 4; ++loud)
    {
        const Lanes y = render (noise (loud), a, b);
        for (size_t c = 0; c < 4; ++c) CHECK ((y[c] == silent[c]) == (c != loud));
    }

    // Nor do the settings of one part reach the other, not even its bypass
    const Lanes all = noise (4), both = render (all, a, b), onlyB = render (all, patch (FilterType::Bypass, true, 50.0), b);
    CHECK (both[2] == onlyB[2] && both[3] == onlyB[3]);
    CHECK (all[0] == onlyB[0] && all[1] == onlyB[1]);
}

TEST_CASE ("filter: the block length does not matter")
{
    for (const bool slope24 : { false, true })
        for (const bool warm : { false, true })
        {
            const Patch p = patch (FilterType::LowPass, slope24, 1200.0, 0.7, 0.4, warm);
            const Signal x = sine (330.0, 1.0, 0.1), whole = run (x, kRate, p);
            Signal y = x, other[3] { x, x, x };
            VoiceFilter filter;
            size_t pos = 0;
            for (int n = 1; pos < x.size(); n = n % kMaxInternalBlock + 1)
            {
                n = (int) std::min ((size_t) n, x.size() - pos);
                filter.process (p.filter, p.filter, warm, kRate, &y[pos], &other[0][pos], &other[1][pos], &other[2][pos], n);
                pos += (size_t) n;
            }
            double worst = 0.0;
            for (size_t i = 0; i < x.size(); ++i) worst = std::max (worst, std::fabs ((double) y[i] - whole[i]));
            CHECK_LT (worst, 1.0e-4);
            CHECK (y == other[0] && y == other[1] && y == other[2]);
        }
}

TEST_CASE ("filter: speed")
{
    for (const auto type : { FilterType::LowPass, FilterType::HighPass })
        for (const bool warm : { false, true })
        {
            VoiceFilter filter;
            Patch p = patch (type, true, 1000.0, 1.3, 0.3, warm); // it oscillates: no input needed
            float x[4][32] {};
            double best = 1.0e9;
            for (int pass = 0; pass < 20; ++pass)
            {
                const auto start = std::chrono::steady_clock::now();
                for (int block = 0; block < 1000; ++block)
                {
                    p.filter.cutoffHz = 1000.0f + (float) block;
                    for (auto& lane : x) std::fill (std::begin (lane), std::end (lane), 0.0f);
                    filter.process (p.filter, p.filter, warm, kRate, x[0], x[1], x[2], x[3], 32);
                }
                best = std::min (best, std::chrono::duration<double, std::nano> (std::chrono::steady_clock::now() - start).count() / 32000.0);
            }
            INFO ("%s24, warm %s: %.1f ns per sample of the four signals, in blocks of 32", name (type), warm ? "on " : "off", best);
            CHECK (std::isfinite (x[0][0]));
        }
}
