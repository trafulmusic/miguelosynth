// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt

#include "Wavetables.h"

#include <bit>
#include <complex>

namespace miguelo
{
namespace
{
using Complex = std::complex<double>;

constexpr double kSawRms = 0.57735026918962576451; // 1 / sqrt (3)
constexpr double kPhaseRange = 4294967296.0;       // one period of a 32-bit phase

//==============================================================================
/** Radix-2 transform with the kernel e^(+2 pi i k n / size), unscaled. */
class Transform
{
public:
    static constexpr int kMaxSize = 16384;

    Transform()
    {
        for (size_t i = 0; i < twiddle.size(); ++i) twiddle[i] = std::polar (1.0, kTwoPiD * (double) i / kMaxSize);
    }

    void run (std::vector<Complex>& z) const
    {
        const size_t size = z.size();
        for (size_t i = 1, j = 0; i < size; ++i)
        {
            size_t bit = size >> 1;
            for (; (j & bit) != 0; bit >>= 1) j ^= bit;
            j ^= bit;
            if (i < j) std::swap (z[i], z[j]);
        }
        for (size_t half = 1; half < size; half *= 2)
        {
            const size_t stride = twiddle.size() / half;
            for (size_t start = 0; start < size; start += 2 * half)
                for (size_t k = 0; k < half; ++k)
                {
                    Complex& a = z[start + k];
                    Complex& b = z[start + k + half];
                    const Complex w = twiddle[k * stride];
                    const Complex t (b.real() * w.real() - b.imag() * w.imag(), b.real() * w.imag() + b.imag() * w.real());
                    b = a - t;
                    a += t;
                }
        }
    }

private:
    std::vector<Complex> twiddle = std::vector<Complex> ((size_t) kMaxSize / 2);
};

//==============================================================================
/** Harmonic amplitudes from c[1] on: wave (phase) = Re sum c[h] e^(2 pi i h phase). */
using Spectrum = std::vector<Complex>;

template <typename Function>
Spectrum makeSpectrum (Function harmonic)
{
    Spectrum c ((size_t) WaveBank::kMaxHarmonics + 1);
    for (int h = 1; h <= WaveBank::kMaxHarmonics; ++h) c[(size_t) h] = harmonic (h);
    return c;
}

// The waveforms are described in the header.
Complex saw (int h)      { return { 0.0, (h % 2 == 0 ? 2.0 : -2.0) / (kPiD * h) }; }
Complex sine (int h)     { return { 0.0, h == 1 ? -1.0 : 0.0 }; }
Complex triangle (int h) { return { 0.0, h % 2 == 0 ? 0.0 : (h % 4 == 1 ? -8.0 : 8.0) / (kPiD * kPiD * h * h) }; }
Complex triSaw (int h)   { return h % 2 == 0 ? Complex() : Complex (4.0 / (kPiD * kPiD * h * h), -2.0 / (kPiD * h)); }
Complex pulse (int h, double duty) { return Complex (0.0, 2.0 / (kPiD * h)) * (1.0 - std::polar (1.0, -kTwoPiD * h * duty)); }

/** Follows the outline of a banana lying on its back at constant speed; the signal is the height of the
    pen. From the stem it runs along the belly, around the blunt tip and back along the inner edge, which
    is shorter: two unequal valleys per period, hence the strong 2nd and 3rd harmonics. */
Spectrum bananaSpectrum (const Transform& transform)
{
    constexpr int kSize = Transform::kMaxSize, kEdge = kSize / 2;
    constexpr double kArc = 170.0 * kPiD / 180.0, kFatness = 0.9, kStemWidth = 0.05;

    std::vector<double> height, travelled;
    double lastX = 0.0;
    auto moveTo = [&] (double along, double side) // along the spine: 0 stem .. 1 tip; side: 1 belly, -1 inner edge
    {
        const double halfWidth = kFatness * along * std::sqrt (along * (1.0 - along)) + kStemWidth * std::pow (1.0 - along, 8.0);
        const double radius = 1.0 + side * halfWidth, angle = kArc * (along - 0.5);
        const double x = radius * std::sin (angle), y = -radius * std::cos (angle);
        travelled.push_back (height.empty() ? 0.0 : travelled.back() + std::hypot (x - lastX, y - height.back()));
        height.push_back (y);
        lastX = x;
    };
    auto spine = [] (int i) { return 0.5 - 0.5 * std::cos (kPiD * i / kEdge); }; // denser at the round ends
    for (int i = 0; i <= kEdge; ++i) moveTo (spine (i), 1.0);
    for (int i = kEdge; i >= 0; --i) moveTo (spine (i), -1.0);
    moveTo (0.0, 1.0);

    std::vector<Complex> z ((size_t) kSize);
    double mean = 0.0;
    for (size_t i = 0, k = 0; i < z.size(); ++i)
    {
        const double distance = travelled.back() * (double) i / kSize;
        while (travelled[k + 1] <= distance) ++k;
        z[i] = height[k] + (height[k + 1] - height[k]) * (distance - travelled[k]) / (travelled[k + 1] - travelled[k]);
        mean += z[i].real() / kSize;
    }

    double power = 0.0, peak = 0.0;
    for (auto& s : z)
    {
        s -= mean;
        power += s.real() * s.real() / kSize;
        peak = std::max (peak, std::fabs (s.real()));
    }
    size_t start = 1; // half a period before the pen crosses the middle on its way down from the stem
    while (z[start].real() > 0.0) ++start;
    start += kSize / 2;

    transform.run (z);
    const double scale = 2.0 / kSize * std::min (kSawRms / std::sqrt (power), 1.0 / peak);
    return makeSpectrum ([&] (int h) { return std::conj (z[(size_t) h]) * std::polar (scale, kTwoPiD * h * (double) start / kSize); });
}

//==============================================================================
/** At least 4 nodes per period of the highest harmonic, and 8 as long as the table stays small. */
int tableSize (int harmonics)
{
    const auto h = (unsigned) harmonics;
    return (int) std::clamp (std::bit_ceil (8 * h), 256u, std::max (1024u, std::bit_ceil (4 * h)));
}

/** Least-squares cubic for e^(2 pi i x t), t = 0..1: the first four terms of its Legendre series, whose
    coefficients are spherical Bessel functions of pi x. It is scaled so that the partial itself keeps its
    exact level; the rest of the error are faint images around the multiples of the table size. */
std::array<Complex, 4> fitCubic (double x)
{
    const double k = kPiD * x;
    std::array<double, 4> bessel {};
    double level = 0.0, first = 1.0;
    for (int n = 0; n < 4; ++n)
    {
        double sum = 0.0, term = first;
        for (int m = 1; m < 10; ++m)
        {
            sum += term;
            term *= -0.5 * k * k / (m * (2 * (n + m) + 1));
        }
        bessel[(size_t) n] = sum;
        level += (2 * n + 1) * sum * sum;
        first *= k / (2 * n + 3);
    }

    const Complex i (0.0, 1.0), centre = std::polar (1.0 / level, k);
    const Complex p0 = centre * bessel[0], p1 = 3.0 * i * centre * bessel[1];
    const Complex p2 = -5.0 * centre * bessel[2], p3 = -7.0 * i * centre * bessel[3];
    // The Legendre polynomials of 2t - 1, written out in powers of t
    return { p0 - p1 + p2 - p3, 2.0 * p1 - 6.0 * p2 + 12.0 * p3, 6.0 * p2 - 30.0 * p3, 20.0 * p3 };
}

/** The nodes of a table with the first harmonics of a waveform. */
std::vector<float> buildNodes (const Transform& transform, const Spectrum& spectrum, int harmonics)
{
    const auto size = (size_t) tableSize (harmonics);
    std::vector<Complex> z01 (size), z23 (size); // two real signals in each: c0 + i c1 and c2 + i c3
    const Complex i (0.0, 1.0);
    for (size_t h = 1; h <= (size_t) harmonics; ++h)
    {
        auto c = fitCubic ((double) h / (double) size);
        for (auto& ck : c) ck *= 0.5 * spectrum[h];
        z01[h] = c[0] + i * c[1];
        z23[h] = c[2] + i * c[3];
        z01[size - h] = std::conj (c[0]) + i * std::conj (c[1]);
        z23[size - h] = std::conj (c[2]) + i * std::conj (c[3]);
    }
    transform.run (z01);
    transform.run (z23);

    std::vector<float> nodes (4 * size);
    const double unit = (double) size / kPhaseRange;
    for (size_t k = 0; k < size; ++k)
    {
        nodes[4 * k]     = (float) z01[k].real();
        nodes[4 * k + 1] = (float) (z01[k].imag() * unit);
        nodes[4 * k + 2] = (float) (z23[k].real() * unit * unit);
        nodes[4 * k + 3] = (float) (z23[k].imag() * unit * unit * unit);
    }
    return nodes;
}

/** The nodes of a waveform made of straight lines: 8 per period, enough for every pulse width. */
template <typename Function>
std::vector<float> buildLines (Function valueAndSlope)
{
    std::vector<float> nodes;
    for (int k = 0; k < 8; ++k)
    {
        const auto [value, slope] = valueAndSlope (k / 8.0);
        nodes.insert (nodes.end(), { (float) value, (float) (slope / kPhaseRange), 0.0f, 0.0f });
    }
    return nodes;
}

/** Tail of the band-limited step, from its centre (0.5) outwards: the running integral of a windowed
    sinc. The cutoff leaves room for the transition band, which ends at the highest partial allowed. */
std::vector<float> buildStepTail (int reach, int resolution)
{
    constexpr double kCutoff = 0.92, kKaiserBeta = 7.86; // 80 dB rejection
    auto besselI0 = [] (double x)
    {
        double sum = 1.0, term = 1.0;
        for (int k = 1; k < 40; ++k) sum += term *= 0.25 * x * x / (k * k);
        return sum;
    };
    auto impulse = [&] (double t)
    {
        const double x = kTwoPiD * kCutoff * t, edge = t / reach;
        return (t == 0.0 ? 1.0 : std::sin (x) / x) * besselI0 (kKaiserBeta * std::sqrt (std::max (0.0, 1.0 - edge * edge)));
    };

    const int points = reach * resolution;
    std::vector<double> integral ((size_t) points + 1);
    for (int i = points; i-- > 0;) // Simpson's rule
        integral[(size_t) i] = integral[(size_t) i + 1] + impulse ((double) i / resolution)
                             + 4.0 * impulse ((i + 0.5) / resolution) + impulse ((i + 1.0) / resolution);

    std::vector<float> tail;
    for (double x : integral) tail.push_back ((float) (0.5 * x / integral[0]));
    return tail;
}
} // namespace

//==============================================================================
WaveBank::WaveBank()
{
    // Levels: no limit, then 8 tables per octave (every integer up to 16), then silence
    std::vector<int> harmonics { kMaxHarmonics };
    for (int h = kMaxHarmonics; h > 0; h = std::min (h - 1, (int) (0.917 * h) + 1)) harmonics.push_back (h);
    harmonics.push_back (0);
    for (size_t level = harmonics.size(); level-- > 1;)
        std::fill (levels.begin() + harmonics[level], levels.end() - 1, (uint8_t) level);

    const Transform transform;
    auto store = [this] (std::vector<float> nodes) -> Wavetable
    {
        storage.push_back (std::move (nodes));
        return { storage.back().data(), 32 - std::countr_zero (storage.back().size() / 4) };
    };
    auto addWave = [&] (Wave wave, const Spectrum& spectrum)
    {
        auto& byLevel = tables[(size_t) wave];
        int last = -1;
        for (int allowed : harmonics)
        {
            const int h = std::min (allowed, (int) spectrum.size() - 1);
            byLevel.push_back (h == last ? byLevel.back() : h == 0 ? Wavetable {} : store (buildNodes (transform, spectrum, h)));
            last = h;
        }
    };
    struct Jump { double phase, height; };
    auto addLines = [&] (Wave wave, std::initializer_list<Jump> jumps, auto valueAndSlope)
    {
        auto& steps = waveSteps[(size_t) wave];
        for (const auto& j : jumps) steps.step[(size_t) steps.count++] = { (uint32_t) (j.phase * kPhaseRange), (float) j.height };
        tables[(size_t) wave][0] = store (buildLines (valueAndSlope));
    };
    using Line = std::pair<double, double>;
    auto addPulse = [&] (Wave wave, double duty)
    {
        addWave (wave, makeSpectrum ([=] (int h) { return pulse (h, duty); }));
        addLines (wave, { { 0.0, -2.0 }, { duty, 2.0 } }, [=] (double x) { return Line (x < duty ? 2.0 * duty - 2.0 : 2.0 * duty, 0.0); });
    };

    addWave (Wave::Saw, makeSpectrum (saw));
    addLines (Wave::Saw, { { 0.5, -2.0 } }, [] (double x) { return Line (x < 0.5 ? 2.0 * x : 2.0 * x - 2.0, 2.0); });
    addPulse (Wave::Pulse, 0.5);
    addPulse (Wave::HalfPulse, 0.25);
    addPulse (Wave::QuarterPulse, 0.125);
    addWave (Wave::Triangle, makeSpectrum (triangle));
    addWave (Wave::Sine, { 0.0, sine (1) });
    addWave (Wave::TriSaw, makeSpectrum (triSaw));
    addLines (Wave::TriSaw, { { 0.0, 1.0 }, { 0.5, -1.0 } }, [] (double x) { return x < 0.5 ? Line (1.0 - 2.0 * x, -2.0) : Line (2.0 * x - 2.0, 2.0); });
    addWave (Wave::Banana, bananaSpectrum (transform));

    stepTail = buildStepTail (kStepReach, kStepResolution);
}

} // namespace miguelo
