// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt

#include "support/Analysis.h"
#include "support/MiniTest.h"
#include "engine/Oscillator.h"
#include "engine/Wavetables.h"

#include <array>
#include <chrono>
#include <functional>
#include <set>
#include <string>
#include <thread>
#include <tuple>

using namespace miguelo;

namespace
{
using Signal = std::vector<float>;
struct Stereo { Signal l, r; };

constexpr double kRate = 88200.0, kMaxPartial = 22000.0;
constexpr double kSawRms = 0.57735026919;
constexpr double kNoiseRms = 3.2 * kSawRms;
/** How loud each of n voices is, compared with a single one. */
constexpr double voiceLevel (int voices) { return 0.2 + 0.8 / voices; }
constexpr const char* kWaveNames[] { "saw", "pulse", "half pulse", "quarter pulse", "triangle", "sine", "trisaw", "noise", "banana" };

struct Setup
{
    OscBlock block;
    double rate = kRate, maxPartial = kMaxPartial;
    int blockSize = 32;
    bool retrigger = true;
    float startPhase = 0.0f;
    std::function<void (OscBlock&, int position)> automate = nullptr; // called before every block
};

Setup setupFor (Wave wave, double freqHz, int voices = 1)
{
    Setup s;
    s.block.wave = wave;
    s.block.freqHz = (float) freqHz;
    s.block.voices = voices;
    return s;
}

/** Plays one note from its start. */
Stereo render (const Setup& s, size_t length, uint32_t seed = 0x5EED1234u)
{
    UnisonOscillator::initialiseTables();
    UnisonOscillator osc;
    Rng rng;
    rng.seed (seed);
    osc.start (s.retrigger, s.startPhase, rng);
    Stereo out { Signal (length), Signal (length) };
    OscBlock block = s.block;
    for (size_t i = 0; i < length; i += (size_t) s.blockSize)
    {
        if (s.automate) s.automate (block, (int) i);
        osc.process (block, &out.l[i], &out.r[i], (int) std::min ((size_t) s.blockSize, length - i), s.rate, s.maxPartial);
    }
    return out;
}

/** Complex amplitudes of the partials of a signal that repeats exactly: bin k of the result is the
    partial at k * rate / size, as c in Re (c e^(i w t)). */
std::vector<std::complex<double>> partials (const Signal& x, size_t start, size_t size)
{
    std::vector<std::complex<double>> z (size);
    for (size_t i = 0; i < size; ++i) z[i] = 2.0 / (double) size * x[start + i];
    analysis::fft (z);
    z.resize (size / 2);
    return z;
}

/** Harmonic h (from 1) of the ideal waveforms, in the same form. */
std::complex<double> idealHarmonic (Wave wave, int h)
{
    // The integral of the drawn shape: a sum over the samples of one very finely divided period
    constexpr int kPoints = 1 << 16;
    auto shape = [wave] (double x) // x = 0..1
    {
        switch (wave)
        {
            case Wave::Saw:          return x < 0.5 ? 2.0 * x : 2.0 * x - 2.0;
            case Wave::Pulse:        return x < 0.5 ? -1.0 : 1.0;
            case Wave::HalfPulse:    return x < 0.25 ? -1.0 : 1.0;
            case Wave::QuarterPulse: return x < 0.125 ? -1.0 : 1.0;
            case Wave::Triangle:     return x < 0.25 ? 4.0 * x : x < 0.75 ? 2.0 - 4.0 * x : 4.0 * x - 4.0;
            case Wave::Sine:         return std::sin (2.0 * analysis::kPi * x);
            case Wave::TriSaw:       return x < 0.5 ? 1.0 - 2.0 * x : 2.0 * x - 2.0;
            case Wave::Noise:
            case Wave::Banana:
            case Wave::Count:        break;
        }
        return 0.0;
    };
    std::complex<double> sum;
    for (int i = 0; i < kPoints; ++i)
        sum += shape ((i + 0.5) / kPoints) * std::polar (2.0 / kPoints, -2.0 * analysis::kPi * h * (i + 0.5) / kPoints);
    return sum;
}

struct Purity { double fundamental, spur, spurHz, beyond; }; // dB; spur and beyond relative to the fundamental

/** Strongest component that is no harmonic, and strongest one of any kind above the highest partial. */
Purity purityOf (const Signal& x, size_t start, size_t size, double freq, double rate, double maxPartial)
{
    const auto db = analysis::spectrumDb (x, start, size);
    const double bin = rate / (double) size;
    Purity p { -300.0, -300.0, 0.0, -300.0 };
    for (size_t i = 8; i < db.size(); ++i)
    {
        const double f = (double) i * bin, h = std::round (f / freq);
        const bool isHarmonic = h >= 1.0 && std::fabs (f - h * freq) < 8.5 * bin; // width of a line in the spectrum
        if (h == 1.0 && isHarmonic) p.fundamental = std::max (p.fundamental, db[i]);
        if (! isHarmonic && db[i] > p.spur) { p.spur = db[i]; p.spurHz = f; }
        if (f > maxPartial + 9.0 * bin) p.beyond = std::max (p.beyond, db[i]);
    }
    p.spur -= p.fundamental;
    p.beyond -= p.fundamental;
    return p;
}

/** Samples from..to of what a signal contains above (or below) a frequency: a windowed sinc, 100 dB down
    about 2.5 kHz from the cutoff at 88.2 kHz. */
enum class Band { above, below };
Signal filtered (const Signal& x, Band band, double cutoff, size_t from, size_t to)
{
    constexpr int kReach = 128;
    double kernel[2 * kReach + 1], sum = 0.0;
    for (int k = -kReach; k <= kReach; ++k)
    {
        const double t = 2.0 * analysis::kPi * cutoff / kRate * k, w = analysis::kPi * k / (kReach + 1);
        kernel[k + kReach] = (k == 0 ? 1.0 : std::sin (t) / t) * (0.35875 + 0.48829 * std::cos (w) + 0.14128 * std::cos (2.0 * w) + 0.01168 * std::cos (3.0 * w));
        sum += kernel[k + kReach];
    }
    Signal y;
    for (size_t i = std::max (from, (size_t) kReach); i < std::min (to, x.size() - kReach); ++i)
    {
        double low = 0.0;
        for (int k = 0; k <= 2 * kReach; ++k) low += kernel[k] * x[i + (size_t) k - kReach];
        y.push_back ((float) (band == Band::below ? low / sum : x[i] - low / sum));
    }
    return y;
}

Signal difference (const Signal& a, const Signal& b)
{
    Signal d (a.size());
    for (size_t i = 0; i < d.size(); ++i) d[i] = a[i] - b[i];
    return d;
}

double correlation (const Signal& a, const Signal& b)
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
} // namespace

//==============================================================================
TEST_CASE ("Oscillator: the tables can be requested from several threads at once")
{
    std::vector<std::thread> threads;
    std::array<Stereo, 4> results;
    for (auto& r : results) threads.emplace_back ([&r] { r = render (setupFor (Wave::Banana, 220.0, 3), 1000); });
    for (auto& t : threads) t.join();
    for (auto& r : results) CHECK (r.l == results[0].l && analysis::rms (r.l) > 0.1);

    const auto start = std::chrono::steady_clock::now();
    const WaveBank bank;
    const double ms = std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - start).count();
    std::set<const float*> tables;
    size_t bytes = 0;
    for (int w = 0; w < (int) Wave::Count; ++w)
        for (int h = 0; h <= WaveBank::kMaxHarmonics + 1 && (Wave) w != Wave::Noise; ++h)
        {
            const Wavetable& t = bank.table ((Wave) w, bank.levelFor ((float) h));
            if (t.nodes != nullptr && tables.insert (t.nodes).second) bytes += ((size_t) 1 << (32 - t.shift)) * 4 * sizeof (float);
        }
    INFO ("%d tables, %.1f MB, built in %.0f ms", (int) tables.size(), (double) bytes / 1048576.0, ms);
    CHECK_LT (bytes, 20u << 20);
}

TEST_CASE ("Oscillator: the saw is free of aliasing from A0 to C8 and beyond")
{
    INFO ("     Hz   max partial   worst spur         at   above max partial");
    for (double maxPartial : { 20000.0, 22000.0 })
        for (double freq : { 27.5, 55.0, 110.0, 220.0, 440.0, 880.0, 1234.56, 1760.0, 2637.02, 3520.0, 3951.07, 4186.01, 7902.13 })
        {
            Setup s = setupFor (Wave::Saw, freq);
            s.maxPartial = maxPartial;
            const size_t size = freq < 100.0 ? 1 << 17 : 1 << 16;
            const auto p = purityOf (render (s, size).l, 0, size, s.block.freqHz, kRate, maxPartial);
            INFO ("%7.2f   %8.0f Hz   %6.1f dB   %6.0f Hz   %6.1f dB", freq, maxPartial, p.spur, p.spurHz, p.beyond);
            CHECK_LT (p.spur, -110.0);
            CHECK_LT (p.beyond, -110.0);
        }
}

TEST_CASE ("Oscillator: no wave aliases")
{
    for (int w = 0; w < (int) Wave::Count; ++w)
    {
        if ((Wave) w == Wave::Noise) continue;
        Purity p[3];
        const double freqs[] { 110.0, 1234.56, 3951.07 };
        for (int i = 0; i < 3; ++i)
            p[i] = purityOf (render (setupFor ((Wave) w, freqs[i]), 1 << 16).l, 0, 1 << 16, (float) freqs[i], kRate, kMaxPartial);
        INFO ("%-13s  spurs at 110 / 1235 / 3951 Hz: %.1f / %.1f / %.1f dB", kWaveNames[w], p[0].spur, p[1].spur, p[2].spur);
        for (const auto& q : p)
        {
            CHECK_LT (q.spur, -105.0);
            CHECK_LT (q.beyond, -105.0);
        }
    }
}

TEST_CASE ("Oscillator: harmonics, phase, level and DC of every wave")
{
    constexpr size_t kSize = 1 << 16;
    constexpr int kPeriods = 82; // a pitch of 110.36 Hz that fits the transform exactly
    for (int w = 0; w < (int) Wave::Count; ++w)
    {
        const auto wave = (Wave) w;
        if (wave == Wave::Noise) continue;
        const Signal x = render (setupFor (wave, kRate * kPeriods / kSize), kSize).l;
        const auto c = partials (x, 0, kSize);
        const double rms = analysis::rms (x), dc = std::abs (c[0]) / 2.0;
        double worst = 0.0;
        if (wave != Wave::Banana)
            for (int h = 1; h * kRate * kPeriods / kSize < 0.75 * kMaxPartial; ++h)
            {
                const auto ideal = idealHarmonic (wave, h), actual = c[(size_t) (h * kPeriods)];
                if (std::abs (ideal) < 1.0e-9) CHECK_LT (std::abs (actual), 1.0e-6);
                else worst = std::max (worst, std::abs (actual - ideal) / std::abs (ideal));
            }
        const double angle = std::arg (c[(size_t) kPeriods] / std::complex<double> (0.0, -1.0)) * 180.0 / analysis::kPi;
        INFO ("%-13s  rms %.4f  peak %.3f  DC %.1e  worst harmonic error %.4f dB  fundamental %.0f degrees from the saw's",
              kWaveNames[w], rms, analysis::peak (x), dc, analysis::toDb (1.0 + worst), angle);
        CHECK_LT (analysis::toDb (1.0 + worst), 0.02); // includes the phase
        CHECK_LT (dc, 1.0e-6);
        // The pulses lose their DC, so the narrow ones stand higher
        const double duty = wave == Wave::Pulse ? 0.5 : wave == Wave::HalfPulse ? 0.25 : wave == Wave::QuarterPulse ? 0.125 : 0.0;
        CHECK_NEAR (rms, duty > 0.0 ? 2.0 * std::sqrt (duty * (1.0 - duty)) : wave == Wave::Sine ? std::sqrt (0.5) : kSawRms, 0.002);
        if (duty > 0.0) CHECK_GT (std::fabs (angle), 110.0); // the pulses stand on their heads
        else            CHECK_LT (std::fabs (angle), 70.0);
        const bool hasSteps = duty > 0.0 || wave == Wave::Saw || wave == Wave::TriSaw;
        CHECK_LT (analysis::peak (x), (duty > 0.0 ? 2.0 - 2.0 * duty : 1.0) + (hasSteps ? 0.2 : 1.0e-4)); // band-limited steps overshoot by 9 % of their height
    }
}

TEST_CASE ("Oscillator: works the same at every internal rate")
{
    for (double rate : { 44100.0, 48000.0, 88200.0, 96000.0, 176400.0, 192000.0, 352800.0 })
    {
        Setup s = setupFor (Wave::Saw, 1234.56);
        s.rate = rate;
        s.blockSize = std::max (16, (int) (rate / 44100.0) * 8);
        const Signal x = render (s, 1 << 16).l;
        const auto p = purityOf (x, 0, 1 << 16, s.block.freqHz, rate, kMaxPartial);
        double worst = 0.0;
        for (int h = 1; h * 1234.56 < 0.75 * kMaxPartial; ++h)
            worst = std::max (worst, std::fabs (analysis::toDb (analysis::toneAmplitude (x, 0, 1 << 16, h * (double) s.block.freqHz, rate) / std::abs (idealHarmonic (Wave::Saw, h)))));
        INFO ("%6.0f Hz: worst spur %.1f dB, above the highest partial %.1f dB, harmonics within %.3f dB", rate, p.spur, p.beyond, worst);
        CHECK_LT (p.spur, -105.0);
        CHECK_LT (p.beyond, -105.0);
        CHECK_LT (worst, 0.02);
    }
}

TEST_CASE ("Oscillator: two opposite saws make a clean pulse of any width")
{
    // The second slot moves its phase by several cycles, back and forth, and ends a quarter behind the first
    constexpr size_t kSize = 1 << 15, kStart = 1 << 15;
    const double freq = kRate * 41 / kSize;
    Setup second = setupFor (Wave::Saw, freq);
    second.block.gain = -1.0f;
    second.automate = [] (OscBlock& b, int i) { b.phaseMod = -0.25f + 3.5f * std::max (0.0f, std::sin ((float) i * 0.0003f)) * (i < (1 << 14) ? 1.0f : 0.0f); };
    const Signal a = render (setupFor (Wave::Saw, freq), kStart + kSize).l, b = render (second, kStart + kSize).l;
    Signal sum (a.size());
    for (size_t i = 0; i < sum.size(); ++i) sum[i] = a[i] + b[i];
    const auto c = partials (sum, kStart, kSize);
    double worst = 0.0, cancelled = 0.0;
    for (int h = 1; h * freq < 0.75 * kMaxPartial; ++h)
    {
        const double ideal = std::abs (idealHarmonic (Wave::Saw, h)) * 2.0 * std::fabs (std::sin (analysis::kPi * h * 0.25));
        const double actual = std::abs (c[(size_t) h * 41]);
        if (h % 4 == 0) cancelled = std::max (cancelled, actual);
        else worst = std::max (worst, std::fabs (analysis::toDb (actual / ideal)));
    }
    INFO ("25 %% pulse: harmonics within %.4f dB, every 4th cancelled to %.0f dB", worst, analysis::toDb (cancelled));
    CHECK_LT (worst, 0.02);
    CHECK_LT (analysis::toDb (cancelled), -90.0);
}

TEST_CASE ("Oscillator: a pulse can have any width")
{
    constexpr size_t kSize = 1 << 16;
    constexpr int kPeriods = 82;
    struct Case { Wave wave; float width; double low; };
    for (const auto& [wave, width, low] : { Case { Wave::Pulse, -1.0f, 0.01 }, Case { Wave::Pulse, -0.7f, 0.15 }, Case { Wave::Pulse, 0.5f, 0.75 }, Case { Wave::Pulse, 1.0f, 0.99 },
                                            Case { Wave::HalfPulse, -0.5f, 0.125 }, Case { Wave::HalfPulse, 1.0f, 0.5 }, Case { Wave::QuarterPulse, -1.0f, 0.01 }, Case { Wave::QuarterPulse, 1.0f, 0.25 } })
    {
        Setup s = setupFor (wave, kRate * kPeriods / kSize);
        s.block.width = width;
        const auto c = partials (render (s, kSize).l, 0, kSize);
        double worst = 0.0; // in terms of the two saws it is made of
        for (int h = 1; h * s.block.freqHz < 0.75 * kMaxPartial; ++h)
        {
            const auto ideal = std::complex<double> (0.0, 1.0) * (1.0 - std::polar (1.0, -2.0 * analysis::kPi * h * low)); // for low first, then high
            worst = std::max (worst, std::abs (c[(size_t) (h * kPeriods)] * (0.5 * analysis::kPi * h) - ideal));
        }
        double spur = -300.0;
        for (const double freq : { 110.0, 1234.56, 3951.07 })
        {
            s.block.freqHz = (float) freq;
            const auto p = purityOf (render (s, kSize).l, 0, kSize, s.block.freqHz, kRate, kMaxPartial);
            spur = std::max ({ spur, p.spur + p.fundamental, p.beyond + p.fundamental });
        }
        INFO ("%-13s  width %+3.0f %%: harmonics within %.5f, strongest spur %.1f dB, DC %.1e", kWaveNames[(int) wave], 100.0 * width, worst, spur, 0.5 * std::abs (c[0]));
        CHECK_LT (worst, 2.0e-3);
        CHECK_LT (spur, -105.0);
        CHECK_LT (0.5 * std::abs (c[0]), 1.0e-5);
    }

    // It stays in step with the ones in the tables, which play as long as nobody touches the width
    for (const Wave wave : { Wave::Pulse, Wave::HalfPulse, Wave::QuarterPulse })
        for (const double freq : { 2.0, 10.7, 55.0, 440.0, 3951.07, 12000.0 })
        {
            Setup s = setupFor (wave, freq, 5);
            s.block.detune = 0.4f;
            s.block.stereo = 0.8f;
            s.block.phaseMod = 0.3f;
            const Stereo stored = render (s, 20000);
            s.block.width = 2.0e-7f;
            const Stereo x = render (s, 20000);
            CHECK (x.l != stored.l);
            const double shift = 2.0e-7 * kRate / freq; // of the edges, in samples
            CHECK_LT (std::max (analysis::peak (difference (x.l, stored.l)), analysis::peak (difference (x.r, stored.r))), 2.0e-5 + shift);
        }
}

TEST_CASE ("Oscillator: the edges of a pulse move like saws with phase modulation")
{
    constexpr size_t kLength = 26400;
    struct Motion { const char* name; std::function<float (int)> width; };
    const Motion motions[] {
        { "a slow LFO", [] (int i) { return 1.2f * (float) std::sin (2.0 * analysis::kPi * 4.0 * i / kRate); } },
        { "a fast LFO", [] (int i) { return (float) std::sin (2.0 * analysis::kPi * 250.0 * i / kRate); } },
        { "jumps", [] (int i) { return (float) (i / 800 * 7 % 11) / 5.0f - 1.0f; } },
        { "out of the tables and back", [] (int i) { return i < 6400 || i >= 16000 ? 0.0f : 0.8f * (float) std::sin (analysis::kPi * (i - 6400) / 9600.0); } } };
    for (const auto& motion : motions)
    {
        double worst = 0.0;
        for (const auto& [wave, stored] : { std::pair (Wave::Pulse, 0.5f), std::pair (Wave::HalfPulse, 0.25f), std::pair (Wave::QuarterPulse, 0.125f) })
            for (const double freq : { 5.0, 55.0, 440.0, 3520.0 })
            {
                Setup pulse = setupFor (wave, freq, 2), falling = setupFor (Wave::Saw, freq, 2), rising = falling;
                pulse.block.detune = falling.block.detune = rising.block.detune = 0.5f;
                falling.startPhase = rising.startPhase = 0.5f;
                rising.block.gain = -1.0f;
                pulse.automate = [&] (OscBlock& b, int i) { b.width = motion.width (i); };
                rising.automate = [&, part = stored] (OscBlock& b, int i) { b.phaseMod = -std::clamp (part * (1.0f + motion.width (i)), 0.01f, 0.99f); };
                const Signal x = render (pulse, kLength).l, a = render (falling, kLength).l, b = render (rising, kLength).l;
                CHECK (analysis::rms (x) > 0.1);
                for (size_t i = 0; i < kLength; ++i) worst = std::max (worst, std::fabs ((double) x[i] - a[i] - b[i]));
            }
        INFO ("%-27s largest difference %.1e", motion.name, worst);
        CHECK_LT (worst, 1.0e-5);
    }

    // Back at 0 it is the one in the tables again
    Setup s = setupFor (Wave::HalfPulse, 317.0, 3);
    const Signal stored = render (s, 8192).l;
    s.automate = [] (OscBlock& b, int i) { b.width = i > 1000 && i < 4000 ? 0.6f : 0.0f; };
    const Signal x = render (s, 8192).l;
    CHECK (std::equal (x.begin(), x.begin() + 992, stored.begin()) && ! std::equal (x.begin() + 1024, x.begin() + 4000, stored.begin() + 1024));
    CHECK (std::equal (x.begin() + 4096, x.end(), stored.begin() + 4096));
}

TEST_CASE ("Oscillator: a fast sweep over six octaves is as clean as a sum of sines")
{
    // 55 Hz to 3520 Hz and back within 300 ms, through 48 tables each way
    constexpr int kLength = 26400, kBlock = 32;
    auto freqAt = [] (int i) { return (float) (55.0 * std::exp2 (6.0 * (0.5 - 0.5 * std::cos (2.0 * analysis::kPi * i / kLength)))); };
    Setup s = setupFor (Wave::Saw, 55.0);
    s.automate = [&] (OscBlock& b, int i) { b.freqHz = freqAt (i); };
    const Signal x = render (s, kLength).l;

    Signal ideal ((size_t) kLength);
    double phase = 0.0, from = freqAt (0) / kRate;
    for (int i = 0; i < kLength; ++i)
    {
        const double to = freqAt (i / kBlock * kBlock) / kRate;
        const double speed = from + (to - from) * (i % kBlock + 1) / kBlock;
        for (int h = 1; h * speed * kRate < 16000.0; ++h)
        {
            const double fadeOut = std::clamp ((h * speed * kRate - 10000.0) / 6000.0, 0.0, 1.0);
            ideal[(size_t) i] += (h % 2 == 0 ? -1.0f : 1.0f) * (float) ((0.5 + 0.5 * std::cos (analysis::kPi * fadeOut)) * 2.0 / (analysis::kPi * h) * std::sin (2.0 * analysis::kPi * h * phase));
        }
        phase += speed;
        if (i % kBlock == kBlock - 1) from = to;
    }
    // The sum has no partials above 16 kHz, so only what is well below counts as an error
    const double error = analysis::peak (filtered (difference (x, ideal), Band::below, 8000.0, 500, kLength));
    INFO ("largest difference below 8 kHz: %.1f dB", analysis::toDb (error));
    CHECK_LT (analysis::toDb (error), -60.0);
}

TEST_CASE ("Oscillator: changes of wave and voice count do not click")
{
    // What is heard above 5 kHz from just before the change until the fade is over
    constexpr size_t kChange = 2048;
    auto brightestMoment = [&] (Setup s, Wave wave, int voices)
    {
        s.block.detune = 0.3f;
        s.retrigger = false;
        s.automate = [=] (OscBlock& b, int i) { if ((size_t) i >= kChange) { b.wave = wave; b.voices = voices; } };
        return analysis::peak (filtered (render (s, 3072).l, Band::above, 5000.0, kChange - 100, kChange + 600));
    };

    // The fade may be as bright as the edges of the two waves, but no brighter
    double worstWave = 0.0, worstCount = 0.0;
    const Wave waves[] { Wave::Saw, Wave::Pulse, Wave::HalfPulse, Wave::QuarterPulse, Wave::Triangle, Wave::Sine, Wave::TriSaw, Wave::Banana };
    for (Wave a : waves)
        for (Wave b : waves)
        {
            const Setup from = setupFor (a, 440.0), to = setupFor (b, 440.0);
            worstWave = std::max (worstWave, brightestMoment (from, b, 1) - std::max (brightestMoment (from, a, 1), brightestMoment (to, b, 1)));
        }
    for (int a = 0; a <= kMaxUnison; ++a)
        for (int b = 0; b <= kMaxUnison; ++b)
            worstCount = std::max (worstCount, brightestMoment (setupFor (Wave::Sine, 110.0, a), Wave::Sine, b));
    INFO ("a change of wave exceeds the edges of its waves by %.5f, a change of the number of sines reaches %.1f dB", worstWave, analysis::toDb (worstCount));
    CHECK_LT (worstWave, 1.0e-3);
    CHECK_LT (analysis::toDb (worstCount), -80.0);
}

TEST_CASE ("Oscillator: jumps of the continuous values are smoothed over one block")
{
    // Eight sines at 110 Hz, so that everything above 5 kHz comes from the jump
    auto brightness = [] (auto change)
    {
        Setup s = setupFor (Wave::Sine, 110.0, kMaxUnison);
        s.retrigger = false;
        s.automate = [=] (OscBlock& b, int i) { if (i >= 2048) change (b); };
        return analysis::toDb (analysis::peak (filtered (render (s, 3072).l, Band::above, 5000.0, 1900, 2300)));
    };
    const double detune = brightness ([] (OscBlock& b) { b.detune = 1.0f; });
    const double octave = brightness ([] (OscBlock& b) { b.freqHz = 220.0f; });
    const double gain = brightness ([] (OscBlock& b) { b.gain = -1.0f; });
    const double pan = brightness ([] (OscBlock& b) { b.pan = 1.0f; });
    const double stereo = brightness ([] (OscBlock& b) { b.stereo = 1.0f; });
    INFO ("above 5 kHz: detune 0 to 1 %.1f dB, one octave %.1f dB, gain 1 to -1 %.1f dB, pan 0 to 1 %.1f dB, stereo 0 to 1 %.1f dB", detune, octave, gain, pan, stereo);
    CHECK_LT (detune, -70.0);
    CHECK_LT (octave, -50.0);
    CHECK_LT (std::max ({ gain, pan, stereo }), -20.0); // the corners of a straight line of 0.36 ms
}

TEST_CASE ("Oscillator: gain, pan and stereo move in straight lines")
{
    // The crest of an extremely slow sine is a constant, so the output shows the gains themselves
    Setup s = setupFor (Wave::Sine, 1.0e-4, 1);
    s.startPhase = 0.25f;
    s.automate = [] (OscBlock& b, int i)
    {
        b.gain = i < 32 ? 0.5f : -1.0f;
        b.pan = i < 96 ? 0.0f : -1.0f;
        b.stereo = i < 128 ? 0.0f : 1.0f;
    };
    const Stereo x = render (s, 192);
    CHECK_NEAR (x.l[0], 0.5, 1.0e-5); // the first block snaps
    CHECK_NEAR (x.l[31], 0.5, 1.0e-5);
    CHECK_NEAR (x.l[48], -0.25, 1.0e-5);
    CHECK_NEAR (x.l[64], -1.0, 1.0e-5);
    CHECK_NEAR (x.l[96], x.r[96], 1.0e-5);
    CHECK_NEAR (x.l[112], -1.5, 1.0e-5);
    CHECK_NEAR (x.l[128], -2.0, 1.0e-5); // hard left
    CHECK (x.r[128] == 0.0f && x.r[191] == 0.0f);
    CHECK_NEAR (x.l[191], -2.0, 1.0e-5); // a single voice has no stereo spread
    double jump = 0.0;
    for (size_t i = 1; i < x.l.size(); ++i) jump = std::max (jump, (double) std::fabs (x.l[i] - x.l[i - 1]));
    CHECK_LT (jump, 1.5 / 32.0 * 1.001);
}

TEST_CASE ("Oscillator: panning and spreading keep the sum of the channels")
{
    for (float pan : { -1.0f, -0.6f, -0.2f, 0.0f, 0.3f, 0.7f, 1.0f })
        for (int voices : { 1, 2, 5 })
        {
            Setup s = setupFor (Wave::Sine, 1.0e-4, voices);
            s.startPhase = 0.25f;
            s.block.pan = pan;
            s.block.stereo = 0.8f;
            const Stereo x = render (s, 32);
            CHECK_NEAR (x.l[0] / (voices * voiceLevel (voices)), 1.0 - pan, 1.0e-5);
            CHECK_NEAR (x.r[0] / (voices * voiceLevel (voices)), 1.0 + pan, 1.0e-5);
        }
}

TEST_CASE ("Oscillator: unison voices are evenly spaced, in tune, and take turns at the sides")
{
    // From the lowest voice to the highest one
    const std::string sides[] { "", "C", "LR", "LCR", "LRLR", "LRCLR", "LRRLLR", "LRLCRLR", "LRRLRLLR" };
    constexpr size_t kSize = 1 << 17;
    for (int voices = 1; voices <= kMaxUnison; ++voices)
        for (float detune : { 0.5f, 1.0f })
        {
            Setup s = setupFor (Wave::Sine, 2000.0, voices);
            s.block.detune = detune;
            s.block.stereo = 1.0f;
            s.retrigger = false;
            const Stereo x = render (s, kSize);
            const double reach = voices > 1 ? 0.0298 * voices * std::pow (detune, 3.0) : 0.0;
            double worst = 0.0;
            for (int v = 0; v < voices; ++v)
            {
                const double x0 = voices > 1 ? reach * (2.0 * v / (voices - 1) - 1.0) : 0.0, freq = 2000.0 * (x0 < 0.0 ? 1.0 / (1.0 - x0) : 1.0 + x0);
                const double l = analysis::toneAmplitude (x.l, 0, kSize, freq, kRate) / voiceLevel (voices);
                const double r = analysis::toneAmplitude (x.r, 0, kSize, freq, kRate) / voiceLevel (voices);
                const char side = sides[voices][(size_t) v];
                worst = std::max ({ worst, std::fabs (l - (side == 'C' ? 1.0 : side == 'L' ? 2.0 : 0.0)), std::fabs (r - (side == 'C' ? 1.0 : side == 'R' ? 2.0 : 0.0)) });
            }
            INFO ("%d voices over %5.1f cents: levels within %.4f", voices, 2400.0 * std::log2 (1.0 + reach), worst);
            CHECK_LT (worst, 0.01);
        }
}

TEST_CASE ("Oscillator: mono unison is the same in both channels and one voice ignores detune")
{
    Setup s = setupFor (Wave::Saw, 220.0, 7);
    s.block.detune = 0.5f;
    const Stereo mono = render (s, 4000);
    CHECK (mono.l == mono.r && analysis::rms (mono.l) > 0.1);

    Setup one = setupFor (Wave::Saw, 220.0), detuned = one;
    detuned.block.detune = 1.0f;
    detuned.block.stereo = 1.0f;
    const Stereo a = render (one, 4000), b = render (detuned, 4000);
    CHECK (a.l == b.l && a.r == b.r);
}

TEST_CASE ("Oscillator: retriggered voices start at the start phase, free ones anywhere")
{
    Setup s = setupFor (Wave::Sine, 1.0e-4, 8);
    for (float phase : { 0.0f, 0.25f, 0.6f, 1.0f })
    {
        s.startPhase = phase;
        CHECK_NEAR (render (s, 4).l[0], 8.0 * voiceLevel (8) * std::sin (2.0 * analysis::kPi * phase), 1.0e-4);
    }
    // Random phases: the sum of 8 voices is a random number whose variance is the sum of theirs
    s.retrigger = false;
    double power = 0.0;
    for (uint32_t seed = 1; seed <= 400; ++seed) power += std::pow (render (s, 4, seed * 7919).l[0], 2.0);
    const double expected = 8.0 * voiceLevel (8) * voiceLevel (8) / 2.0;
    INFO ("free phases: %.3f of the expected power", power / 400.0 / expected);
    CHECK_NEAR (power / 400.0 / expected, 1.0, 0.25);
}

TEST_CASE ("Oscillator: phase modulation")
{
    // A constant offset equals a later start
    Setup offset = setupFor (Wave::TriSaw, 440.0), later = offset;
    offset.block.phaseMod = -2.75f;
    later.startPhase = 0.25f;
    CHECK_LT (analysis::peak (difference (render (offset, 4000).l, render (later, 4000).l)), 1.0e-5);

    // A steady movement of 100 cycles per second equals 100 Hz more
    Setup moving = setupFor (Wave::Saw, 440.0);
    moving.automate = [] (OscBlock& b, int i) { b.phaseMod = (float) (100.0 * i / kRate); };
    const Signal x = render (moving, 8192).l;
    const auto p = purityOf (x, 64, 4096, 540.0, kRate, kMaxPartial);
    INFO ("+100 cycles/s on 440 Hz: spurs %.1f dB, above the highest partial %.1f dB", p.spur, p.beyond);
    CHECK_LT (p.spur, -105.0);
    CHECK_LT (p.beyond, -105.0);
}

TEST_CASE ("Oscillator: noise sounds the same at every rate, pitch and voice count")
{
    // Level in four bands, compared with evenly spread noise 10 dB louder than the saw
    INFO ("  rate    0.1-1k   1-4k   4-10k  10-19.5k     total");
    constexpr size_t kLength = 1 << 17, kPiece = 1 << 13;
    for (double rate : { 44100.0, 48000.0, 88200.0, 176400.0, 352800.0 })
    {
        const int voices = rate > 100000.0 ? 8 : 1;
        Setup s = setupFor (Wave::Noise, rate > 50000.0 ? 20.0 : 2000.0, voices);
        const double expected = kNoiseRms * (voices > 1 ? std::sqrt (0.5) : 1.0); // two of half the size
        s.rate = rate;
        const Signal x = render (s, kLength).l;
        std::vector<double> power (kPiece / 2 + 1);
        for (size_t i = 0; i + kPiece <= kLength; i += kPiece)
        {
            const auto db = analysis::spectrumDb (x, i, kPiece);
            for (size_t k = 0; k < power.size(); ++k) power[k] += std::pow (10.0, 0.1 * db[k]) * (double) kPiece / kLength;
        }
        double level[4];
        const double edges[] { 100.0, 1000.0, 4000.0, 10000.0, 19500.0 };
        for (int band = 0; band < 4; ++band)
        {
            double sum = 0.0;
            int bins = 0;
            for (size_t k = 0; k < power.size(); ++k)
                if ((double) k * rate / kPiece >= edges[band] && (double) k * rate / kPiece < edges[band + 1]) { sum += power[k]; ++bins; }
            // Mean square per hertz: the spectrum shows peak amplitudes, and its lines are 2.63 bins wide
            const double density = sum / bins / 2.0 / (2.63 * rate / kPiece);
            level[band] = 10.0 * std::log10 (density * 22050.0 / (expected * expected));
            CHECK_NEAR (level[band], 0.0, 0.5);
        }
        INFO ("%6.0f    %+5.2f    %+5.2f   %+5.2f   %+5.2f dB   %+5.2f dB", rate, level[0], level[1], level[2], level[3], analysis::toDb (analysis::rms (x) / expected));
        CHECK_NEAR (analysis::toDb (analysis::rms (x) / expected), 0.0, 0.6);
    }
}

TEST_CASE ("Oscillator: noise goes from mono to fully decorrelated")
{
    for (float stereo : { 0.0f, 0.25f, 0.5f, 0.75f, 1.0f })
    {
        Setup s = setupFor (Wave::Noise, 440.0, 2);
        s.block.stereo = stereo;
        const Stereo x = render (s, 1 << 16);
        const double c = correlation (x.l, x.r), l = analysis::rms (x.l), r = analysis::rms (x.r);
        INFO ("stereo %.2f: correlation %.3f, level %.3f / %.3f", stereo, c, l, r);
        const double expected = kNoiseRms * std::sqrt (0.5 * (1.0 + stereo * stereo)); // on every side
        CHECK_NEAR (l, expected, 0.05);
        CHECK_NEAR (r, expected, 0.05);
        CHECK_NEAR (c, (1.0 - stereo * stereo) / (1.0 + stereo * stereo), 0.03);
        if (stereo <= 0.0f) CHECK (x.l == x.r);
        s.block.voices = 1;
        const Stereo single = render (s, 1000);
        CHECK (single.l == single.r && analysis::rms (single.l) > 0.4);
    }
    // Every note has its own noise. It must not be that of the note before, some samples later: that makes a comb filter
    UnisonOscillator::initialiseTables();
    Rng rng;
    std::vector<std::complex<double>> notes[2];
    for (auto& z : notes)
    {
        constexpr size_t kLength = 1 << 14;
        UnisonOscillator osc;
        osc.start (true, 0.0f, rng);
        Signal l (kLength), r (kLength);
        for (size_t i = 0; i < kLength; i += 64) osc.process (setupFor (Wave::Noise, 440.0).block, &l[i], &r[i], 64, kRate, kMaxPartial);
        z.assign (2 * kLength, 0.0);
        std::copy (l.begin(), l.end(), z.begin());
        analysis::fft (z);
    }
    auto peakOf = [] (std::vector<std::complex<double>> x, const std::vector<std::complex<double>>& y)
    {
        for (size_t i = 0; i < x.size(); ++i) x[i] *= std::conj (y[i]);
        analysis::fft (x, true);
        double most = 0.0;
        for (const auto& v : x) most = std::max (most, std::abs (v));
        return most;
    };
    const double alike = peakOf (notes[0], notes[1]) / peakOf (notes[0], notes[0]);
    INFO ("two notes: correlation up to %.3f at any lag", alike);
    CHECK_LT (alike, 0.06);
}

TEST_CASE ("Oscillator: very low pitches keep their crisp edges")
{
    // The same edge at pitches that use the ideal waveform and at one that uses a table
    auto edgeAt = [] (Wave wave, double freq)
    {
        Setup s = setupFor (wave, freq);
        s.startPhase = (float) ((wave == Wave::Saw ? 0.5 : 1.0) - 200.0 * freq / kRate);
        return render (s, 400).l;
    };
    for (Wave wave : { Wave::Saw, Wave::Pulse, Wave::HalfPulse, Wave::QuarterPulse, Wave::TriSaw })
    {
        const Signal table = edgeAt (wave, 11.0);
        double worst = 0.0;
        for (double freq : { 0.5, 2.0, 10.7 }) worst = std::max (worst, analysis::peak (difference (edgeAt (wave, freq), table)));
        INFO ("%-13s  edges below and above the hand-over differ by %.3f of their height", kWaveNames[(int) wave], worst / (analysis::peak (table)));
        CHECK_LT (worst, 0.06);
    }

    // The analytic edges are band-limited, too
    const auto db = analysis::spectrumDb (render (setupFor (Wave::Saw, 7.0), 1 << 16).l, 0, 1 << 16);
    double beyond = -300.0;
    for (size_t i = (size_t) (1.01 * kMaxPartial / kRate * 65536.0); i < db.size(); ++i) beyond = std::max (beyond, db[i]);
    INFO ("saw at 7 Hz: strongest component above 22.2 kHz %.1f dB", beyond);
    CHECK_LT (beyond, -120.0);

    // One period of 100 seconds: nothing but a slow ramp
    Setup slow = setupFor (Wave::Saw, 0.01);
    const Signal x = render (slow, 88200).l;
    CHECK_NEAR (x[88199], 0.02, 1.0e-3);
    CHECK_NEAR (x[44100], 0.01, 1.0e-3);
}

TEST_CASE ("Oscillator: gliding through the hand-over at 11 Hz is inaudible")
{
    // Every edge of the glide should have the same shape: compare the peaks of its brightest part
    Setup s = setupFor (Wave::Saw, 9.0);
    s.rate = 352800.0;
    s.blockSize = 64;
    s.automate = [] (OscBlock& b, int i) { b.freqHz = 9.0f + 4.0f * (float) i / 705600.0f; };
    const Signal x = render (s, 705600).l;
    double lowest = 10.0, highest = 0.0;
    size_t edges = 0;
    for (size_t i = 1000; i + 1000 < x.size(); ++i)
        if (x[i] >= 0.0f && x[i + 1] < 0.0f && x[i - 40] > 0.9f)
        {
            double steepest = 0.0;
            for (size_t k = i - 40; k < i + 40; ++k) steepest = std::max (steepest, (double) std::fabs (x[k + 1] - x[k]));
            lowest = std::min (lowest, steepest);
            highest = std::max (highest, steepest);
            ++edges;
        }
    INFO ("%d edges, steepest slope %.3f to %.3f per sample", (int) edges, lowest, highest);
    CHECK (edges == 21 || edges == 22);
    CHECK_LT (highest / lowest, 1.1);
}

TEST_CASE ("Oscillator: the block size does not matter")
{
    for (int w = 0; w < (int) Wave::Count; ++w)
        for (const float width : { 0.0f, 0.3f })
        {
            Setup s = setupFor ((Wave) w, 317.0, 3);
            s.block.detune = 0.4f;
            s.block.stereo = 0.7f;
            s.block.width = width;
            const Stereo whole = render (s, 3000);
            for (int size : { 1, 3, 7, 16, 63, 64 })
            {
                s.blockSize = size;
                const Stereo x = render (s, 3000);
                CHECK_LT (analysis::peak (difference (x.l, whole.l)) + analysis::peak (difference (x.r, whole.r)), 1.0e-4);
            }
        }
}

TEST_CASE ("Oscillator: adds to its outputs, and nothing at all while off")
{
    UnisonOscillator::initialiseTables();
    UnisonOscillator osc;
    Rng rng;
    osc.start (true, 0.0f, rng);
    OscBlock b;
    b.voices = 0;
    Signal l (64, 0.25f), r (64, -0.5f);
    osc.process (b, l.data(), r.data(), 64, kRate, kMaxPartial);
    CHECK (l == Signal (64, 0.25f) && r == Signal (64, -0.5f));

    // Switched on later it fades in, switched off it fades out
    b.wave = Wave::Pulse;
    b.freqHz = 1.0f;
    b.voices = 1;
    osc.process (b, l.data(), r.data(), 64, kRate, kMaxPartial);
    CHECK_NEAR (l[0], 0.25, 1.0e-6);
    for (int i = 0; i < 10; ++i)
    {
        l.assign (64, 0.25f);
        osc.process (b, l.data(), r.data(), 61, kRate, kMaxPartial);
        CHECK (l[61] == 0.25f && l[63] == 0.25f); // not a sample too many
    }
    CHECK_NEAR (l[0], -0.75, 0.01);
    b.voices = 0;
    for (int i = 0; i < 10; ++i)
    {
        l.assign (64, 0.25f);
        osc.process (b, l.data(), r.data(), 64, kRate, kMaxPartial);
        if (i == 0) CHECK_NEAR (l[0], -0.75, 0.01);
    }
    CHECK (l == Signal (64, 0.25f));
}

TEST_CASE ("Oscillator: survives any parameter jump")
{
    UnisonOscillator::initialiseTables();
    UnisonOscillator osc;
    Rng rng;
    rng.seed (4711);
    double loudest = 0.0;
    bool finite = true;
    const double rates[] { 44100.0, 88200.0, 352800.0 };
    for (int note = 0; note < 60; ++note)
    {
        osc.start (rng.next01() < 0.5f, rng.next01(), rng);
        for (int i = 0; i < 100; ++i)
        {
            OscBlock b;
            b.wave = (Wave) (rng.nextU32() % (uint32_t) Wave::Count);
            b.voices = (int) (rng.nextU32() % (kMaxUnison + 1));
            b.freqHz = std::pow (10.0f, -2.0f + 16.0f * rng.next01() * rng.next01()); // 0.01 Hz to 1e14 Hz
            b.detune = rng.next01();
            b.stereo = rng.next01();
            b.pan = rng.nextBipolar();
            b.gain = rng.nextBipolar();
            b.phaseMod = 20.0f * rng.nextBipolar();
            b.width = rng.nextBipolar();
            Signal l (64), r (64);
            const int n = 1 + (int) (rng.nextU32() % 64);
            osc.process (b, l.data(), r.data(), n, rates[note % 3], 22000.0);
            finite = finite && analysis::allFinite (l) && analysis::allFinite (r);
            loudest = std::max (loudest, std::max (analysis::peak (l), analysis::peak (r)));
        }
    }
    INFO ("loudest sample %.2f", loudest);
    CHECK (finite);
    CHECK_LT (loudest, 2.0 * std::sqrt (8.0) * 2.0); // eight aligned narrow pulses panned hard to one side
}

TEST_CASE ("Oscillator: speed")
{
    UnisonOscillator::initialiseTables();
    for (const auto& [wave, voices, freq, width] : { std::tuple (Wave::Saw, 8, 220.0, 0.0f), std::tuple (Wave::Saw, 1, 220.0, 0.0f), std::tuple (Wave::Saw, 8, 5.0, 0.0f), std::tuple (Wave::Noise, 1, 220.0, 0.0f),
                                                    std::tuple (Wave::Pulse, 8, 220.0, 0.0f), std::tuple (Wave::Pulse, 8, 220.0, 0.5f) })
    {
        std::array<UnisonOscillator, 16> notes;
        Rng rng;
        for (auto& o : notes) o.start (false, 0.0f, rng);
        OscBlock b = setupFor (wave, freq, voices).block;
        b.detune = 0.3f;
        b.stereo = 0.6f;
        b.width = width;
        float l[32] {}, r[32] {};
        double best = 1.0e9; // of many short stretches, which hides other work of the machine
        for (int i = 0; i < 200; ++i)
        {
            const auto start = std::chrono::steady_clock::now();
            for (int k = 0; k < 8; ++k)
                for (size_t note = 0; note < notes.size(); ++note)
                {
                    b.freqHz = (float) (freq * (1.0 + 0.07 * (double) note) * (1.0 + 0.0005 * k));
                    notes[note].process (b, l, r, 32, kRate, kMaxPartial);
                }
            best = std::min (best, std::chrono::duration<double, std::nano> (std::chrono::steady_clock::now() - start).count() / (8.0 * 16.0 * 32.0));
        }
        INFO ("%-5s %5.0f Hz, width %.1f, %d voice%s: %5.2f ns per sample, %.2f ns per voice", kWaveNames[(int) wave], freq, width, voices, voices == 1 ? "" : "s", best, best / voices);
        CHECK (analysis::allFinite (Signal (l, l + 32)));
    }
}
