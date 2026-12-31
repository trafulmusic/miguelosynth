// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt
// Reverb and StereoDelay.
#include "support/Analysis.h"
#include "support/MiniTest.h"
#include "engine/fx/Reverb.h"
#include "engine/fx/StereoDelay.h"

#include <chrono>

using namespace miguelo;

namespace
{
constexpr double kRate = 48000.0;
constexpr double kRates[] { 44100.0, 48000.0, 96000.0, 192000.0 };

struct Stereo
{
    std::vector<float> l, r;
    explicit Stereo (double seconds, double rate = kRate) : l ((size_t) (seconds * rate), 0.0f), r (l) {}
    int size() const { return (int) l.size(); }
};

/** Processes everything in chunks. settingsAt (n) gives the settings from sample n on. */
template <typename Fx, typename SettingsAt>
void render (Fx& fx, Stereo& x, SettingsAt settingsAt, int chunk = 64)
{
    for (int i = 0; i < x.size(); i += chunk)
        fx.process (x.l.data() + i, x.r.data() + i, std::min (chunk, x.size() - i), settingsAt (i));
}

template <typename Fx, typename Settings>
void renderFixed (Stereo& x, const Settings& s, double rate = kRate, int chunk = 64)
{
    Fx fx;
    fx.prepare (rate);
    render (fx, x, [&s] (int) { return s; }, chunk);
}

ReverbSettings room (float size, float damp)
{
    ReverbSettings s;
    s.on = true;
    s.size = size;
    s.damp = damp;
    s.predelayMs = 0.0f;
    s.mix = 1.0f;
    return s;
}

/** What one turn through the reverb leaves of a frequency: the gain is set by size, a one-pole low-pass by damp. A turn
    takes 28.8 ms on average. */
double turnGain (double size, double damp, double hz)
{
    const double pole = 0.4 * damp, sine = std::sin (analysis::kPi * hz / 44100.0);
    return 0.998 * 7.0 * size / (1.0 + 6.0 * size) / std::sqrt (1.0 + 4.0 * pole / ((1.0 - pole) * (1.0 - pole)) * sine * sine);
}

Stereo impulseResponse (const ReverbSettings& s, double seconds, double rate = kRate, float left = 1.0f, float right = 1.0f)
{
    Stereo x (seconds, rate);
    x.l[0] = left;
    x.r[0] = right;
    renderFixed<Reverb> (x, s, rate);
    return x;
}

DelaySettings echoes (float leftMs, float rightMs, float feedback)
{
    DelaySettings s;
    s.on = true;
    s.timeLeftMs = leftMs;
    s.timeRightMs = rightMs;
    s.feedback = feedback;
    s.mix = 1.0f;
    return s;
}

//==============================================================================
/** Second-order section of a Butterworth low- or high-pass. */
struct Biquad
{
    double b0, b1, b2, a1, a2, z1 = 0.0, z2 = 0.0;

    Biquad (bool highPass, double hz, double q, double rate)
    {
        const double w = 2.0 * analysis::kPi * hz / rate, c = std::cos (w), alpha = std::sin (w) / (2.0 * q), a0 = 1.0 + alpha;
        b1 = (highPass ? -1.0 - c : 1.0 - c) / a0;
        b0 = b2 = std::fabs (b1) * 0.5;
        a1 = -2.0 * c / a0;
        a2 = (1.0 - alpha) / a0;
    }
    double process (double x)
    {
        const double y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
};

std::vector<float> filtered (const std::vector<float>& x, std::vector<Biquad> sections)
{
    std::vector<float> y (x.size());
    for (size_t i = 0; i < x.size(); ++i)
    {
        double v = x[i];
        for (auto& s : sections) v = s.process (v);
        y[i] = (float) v;
    }
    return y;
}

std::vector<float> octaveBand (const std::vector<float>& x, double centre, double rate)
{
    const double lo = centre / std::sqrt (2.0), hi = centre * std::sqrt (2.0);
    return filtered (x, { { true, lo, 0.541, rate }, { true, lo, 1.307, rate }, { false, hi, 0.541, rate }, { false, hi, 1.307, rate } });
}

/** What octaveBand() leaves of the power at x times its centre. */
double octaveWeight (double x) { return 1.0 / ((1.0 + std::pow (x * std::sqrt (2.0), -8.0)) * (1.0 + std::pow (x / std::sqrt (2.0), 8.0))); }

/** RT60 from the slope of the energy still to come between -5 and -35 dB. */
double decayTime (const std::vector<float>& x, double rate)
{
    std::vector<double> rest (x.size() + 1, 0.0);
    for (size_t i = x.size(); i-- > 0;) rest[i] = rest[i + 1] + (double) x[i] * x[i];
    double n = 0.0, st = 0.0, sd = 0.0, stt = 0.0, sdt = 0.0;
    for (size_t i = 0; i < x.size(); i += 16)
    {
        const double db = 10.0 * std::log10 (rest[i] / rest[0] + 1.0e-30), t = (double) i / rate;
        if (db > -5.0) continue;
        if (db < -35.0) break;
        n += 1.0;
        st += t;
        sd += db;
        stt += t * t;
        sdt += t * db;
    }
    return -60.0 * (n * stt - st * st) / (n * sdt - st * sd);
}

double correlation (const std::vector<float>& a, const std::vector<float>& b)
{
    double ab = 0.0, aa = 0.0, bb = 0.0;
    for (size_t i = 0; i < a.size(); ++i)
    {
        ab += (double) a[i] * b[i];
        aa += (double) a[i] * a[i];
        bb += (double) b[i] * b[i];
    }
    return ab / std::sqrt (aa * bb);
}

double levelDb (const Stereo& x, double fromSeconds, double rate = kRate)
{
    const double l = analysis::rms (x.l, (size_t) (fromSeconds * rate)), r = analysis::rms (x.r, (size_t) (fromSeconds * rate));
    return 10.0 * std::log10 (0.5 * (l * l + r * r) + 1.0e-30);
}

/** Loudest sample above 8 kHz in dBFS. The test signals below have nothing there: what remains are clicks. */
double clickDb (const std::vector<float>& x, double fromSeconds, double rate = kRate)
{
    const auto y = filtered (x, { { true, 8000.0, 0.510, rate }, { true, 8000.0, 0.601, rate }, { true, 8000.0, 0.900, rate }, { true, 8000.0, 2.563, rate } });
    return analysis::toDb (analysis::peak (y, (size_t) (fromSeconds * rate)));
}

/** Three low sines, -3 dBFS peak. */
Stereo lowChord (double seconds, double rate = kRate)
{
    Stereo x (seconds, rate);
    for (int i = 0; i < x.size(); ++i)
    {
        const double t = 2.0 * analysis::kPi * i / rate, fadeIn = std::min (1.0, i / (0.05 * rate));
        x.l[(size_t) i] = (float) (0.235 * fadeIn * (std::sin (110.0 * t) + std::sin (277.2 * t) + std::sin (659.3 * t)));
        x.r[(size_t) i] = (float) (0.235 * fadeIn * (std::sin (110.0 * t + 1.0) + std::sin (277.2 * t + 2.0) + std::sin (659.3 * t + 0.5)));
    }
    return x;
}

Stereo noise (double seconds, float level, double rate = kRate)
{
    Rng rng;
    Stereo x (seconds, rate);
    for (int i = 0; i < x.size(); ++i)
    {
        x.l[(size_t) i] = level * rng.nextBipolar();
        x.r[(size_t) i] = level * rng.nextBipolar();
    }
    return x;
}
} // namespace

//==============================================================================
TEST_CASE ("reverb: decay time of every octave follows size and damp")
{
    // High frequencies die before low ones: the ideal is the sum of all decays that octaveBand() lets through
    auto ideal = [] (double size, double damp, double centre)
    {
        std::vector<float> envelope ((size_t) (1.2 * (double) Reverb::decaySeconds ((float) size) * 1000.0));
        for (size_t ms = 0; ms < envelope.size(); ++ms)
        {
            double energy = 0.0;
            for (double x = 0.1; x < 3.0; x += 0.05) energy += octaveWeight (x) * std::pow (turnGain (size, damp, centre * x), 2.0 * (double) ms / 28.8);
            envelope[ms] = (float) std::sqrt (energy);
        }
        return decayTime (envelope, 1000.0);
    };
    INFO ("RT60 in s (ideal)            125          250          500           1k           2k           4k           8k Hz");
    for (float size : { 0.3f, 0.5f, 0.7f, 0.9f })
        for (float damp : { 0.0f, 0.5f, 1.0f })
        {
            const auto x = impulseResponse (room (size, damp), 0.3 + (double) Reverb::decaySeconds (size));
            std::string text;
            for (double hz : { 125.0, 250.0, 500.0, 1000.0, 2000.0, 4000.0, 8000.0 })
            {
                const double t = decayTime (octaveBand (x.l, hz, kRate), kRate), wanted = ideal (size, damp, hz);
                char part[40];
                std::snprintf (part, sizeof (part), " %5.2f (%5.2f)", t, wanted);
                text += part;
                CHECK_NEAR (t / wanted, 1.0, 0.18);       // the build-up lengthens short ones a little
            }
            INFO ("size %.1f damp %.1f %s", (double) size, (double) damp, text.c_str());
        }
    CHECK_NEAR (Reverb::decaySeconds (0.5f), 1.47, 0.02);
    CHECK_NEAR (Reverb::decaySeconds (1.0f), 99.4, 1.0);
    CHECK (Reverb::decaySeconds (0.0f) == 0.0f);
}

TEST_CASE ("reverb: builds up on time, dense, and decays without steps or gaps")
{
    // At size 0 there is only the first turn
    auto at = [] (double ms) { return (size_t) (ms * 0.001 * kRate); };
    const auto once = impulseResponse (room (0.0f, 0.0f), 0.4);
    std::vector<double> sum;
    for (size_t i = 0; i < once.l.size(); ++i) sum.push_back ((sum.empty() ? 0.0 : sum.back()) + (double) once.l[i] * once.l[i] + (double) once.r[i] * once.r[i]);
    auto arrival = [&] (double share) { return (double) (std::lower_bound (sum.begin(), sum.end(), share * sum.back()) - sum.begin()) * 1000.0 / kRate; };
    INFO ("5 / 50 / 95 %% of the energy of the first turn within %.0f / %.0f / %.0f ms (expected: 34 / 67 / 113 ms)", arrival (0.05), arrival (0.5), arrival (0.95));
    CHECK_NEAR (arrival (0.05), 34.0, 4.0);
    CHECK_NEAR (arrival (0.5), 67.0, 4.0);
    CHECK_NEAR (arrival (0.95), 113.0, 4.0);

    for (float size : { 0.5f, 0.9f })
    {
        const auto x = impulseResponse (room (size, 0.0f), 1.0);
        const double t60 = (double) Reverb::decaySeconds (size);

        // Normalised echo density: samples beyond one standard deviation, 1 = as many as in Gaussian noise
        double sparsest = 10.0;
        for (double ms = 60.0; ms < 300.0; ms += 5.0)
        {
            const double sigma = analysis::rms (x.l, at (ms), at (20.0));
            int beyond = 0;
            for (size_t i = at (ms); i < at (ms + 20.0); ++i) beyond += std::fabs (x.l[i]) > sigma ? 1 : 0;
            sparsest = std::min (sparsest, beyond / (0.3173 * (double) at (20.0)));
        }

        // Energy in 4 ms windows against a straight decay
        auto straightened = [&] (double ms)
        {
            const double l = analysis::rms (x.l, at (ms), at (4.0)), r = analysis::rms (x.r, at (ms), at (4.0));
            return 10.0 * std::log10 (0.5 * (l * l + r * r)) + 60.0 * 0.001 * ms / t60;
        };
        double mean = 0.0, lowest = 300.0, highest = -300.0;
        for (double ms = 120.0; ms < 500.0; ms += 1.0) mean += straightened (ms) / 380.0;
        for (double ms = 120.0; ms < 500.0; ms += 1.0)
        {
            lowest = std::min (lowest, straightened (ms));
            highest = std::max (highest, straightened (ms));
        }
        INFO ("size %.1f: echo density at least %.2f from 60 ms on, 4 ms energy %+.1f .. %+.1f dB around a straight decay", (double) size, sparsest, lowest - mean, highest - mean);
        CHECK_GT (sparsest, 0.7);
        CHECK_LT (highest - lowest, 6.0);
    }
}

namespace
{
struct Peakiness { double spread, maxDb; };

/** Spectrum of a tail relative to its local average, straightened with its RT60. Gaussian noise has a spread
    (standard deviation / mean of the power) of 1; isolated resonances raise it. */
Peakiness peakiness (const std::vector<float>& x, size_t from, size_t n, double t60, double lowHz, double highHz)
{
    std::vector<std::complex<double>> s (n);
    for (size_t i = 0; i < n; ++i)
    {
        const double window = 0.5 - 0.5 * std::cos (2.0 * analysis::kPi * (double) i / (double) n);
        s[i] = window * x[from + i] * std::pow (10.0, 3.0 * (double) i / (t60 * kRate));
    }
    analysis::fft (s);
    std::vector<double> sums (n / 2 + 1, 0.0);
    for (size_t i = 0; i < n / 2; ++i) sums[i + 1] = sums[i] + std::norm (s[i]);
    const size_t reach = 60;
    double count = 0.0, sum = 0.0, squares = 0.0, most = 0.0;
    for (size_t i = (size_t) (lowHz * (double) n / kRate); i < (size_t) (highHz * (double) n / kRate); ++i)
    {
        const size_t a = std::max (i, reach) - reach, b = i + reach;
        const double ratio = std::norm (s[i]) * (double) (b - a) / (sums[b] - sums[a]);
        count += 1.0;
        sum += ratio;
        squares += ratio * ratio;
        most = std::max (most, ratio);
    }
    const double mean = sum / count;
    return { std::sqrt (squares / count - mean * mean) / mean, 10.0 * std::log10 (most) };
}
}

TEST_CASE ("reverb: the late tail has no isolated resonances")
{
    const size_t n = 32768;
    const auto reference = noise (0.7, 1.0f);
    const auto ideal = peakiness (reference.l, 0, n, 1.0e9, 200.0, 8000.0);
    INFO ("white noise: spread %.2f, highest peak %.1f dB above its surroundings", ideal.spread, ideal.maxDb);
    for (float size : { 0.3f, 0.55f, 0.75f, 0.9f })
    {
        const double t60 = (double) Reverb::decaySeconds (size), start = 0.3 * t60 + 0.1;
        const auto x = impulseResponse (room (size, 0.0f), start + 0.7);
        const auto p = peakiness (x.l, (size_t) (start * kRate), n, t60, 200.0, 8000.0);
        INFO ("size %.2f, from %.1f s: spread %.2f, highest peak %.1f dB", (double) size, start, p.spread, p.maxDb);
        CHECK_LT (p.spread, 1.25);
        CHECK_LT (p.maxDb, 13.0);
    }
}

TEST_CASE ("reverb: mono in, unrelated sides out, whose sum does not depend on the width")
{
    for (float size : { 0.0f, 0.5f, 0.9f })
    {
        auto s = room (size, 0.4f);
        const auto both = impulseResponse (s, 0.8), left = impulseResponse (s, 0.8, kRate, 1.0f, 0.0f);
        s.width = 0.0f;
        const auto mono = impulseResponse (s, 0.8);
        double half = 0.0, sum = 0.0;
        for (size_t i = 0; i < both.l.size(); ++i)
        {
            half = std::max (half, (double) std::max (std::fabs (2.0f * left.l[i] - both.l[i]), std::fabs (2.0f * left.r[i] - both.r[i])));
            sum = std::max (sum, (double) std::fabs (mono.l[i] + mono.r[i] - both.l[i] - both.r[i]));
        }
        INFO ("size %.1f: correlation of left and right %+.3f, balance %+.2f dB", (double) size, correlation (both.l, both.r), analysis::toDb (analysis::rms (both.l) / analysis::rms (both.r)));
        CHECK_NEAR (correlation (both.l, both.r), 0.0, 0.15);
        CHECK_NEAR (analysis::toDb (analysis::rms (both.l) / analysis::rms (both.r)), 0.0, 1.0);
        CHECK_LT (half, 1.0e-6);
        CHECK_LT (sum, 1.0e-6);
        CHECK (mono.l == mono.r);
    }
}

TEST_CASE ("reverb: level and colour follow from the losses of a turn")
{
    // The turns add up to 0.052 / (1 - g^2) times the energy of the input
    const double bands[] { 250, 1000, 4000, 12000 };
    Stereo click (0.5);
    click.l[0] = 1.0f;
    INFO ("energy of the response in dB (expected)     250 Hz          1 kHz          4 kHz         12 kHz");
    for (float size : { 0.0f, 0.3f, 0.6f, 0.8f, 0.9f })
        for (float damp : { 0.0f, 1.0f })
        {
            const auto x = impulseResponse (room (size, damp), 0.5 + 1.2 * (double) Reverb::decaySeconds (size));
            std::string text;
            for (double hz : bands)
            {
                double weight = 0.0, wanted = 0.0, energy = 0.0, input = 0.0;
                for (double r = 0.1; r < std::min (3.0, 22000.0 / hz); r += 0.05)
                {
                    const double g = turnGain (size, damp, hz * r);
                    weight += octaveWeight (r);
                    wanted += octaveWeight (r) * 0.052 / (1.0 - g * g);
                }
                for (const auto* c : { &x.l, &x.r })
                    for (float v : octaveBand (*c, hz, kRate)) energy += 0.5 * (double) v * v;
                for (float v : octaveBand (click.l, hz, kRate)) input += (double) v * v;
                const double level = 10.0 * std::log10 (energy / input), expected = 10.0 * std::log10 (wanted / weight);
                char part[40];
                std::snprintf (part, sizeof (part), "  %+5.1f (%+5.1f)", level, expected);
                text += part;
                CHECK_LT (level, expected + 1.0);
                CHECK_GT (level, expected - (hz < 10000.0 ? 1.0 : 3.5));     // the moving lines cost some treble
            }
            INFO ("size %.1f damp %.0f                      %s", (double) size, (double) damp, text.c_str());
        }
}

TEST_CASE ("reverb: the first reflection comes after the predelay")
{
    for (double rate : kRates)
        for (float ms : { 0.0f, 10.0f, 80.0f, 200.0f })
        {
            auto s = room (0.5f, 0.4f);
            s.predelayMs = ms;
            const auto x = impulseResponse (s, 0.3, rate);
            const auto first = (double) (std::find_if (x.l.begin(), x.l.end(), [] (float v) { return v != 0.0f; }) - x.l.begin());
            CHECK_NEAR (first, 0.001 * ((double) ms + 15.93) * rate, 2.0);
        }
}

TEST_CASE ("reverb: sounds the same at every sample rate")
{
    double reference[3][2] {};
    for (double rate : kRates)
    {
        const auto x = impulseResponse (room (0.5f, 0.6f), 1.5, rate);
        const double bands[3] { 1000.0, 8000.0, 14000.0 };
        std::string text;
        for (int k = 0; k < 3; ++k)
        {
            const auto band = octaveBand (x.l, bands[k], rate);
            const double t = decayTime (band, rate), rms = analysis::rms (band);
            const double level = 10.0 * std::log10 (rms * rms * (double) band.size() * rate / kRate);     // a click is softer at higher rates
            if (rate == kRates[0])
            {
                reference[k][0] = t;
                reference[k][1] = level;
            }
            char part[60];
            std::snprintf (part, sizeof (part), "   %5.0f Hz: %.2f s, %.1f dB", bands[k], t, level);
            text += part;
            CHECK_NEAR (t, reference[k][0], 0.1);
            CHECK_NEAR (level, reference[k][1], 1.0);
        }
        INFO ("%6.0f: RT60 and energy at%s", rate, text.c_str());
    }
}

TEST_CASE ("reverb: tails die exponentially down to exact silence")
{
    Stereo x (5.0);
    x.l[0] = x.r[0] = 1.0f;
    Reverb reverb;
    reverb.prepare (kRate);
    const auto s = room (0.25f, 0.3f);
    render (reverb, x, [&s] (int) { return s; });
    const double t60 = (double) Reverb::decaySeconds (0.25f);
    auto level = [&] (double seconds) { return analysis::toDb (analysis::rms (x.l, (size_t) (seconds * kRate), 4800)); };
    const double slope = level (0.2) - level (0.2 + t60);
    size_t last = x.l.size() - 1;
    while (last > 0 && x.l[last] == 0.0f && x.r[last] == 0.0f) --last;
    INFO ("RT60 %.2f s: %.0f dBFS after 0.2 s, %.1f dB less one RT60 later, exactly silent after %.2f s", t60, level (0.2), slope, (double) last / kRate);
    CHECK_NEAR (slope, 60.0, 6.0);
    CHECK_LT ((double) last / kRate, 1.3 + 3.0 * t60);

    // After that it wakes up as good as new
    Stereo again (0.5);
    again.l[0] = again.r[0] = 1.0f;
    render (reverb, again, [&s] (int) { return s; });
    CHECK_NEAR (levelDb (again, 0.0), levelDb (impulseResponse (s, 0.5), 0.0), 0.5);
}

namespace
{
/** Settings switched off leave the signal bit-identical, forget the past, and fade without clicks. */
template <typename Fx, typename Settings>
void checkSwitching (Settings on)
{
    Settings off = on;
    off.on = false;
    Fx fx;
    fx.prepare (kRate);
    const auto dry = lowChord (1.5);
    Stereo x = dry;
    render (fx, x, [&off] (int) { return off; });
    CHECK (x.l == dry.l && x.r == dry.r);

    // Half a second on, half a second off, on again
    x = dry;
    const int half = 24000;
    render (fx, x, [&] (int n) { return n / half == 1 ? off : on; });
    const int quiet = half + (int) (0.011 * kRate);
    CHECK (std::equal (x.l.begin() + quiet, x.l.begin() + 2 * half, dry.l.begin() + quiet));
    CHECK (std::equal (x.r.begin() + quiet, x.r.begin() + 2 * half, dry.r.begin() + quiet));
    const double click = std::max (clickDb (x.l, 0.1), clickDb (x.r, 0.1));
    INFO ("loudest click when switching: %.0f dBFS", click);
    CHECK_LT (click, -60.0);

    // Off and on again in silence: nothing may come back
    Stereo silence (1.0);
    fx.process (x.l.data(), x.r.data(), 64, off);
    render (fx, silence, [&] (int n) { return n < 4800 ? off : on; });
    CHECK (analysis::peak (silence.l) < 1.0 && analysis::peak (silence.l, 4800) == 0.0 && analysis::peak (silence.r, 4800) == 0.0);
}

/** What a filter before the effect holds on to for ever keeps nothing awake: in the end the signal passes untouched. */
template <typename Fx, typename Settings>
void checkSleep (const Settings& s, double seconds)
{
    Stereo x = noise (seconds, 0.3f);
    const auto n = (std::ptrdiff_t) x.l.size();
    for (auto* side : { &x.l, &x.r }) std::fill (side->begin() + 4800, side->end(), 1.0e-36f);
    renderFixed<Fx> (x, s);
    CHECK (std::all_of (x.l.begin() + n / 2, x.l.end(), [] (float v) { return v == 1.0e-36f; }));
    CHECK (std::all_of (x.r.begin() + n / 2, x.r.end(), [] (float v) { return v == 1.0e-36f; }));
}

/** Jumps back and forth between settings every quarter of a second under a low chord. */
template <typename Fx, typename Settings>
void checkJumps (const char* what, const Settings& a, const Settings& b)
{
    double clicks[2];
    for (int jumping = 0; jumping < 2; ++jumping)
    {
        Fx fx;
        fx.prepare (kRate);
        Stereo x = lowChord (3.0);
        render (fx, x, [&] (int n) { return jumping == 1 && (n / 12000) % 2 == 1 ? b : a; });
        CHECK (analysis::allFinite (x.l) && analysis::allFinite (x.r));
        clicks[jumping] = std::max (clickDb (x.l, 0.8), clickDb (x.r, 0.8));
    }
    INFO ("%-28s above 8 kHz: %5.0f dBFS at rest, %5.0f dBFS while jumping", what, clicks[0], clicks[1]);
    CHECK_LT (clicks[1], -60.0);
}
}

TEST_CASE ("reverb: switching on and off")
{
    auto s = room (0.6f, 0.2f);
    s.mix = 0.8f;
    checkSwitching<Reverb> (s);
}

TEST_CASE ("reverb: no clicks when a parameter jumps")
{
    const auto base = room (0.5f, 0.2f);
    auto other = base;
    other.size = 0.0f;
    checkJumps<Reverb> ("size 0.5 <-> 0", base, other);
    auto large = base;
    large.size = 1.0f;
    checkJumps<Reverb> ("size 0 <-> 1", large, other);
    other = base;
    other.damp = 1.0f;
    checkJumps<Reverb> ("damp 0.2 <-> 1", base, other);
    other = base;
    other.predelayMs = 200.0f;
    checkJumps<Reverb> ("predelay 0 <-> 200 ms", base, other);
    other = base;
    other.width = 0.0f;
    checkJumps<Reverb> ("width 1 <-> 0", base, other);
    other = base;
    other.mix = 0.0f;
    checkJumps<Reverb> ("mix 1 <-> 0", base, other);
}

TEST_CASE ("reverb: size sweeps are smooth")
{
    // A sweep through all sizes and back in 2 s against the largest size
    Stereo largest = lowChord (4.0), sweep = largest;
    renderFixed<Reverb> (largest, room (1.0f, 0.2f));
    Reverb reverb;
    reverb.prepare (kRate);
    render (reverb, sweep, [] (int n) { return room ((float) std::fabs (std::remainder (n / 96000.0, 2.0)), 0.2f); });
    const double still = analysis::toDb (analysis::peak (largest.l)), moving = analysis::toDb (analysis::peak (sweep.l));
    INFO ("peak %.1f dBFS at the largest size, %.1f dBFS while sweeping; above 8 kHz %.0f dBFS", still, moving, clickDb (sweep.l, 0.5));
    CHECK_LT (moving, still);
    CHECK_LT (clickDb (sweep.l, 0.5), -80.0);
}

namespace
{
/** The output must be c * dry + (1 - c) * wet with c = cos (pi/2 mix). */
template <typename Fx, typename Settings>
void checkMixLaw (Settings s)
{
    const auto dry = noise (0.4, 0.2f);
    Stereo wet = dry;
    s.mix = 1.0f;
    renderFixed<Fx> (wet, s);
    for (float mix : { 0.0f, 0.2f, 0.5f, 0.8f })
    {
        Stereo x = dry;
        s.mix = mix;
        renderFixed<Fx> (x, s);
        if (mix == 0.0f) CHECK (x.l == dry.l && x.r == dry.r);
        const float a = std::cos (0.5f * kPi * mix), b = 1.0f - a;
        double worst = 0.0;
        for (size_t i = 0; i < x.l.size(); ++i)
            worst = std::max (worst, (double) std::max (std::fabs (x.l[i] - a * dry.l[i] - b * wet.l[i]), std::fabs (x.r[i] - a * dry.r[i] - b * wet.r[i])));
        CHECK_LT (worst, 1.0e-6);
    }
}

/** prepare() and reset() leave nothing of the past behind: a render can be repeated bit by bit. */
template <typename Fx, typename Settings>
void checkFreshStart (const Settings& s)
{
    const auto source = noise (0.4, 0.3f);
    Stereo fresh = source;
    renderFixed<Fx> (fresh, s);
    Fx fx;
    fx.prepare (96000.0);
    for (int round = 0; round < 3; ++round)
    {
        Stereo x = source;
        render (fx, x, [&s] (int) { return s; });
        if (round > 0) CHECK (x.l == fresh.l && x.r == fresh.r);
        if (round == 0) fx.prepare (kRate);
        else            fx.reset();
    }
}

/** Loud noise through random settings that jump with every chunk, chunks of random lengths. */
template <typename Fx, typename RandomSettings>
void checkRobustness (RandomSettings randomSettings)
{
    for (double rate : kRates)
    {
        Rng rng;
        rng.seed (77);
        Fx fx;
        fx.prepare (rate);
        double peak = 0.0;
        bool finite = true;
        for (int k = 0; k < 1500; ++k)
        {
            float l[200], r[200];
            const int n = (int) (rng.nextU32() % 201);
            const float level = k % 100 < 80 ? 8.0f : 0.0f;
            for (int i = 0; i < n; ++i)
            {
                l[i] = level * rng.nextBipolar();
                r[i] = level * rng.nextBipolar();
            }
            if (k % 400 == 399) fx.reset();
            fx.process (l, r, n, randomSettings (rng));
            for (int i = 0; i < n; ++i)
            {
                finite = finite && std::isfinite (l[i]) && std::isfinite (r[i]);
                peak = std::max (peak, (double) std::max (std::fabs (l[i]), std::fabs (r[i])));
            }
        }
        INFO ("%6.0f Hz: noise of +-8 comes out below %.1f", rate, peak);
        CHECK (finite);
        CHECK_LT (peak, 80.0);
    }
}

/** Prints the cost of a stereo sample; the best of many runs, since the machine is not ours alone. */
template <typename Fx, typename Settings>
void printSpeed (const char* what, const Settings& s)
{
    const auto source = noise (0.1, 0.2f);
    Fx fx;
    fx.prepare (kRate);
    double best = 1.0e9;
    for (int k = 0; k < 40; ++k)
    {
        Stereo x (0.1);
        std::copy (source.l.begin(), source.l.end(), x.l.begin());
        std::copy (source.r.begin(), source.r.end(), x.r.begin());
        const auto start = std::chrono::steady_clock::now();
        render (fx, x, [&s] (int) { return s; });
        best = std::min (best, std::chrono::duration<double, std::nano> (std::chrono::steady_clock::now() - start).count() / x.size());
        CHECK (std::isfinite (x.l.back()));
    }
    INFO ("%s: %.1f ns per stereo sample", what, best);
}
}

TEST_CASE ("reverb: mix law")
{
    checkMixLaw<Reverb> (room (0.4f, 0.3f));
}

TEST_CASE ("reverb: starts afresh after prepare() and reset()")
{
    checkFreshStart<Reverb> (room (0.3f, 0.5f));
}

TEST_CASE ("reverb: stays finite with loud input and wild automation")
{
    checkRobustness<Reverb> ([] (Rng& rng)
    {
        ReverbSettings s;
        s.on = rng.next01() < 0.95f;
        s.predelayMs = 200.0f * rng.next01();
        s.damp = rng.next01();
        s.size = rng.next01();
        s.width = rng.next01();
        s.mix = rng.next01();
        return s;
    });
}

TEST_CASE ("reverb: the result does not depend on the chunk size")
{
    const auto source = noise (0.4, 0.3f);
    Stereo reference = source;
    auto s = room (0.7f, 0.3f);
    s.mix = 0.5f;
    renderFixed<Reverb> (reference, s);
    for (int chunk : { 1, 17, 48, 500 })
    {
        Stereo x = source;
        renderFixed<Reverb> (x, s, kRate, chunk);
        CHECK (x.l == reference.l && x.r == reference.r);
    }

    // Nor does going to sleep: three seconds in one go, with a click at the end that must not get lost
    Stereo click (3.0), tail (0.5);
    click.l[0] = click.l.back() = 1.0f;
    Reverb reverb;
    reverb.prepare (kRate);
    s.size = 0.0f;
    render (reverb, click, [&s] (int) { return s; }, click.size());
    render (reverb, tail, [&s] (int) { return s; });
    const auto fresh = impulseResponse (s, 0.6, kRate, 1.0f, 0.0f);
    double most = 0.0;
    for (size_t i = 0; i < tail.l.size(); ++i) most = std::max (most, (double) std::fabs (tail.l[i] - fresh.l[i + 1]));
    CHECK (analysis::peak (tail.l) > 1.0e-3 && most < 1.0e-6);
}

TEST_CASE ("reverb: speed")
{
    printSpeed<Reverb> ("reverb", room (0.7f, 0.3f));
}

//==============================================================================
namespace
{
struct Echo { int sample; float level; };

/** The isolated peaks of a response to an impulse, in order. */
std::vector<Echo> findEchoes (const std::vector<float>& x, float threshold)
{
    std::vector<Echo> found;
    for (int i = 0; i < (int) x.size(); ++i)
    {
        const float level = std::fabs (x[(size_t) i]);
        if (level < threshold) continue;
        if (! found.empty() && i - found.back().sample < 100)
        {
            if (level > found.back().level) found.back() = { i, level };
        }
        else
            found.push_back ({ i, level });
    }
    return found;
}

Stereo clickThrough (const DelaySettings& s, double seconds, float left = 1.0f, float right = 1.0f, double rate = kRate)
{
    Stereo x (seconds, rate);
    x.l[0] = left;
    x.r[0] = right;
    renderFixed<StereoDelay> (x, s, rate);
    return x;
}
}

TEST_CASE ("delay: echoes arrive exactly on time at every sample rate")
{
    for (double rate : kRates)
        for (float ms : { 1.0f, 12.3f, 250.0f, 375.5f, kMaxDelayMs })
        {
            const auto x = clickThrough (echoes (ms, 0.5f * ms + 0.5f, 0.0f), 0.001 * (double) ms + 0.01, 1.0f, 1.0f, rate);
            const auto l = findEchoes (x.l, 0.1f), r = findEchoes (x.r, 0.1f);
            CHECK (l.size() == 1 && r.size() == 1);
            if (l.empty() || r.empty()) continue;
            CHECK (l[0].sample == (int) (0.001 * (double) ms * rate + 0.01));      // fractions are cut off
            CHECK (r[0].sample == (int) (0.001 * (0.5 * (double) ms + 0.5) * rate + 0.01));
            CHECK_NEAR (l[0].level, 1.0, 0.01);
        }
}

TEST_CASE ("delay: every repeat is softer by the feedback")
{
    Stereo blip (2.2);      // 50 ms of 1 kHz, faded in and out
    for (int i = 0; i < 2400; ++i)
    {
        const double t = 2.0 * analysis::kPi * i / kRate;
        blip.l[(size_t) i] = blip.r[(size_t) i] = (float) ((0.25 - 0.25 * std::cos (20.0 * t)) * std::sin (1000.0 * t));
    }
    auto level = [] (const std::vector<float>& x, int start) { return analysis::toDb (analysis::toneAmplitude (x, (size_t) start, 2400, 1000.0, kRate)); };
    for (float feedback : { 0.25f, 0.5f, 0.8f, 1.0f })
    {
        Stereo x = blip;
        renderFixed<StereoDelay> (x, echoes (200.0f, 300.0f, feedback));
        double echo[6];
        for (int k = 0; k < 6; ++k) echo[k] = level (x.l, 9600 * (k + 1)) - level (blip.l, 0);
        INFO ("feedback %.2f: echoes at %.2f %.2f %.2f %.2f %.2f %.2f dB", (double) feedback, echo[0], echo[1], echo[2], echo[3], echo[4], echo[5]);
        CHECK_NEAR (echo[0], 0.0, 0.05);
        for (int k = 1; k < 6; ++k) CHECK_NEAR (echo[k] - echo[k - 1], analysis::toDb (feedback), 0.05);
    }
}

TEST_CASE ("delay: ping-pong bounces with both times")
{
    // Times in ms from the settings 210 (left) and 340 (right): every second echo adds the other one
    struct Expected { double ms; double level; };
    auto check = [] (const char* name, const std::vector<float>& x, std::vector<Expected> expected)
    {
        const auto found = findEchoes (x, 0.07f);
        std::string text;
        for (const auto& e : found)
        {
            char part[40];
            std::snprintf (part, sizeof (part), "  %.0f ms %.2f", e.sample * 1000.0 / kRate, (double) e.level);
            text += part;
        }
        INFO ("%s:%s", name, text.c_str());
        CHECK (found.size() == expected.size());
        for (size_t i = 0; i < std::min (found.size(), expected.size()); ++i)
        {
            CHECK_NEAR (found[i].sample, expected[i].ms * 0.001 * kRate, 1.0);
            CHECK_NEAR (found[i].level, expected[i].level, 0.02);
        }
    };
    auto s = echoes (210.0f, 340.0f, 0.7f);
    s.pingPong = true;
    const auto hard = clickThrough (s, 1.7);        // half of the left input and the sum of both
    check ("spread 1, left ", hard.l, { { 210, 1.5 }, { 760, 0.735 }, { 1310, 0.36 } });
    check ("spread 1, right", hard.r, { { 550, 1.05 }, { 1100, 0.515 }, { 1650, 0.252 } });

    s.spread = 0.0f;
    const auto wide = clickThrough (s, 1.7);        // half of each input on its own side
    check ("spread 0, left ", wide.l, { { 210, 0.5 }, { 550, 0.35 }, { 760, 0.245 }, { 1100, 0.172 }, { 1310, 0.12 }, { 1650, 0.084 } });
    check ("spread 0, right", wide.r, { { 340, 0.5 }, { 550, 0.35 }, { 890, 0.245 }, { 1100, 0.172 }, { 1440, 0.12 }, { 1650, 0.084 } });

    // Hard ping-pong starts left whichever side the sound comes from; without ping-pong the sides never mix
    s.spread = 1.0f;
    const auto fromRight = clickThrough (s, 0.5, 0.0f, 1.0f);
    check ("right input, spread 1", fromRight.l, { { 210, 0.5 } });
    CHECK (analysis::peak (fromRight.r) == 0.0);
    s.pingPong = false;
    CHECK (analysis::peak (clickThrough (s, 1.0, 1.0f, 0.0f).r) == 0.0);
}

TEST_CASE ("delay: feedback 1 sustains for 30 seconds and never grows")
{
    for (int mode = 0; mode < 3; ++mode)
    {
        // Five seconds of loud chords pile up, then 25 seconds go round by themselves
        auto s = echoes (375.0f, 500.0f, 1.0f);
        s.pingPong = mode == 1;
        s.smear = mode == 2 ? 1.0f : 0.0f;
        Stereo x = lowChord (30.0);
        for (auto* c : { &x.l, &x.r })
        {
            for (auto& v : *c) v *= 1.4f;       // 0 dBFS
            std::fill (c->begin() + 240000, c->end(), 0.0f);
        }
        renderFixed<StereoDelay> (x, s);
        CHECK (analysis::allFinite (x.l) && analysis::allFinite (x.r));
        double level[5];
        const double peak = std::max (analysis::peak (x.l), analysis::peak (x.r));
        for (int k = 0; k < 5; ++k) level[k] = analysis::toDb (std::hypot (analysis::rms (x.l, (size_t) (264000 + 240000 * k), 230000), analysis::rms (x.r, (size_t) (264000 + 240000 * k), 230000)));
        INFO ("%-9s: peak %.2f; level from second 5 on, every 5 s: %.1f %.1f %.1f %.1f %.1f dB", mode == 0 ? "normal" : mode == 1 ? "ping-pong" : "smeared", peak, level[0], level[1], level[2], level[3], level[4]);
        CHECK_LT (peak, 5.0);
        for (int k = 1; k < 5; ++k) CHECK_LT (level[k], level[k - 1] + 0.05);
        CHECK_GT (level[4], level[0] - (mode == 2 ? 30.0 : 12.0));      // smeared repeats lose more
    }
}

TEST_CASE ("delay: every repeat gets thinner and darker")
{
    auto s = echoes (100.0f, 100.0f, 1.0f);
    const auto open = clickThrough (s, 0.55);
    s.lowCutHz = 300.0f;
    s.highCutHz = 3000.0f;
    const auto narrow = clickThrough (s, 0.55);
    for (int k = 1; k <= 5; ++k)
    {
        // A click of 1 in the middle of the window of toneAmplitude() reads 4 / length
        auto level = [k] (const Stereo& x, double hz) { return analysis::toDb (1024.0 * analysis::toneAmplitude (x.l, (size_t) (4800 * k - 2048), 4096, hz, kRate)); };
        INFO ("echo %d: %6.1f dB at 100 Hz, %5.1f dB at 1 kHz, %6.1f dB at 10 kHz; filters open: %5.2f, %5.2f, %5.2f dB", k,
              level (narrow, 100.0), level (narrow, 1000.0), level (narrow, 10000.0), level (open, 100.0), level (open, 1000.0), level (open, 10000.0));
        CHECK_NEAR (level (narrow, 100.0), -10.0 * k, 0.6 * k);     // first order: 1 / sqrt (1 + (300 / 100)^2)
        CHECK_NEAR (level (narrow, 10000.0), -10.2 * k, 0.3 * k);   // one pole at exp (-2 pi 3 / 48)
        CHECK_NEAR (level (open, 10000.0), 0.0, 0.03 * k);
        CHECK_NEAR (level (open, 100.0), -0.17 * k, 0.05 * k);      // the 20 Hz low cut
    }
}

TEST_CASE ("delay: smear sends a share of every repeat through two all-passes")
{
    // The same in plain code: x -> (1 - m) x + 0.36 m F (G (x)) with F, G = (1.5 z^-D - 1) / (1 - 0.5 z^-D)
    const double ms[2][2] { { 4.444, 8.481 }, { 4.989, 7.937 } };
    auto smeared = [&] (std::vector<double> x, size_t side, double amount)
    {
        std::vector<double> y = x;
        for (double time : ms[side])
        {
            const auto delay = (size_t) std::lround (0.001 * time * kRate);
            std::vector<double> state (x.size());
            for (size_t i = 0; i < x.size(); ++i)
            {
                const double old = i >= delay ? state[i - delay] : 0.0, in = y[i];
                state[i] = in + 0.5 * old;
                y[i] = old - in;
            }
        }
        for (size_t i = 0; i < x.size(); ++i) y[i] = (1.0 - amount) * x[i] + 0.36 * amount * y[i];
        return y;
    };
    for (float amount : { 0.35f, 1.0f })
    {
        auto s = echoes (200.0f, 250.0f, 0.8f);
        s.lowCutHz = 1.0f;
        s.smear = amount;
        const auto x = clickThrough (s, 0.95);
        for (size_t side : { 0, 1 })
        {
            const auto& out = side == 0 ? x.l : x.r;
            const size_t delay = side == 0 ? 9600 : 12000;
            std::vector<double> echo (delay, 0.0);
            echo[0] = 1.0;
            double wrong = 0.0;
            for (size_t k = 1; k <= 3; ++k)
            {
                echo = smeared (echo, side, (double) amount);
                for (size_t i = 0; i < std::min (delay, out.size() - k * delay); ++i) wrong = std::max (wrong, std::fabs (out[k * delay + i] - echo[i]));
                for (auto& v : echo) v *= 0.8;
            }
            INFO ("smear %.2f, %s: three echoes agree within %.4f", (double) amount, side == 0 ? "left " : "right", wrong);
            CHECK_LT (wrong, 0.003);        // the low cut is not quite off
        }
    }
}

TEST_CASE ("delay: smear blurs every repeat a little more and never makes it louder")
{
    struct Shape { double centreMs, widthMs, energy; };
    auto shapeOf = [] (const std::vector<float>& x, int beat)
    {
        double energy = 0.0, first = 0.0, second = 0.0;
        for (int i = beat - 2000; i < beat + 16000; ++i)
        {
            const double e = (double) x[(size_t) i] * x[(size_t) i], ms = (i - beat) * 1000.0 / kRate;
            energy += e;
            first += e * ms;
            second += e * ms * ms;
        }
        const double centre = first / energy;
        return Shape { centre, std::sqrt (std::max (0.0, second / energy - centre * centre)), energy };
    };
    for (float smear : { 0.0f, 0.3f, 1.0f })
    {
        auto s = echoes (400.0f, 400.0f, 1.0f);
        s.smear = smear;
        Stereo x (3.6);
        x.l[0] = x.r[0] = 1.0f;
        x.l = filtered (x.l, { { false, 4000.0, 0.7, kRate } });
        Shape before { 0.0, 0.0, 0.0 };
        for (float v : x.l) before.energy += (double) v * v;
        const double original = before.energy;
        renderFixed<StereoDelay> (x, s);
        for (int k : { 1, 2, 4, 8 })
        {
            const auto shape = shapeOf (x.l, 19200 * k);
            INFO ("smear %.1f, echo %d: centre %+5.1f ms, width %5.1f ms, energy %+.2f dB", (double) smear, k, shape.centreMs, shape.widthMs, 10.0 * std::log10 (shape.energy / original));
            CHECK_LT (shape.energy, 1.001 * before.energy);
            if (smear > 0.0f) CHECK_GT (shape.widthMs, 1.05 * before.widthMs);
            else              CHECK_LT (shape.widthMs, 1.0);
            CHECK_NEAR (shape.centreMs, 0.0, smear > 0.0f ? 11.0 * k : 1.0);
            before = shape;
        }
    }
}

TEST_CASE ("delay: mix law")
{
    checkMixLaw<StereoDelay> (echoes (90.0f, 130.0f, 0.5f));
}

TEST_CASE ("delay: starts afresh after prepare() and reset()")
{
    auto s = echoes (90.0f, 130.0f, 0.5f);
    s.smear = 0.8f;
    s.highCutHz = 5000.0f;
    checkFreshStart<StereoDelay> (s);
}

TEST_CASE ("delay: width 0 is mono")
{
    auto s = echoes (100.0f, 160.0f, 0.5f);
    s.pingPong = true;
    s.width = 0.0f;
    const auto x = clickThrough (s, 1.0);
    CHECK (x.l == x.r);
    CHECK_NEAR (analysis::peak (x.l), 0.75, 0.01);
}

TEST_CASE ("delay: switching on and off")
{
    auto s = echoes (120.0f, 170.0f, 0.6f);
    s.mix = 0.8f;
    checkSwitching<StereoDelay> (s);
    s.smear = 0.7f;
    checkSwitching<StereoDelay> (s);
}

TEST_CASE ("reverb and delay: sleep behind filters that never get to zero")
{
    checkSleep<Reverb> (room (0.25f, 0.3f), 20.0);
    checkSleep<StereoDelay> (echoes (100.0f, 150.0f, 0.3f), 44.0);
}

TEST_CASE ("delay: no clicks when a parameter jumps")
{
    const auto base = echoes (150.0f, 210.0f, 0.5f);
    auto other = echoes (380.0f, 95.0f, 0.5f);
    checkJumps<StereoDelay> ("times", base, other);
    other = echoes (152.0f, 209.0f, 0.5f);
    checkJumps<StereoDelay> ("times by a little (glide)", base, other);
    other = echoes (5.0f, 14.0f, 0.5f);
    checkJumps<StereoDelay> ("times down to 5 ms", base, other);
    auto smeared = base;
    smeared.smear = 1.0f;
    checkJumps<StereoDelay> ("smear 0 <-> 1", base, smeared);
    other.smear = 1.0f;
    checkJumps<StereoDelay> ("smeared, down to 5 ms", smeared, other);
    other = base;
    other.feedback = 0.0f;
    checkJumps<StereoDelay> ("feedback 0.5 <-> 0", base, other);
    other = base;
    other.pingPong = true;
    checkJumps<StereoDelay> ("ping-pong on and off", base, other);
    auto centred = other;
    centred.spread = 0.0f;
    checkJumps<StereoDelay> ("spread 1 <-> 0", other, centred);
    other = base;
    other.lowCutHz = 4000.0f;
    checkJumps<StereoDelay> ("low cut 20 Hz <-> 4 kHz", base, other);
    other = base;
    other.highCutHz = 200.0f;
    checkJumps<StereoDelay> ("high cut open <-> 200 Hz", base, other);
    other = base;
    other.width = 0.0f;
    checkJumps<StereoDelay> ("width 1 <-> 0", base, other);
    other = base;
    other.mix = 0.0f;
    checkJumps<StereoDelay> ("mix 1 <-> 0", base, other);
}

TEST_CASE ("delay: follows the tempo in tune and without clicks, and ends exactly on time")
{
    for (double finalBpm : { 123.0, 140.0 })
    {
        // Quarter notes from 120 bpm to the final tempo in two seconds under a 1 kHz tone; then a click
        const int toneEnd = 144000, click = 168000;
        Stereo x (4.1);
        for (int i = 0; i < toneEnd; ++i)
            x.l[(size_t) i] = x.r[(size_t) i] = (float) (0.5 * std::min ({ 1.0, i / 2400.0, (toneEnd - i) / 2400.0 }) * std::sin (2.0 * analysis::kPi * 1000.0 * i / kRate));
        x.l[(size_t) click] = x.r[(size_t) click] = 1.0f;
        StereoDelay delay;
        delay.prepare (kRate);
        render (delay, x, [finalBpm] (int n)
        {
            const double bpm = 120.0 + (finalBpm - 120.0) * std::clamp ((n / kRate - 0.7) / 2.0, 0.0, 1.0);
            return echoes ((float) (60000.0 / bpm), (float) (60000.0 / bpm), 0.0f);
        });

        // Amplitude of the echo and its phase from one 10 ms window to the next
        double sharpest = 0.0, lowest = 10.0, previous = 0.0;
        for (int start = 31200; start + 960 < toneEnd; start += 480)
        {
            std::complex<double> sum = 0.0;
            for (int i = 0; i < 960; ++i)
                sum += (1.0 - std::cos (2.0 * analysis::kPi * i / 960.0)) * x.l[(size_t) (start + i)] * std::polar (1.0, -2.0 * analysis::kPi * 1000.0 * i / kRate);
            const double turn = std::remainder (std::arg (sum) - previous, 2.0 * analysis::kPi) / (2.0 * analysis::kPi * 0.01);
            if (start > 31200) sharpest = std::max (sharpest, 1200.0 * std::log2 (1.0 + std::fabs (turn) / 1000.0));
            previous = std::arg (sum);
            lowest = std::min (lowest, std::abs (sum) / 480.0 / 0.5);
        }
        std::vector<float> tone (x.l.begin(), x.l.begin() + click);
        const auto echo = findEchoes (std::vector<float> (x.l.begin() + click, x.l.end()), 0.3f);
        INFO ("120 -> %.0f bpm: at most %.1f cents out of tune, level not below %.1f dB, above 8 kHz %.0f dBFS", finalBpm, sharpest, analysis::toDb (lowest), clickDb (tone, 0.6));
        CHECK_LT (clickDb (tone, 0.6), -60.0);
        CHECK (echo.size() == 1 && echo[0].sample == (int) (60.0 / finalBpm * kRate));
        if (finalBpm < 130.0)       // slow enough to glide all the way
        {
            CHECK_LT (sharpest, 17.5);
            CHECK_GT (analysis::toDb (lowest), -0.5);
        }
    }
}

TEST_CASE ("delay: an offset at the input does not pile up")
{
    Stereo x (3.0);
    for (auto* c : { &x.l, &x.r }) std::fill (c->begin(), c->end(), 0.5f);
    renderFixed<StereoDelay> (x, echoes (50.0f, 100.0f, 1.0f));
    for (const auto* c : { &x.l, &x.r })
    {
        double sum = 0.0;       // over whole rounds: the edge at the beginning goes on circulating
        for (size_t i = 96000; i < 144000; ++i) sum += (*c)[i];
        CHECK_NEAR (sum / 48000.0, 0.0, 1.0e-3);
    }
}

TEST_CASE ("delay: stays finite with loud input and wild automation")
{
    checkRobustness<StereoDelay> ([] (Rng& rng)
    {
        DelaySettings s;
        s.on = rng.next01() < 0.95f;
        s.timeLeftMs = rng.next01() < 0.5f ? kMaxDelayMs * rng.next01() : 50.0f * rng.next01();
        s.timeRightMs = rng.next01() < 0.5f ? kMaxDelayMs * rng.next01() : 50.0f * rng.next01();
        s.feedback = rng.next01() < 0.3f ? 1.0f : rng.next01();
        s.pingPong = rng.next01() < 0.5f;
        s.spread = rng.next01();
        s.width = rng.next01();
        s.lowCutHz = 2.0f * std::pow (10000.0f, rng.next01());
        s.highCutHz = 80.0f * std::pow (352.0f, rng.next01());
        s.smear = rng.next01();
        s.mix = rng.next01();
        return s;
    });
}

TEST_CASE ("delay: the result does not depend on the chunk size")
{
    const auto source = noise (0.6, 0.3f);
    auto s = echoes (90.0f, 131.0f, 0.7f);
    s.mix = 0.5f;
    for (float smear : { 0.0f, 0.8f })
    {
        s.smear = smear;
        Stereo reference = source;
        renderFixed<StereoDelay> (reference, s);
        for (int chunk : { 1, 17, 48, 500 })
        {
            Stereo x = source;
            renderFixed<StereoDelay> (x, s, kRate, chunk);
            double most = 0.0;
            for (size_t i = 0; i < x.l.size(); ++i) most = std::max (most, (double) std::max (std::fabs (x.l[i] - reference.l[i]), std::fabs (x.r[i] - reference.r[i])));
            CHECK_LT (most, smear > 0.0f ? 1.0e-3 : 1.0e-6);
        }
    }
}

TEST_CASE ("delay: speed")
{
    auto s = echoes (375.0f, 500.0f, 0.6f);
    s.mix = 0.3f;
    printSpeed<StereoDelay> ("delay", s);
    s.smear = 0.5f;
    printSpeed<StereoDelay> ("delay with smear", s);
}
