// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt
// Measurement helpers shared by the DSP tests and the offline tools.
#pragma once

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

namespace analysis
{
constexpr double kPi = 3.14159265358979323846;

/** In-place radix-2 FFT, size must be a power of two. */
inline void fft (std::vector<std::complex<double>>& a, bool inverse = false)
{
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i)
    {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap (a[i], a[j]);
    }
    for (size_t len = 2; len <= n; len <<= 1)
    {
        const double ang = 2.0 * kPi / (double) len * (inverse ? 1.0 : -1.0);
        std::vector<std::complex<double>> w (len / 2);
        for (size_t k = 0; k < len / 2; ++k) w[k] = std::polar (1.0, ang * (double) k);
        for (size_t i = 0; i < n; i += len)
            for (size_t k = 0; k < len / 2; ++k)
            {
                const auto u = a[i + k], v = a[i + k + len / 2] * w[k];
                a[i + k] = u + v;
                a[i + k + len / 2] = u - v;
            }
    }
    if (inverse) for (auto& x : a) x /= (double) n;
}

/** Amplitude spectrum in dB (0 dB = full-scale sine) with a 7-term Blackman-Harris window
    (side lobes below -180 dB). bins = n / 2 + 1. A tone spreads over +-7 bins. */
inline std::vector<double> spectrumDb (const std::vector<float>& x, size_t start, size_t n)
{
    static const double c[] { 0.27105140069342, -0.43329793923448, 0.21812299954311, -0.06592544638803, 0.01081174209837, -0.00077658482522, 0.00001388721735 };
    std::vector<std::complex<double>> b (n);
    double sum = 0.0;
    for (size_t i = 0; i < n; ++i)
    {
        double w = 0.0;
        for (int k = 0; k < 7; ++k) w += c[k] * std::cos (2.0 * kPi * k * (double) i / (double) n);
        sum += w;
        b[i] = w * (start + i < x.size() ? (double) x[start + i] : 0.0);
    }
    fft (b);
    std::vector<double> db (n / 2 + 1);
    for (size_t i = 0; i < db.size(); ++i) db[i] = 20.0 * std::log10 (std::max (1.0e-15, 2.0 * std::abs (b[i]) / sum));
    return db;
}

inline double rms (const std::vector<float>& x, size_t start = 0, size_t n = (size_t) -1)
{
    n = std::min (n, x.size() - std::min (start, x.size()));
    double s = 0.0;
    for (size_t i = 0; i < n; ++i) s += (double) x[start + i] * x[start + i];
    return n > 0 ? std::sqrt (s / (double) n) : 0.0;
}
inline double peak (const std::vector<float>& x, size_t start = 0, size_t n = (size_t) -1)
{
    n = std::min (n, x.size() - std::min (start, x.size()));
    double p = 0.0;
    for (size_t i = 0; i < n; ++i) p = std::max (p, std::fabs ((double) x[start + i]));
    return p;
}
inline double toDb (double g) { return 20.0 * std::log10 (std::max (1.0e-15, g)); }
inline bool allFinite (const std::vector<float>& x)
{
    return std::all_of (x.begin(), x.end(), [] (float v) { return std::isfinite (v); });
}

/** Amplitude of one frequency (Goertzel over a Hann window), 1.0 = full-scale sine. */
inline double toneAmplitude (const std::vector<float>& x, size_t start, size_t n, double freq, double sampleRate)
{
    std::complex<double> acc = 0.0;
    double sum = 0.0;
    for (size_t i = 0; i < n && start + i < x.size(); ++i)
    {
        const double w = 0.5 - 0.5 * std::cos (2.0 * kPi * (double) i / (double) n);
        acc += w * (double) x[start + i] * std::polar (1.0, -2.0 * kPi * freq * (double) i / sampleRate);
        sum += w;
    }
    return 2.0 * std::abs (acc) / sum;
}

/** The loudest line beside a tone, from this distance up to 900 Hz, relative to it: what moves in steps leaves some there. */
inline double besideTone (const std::vector<float>& x, size_t start, double rate, double hz, double distance)
{
    constexpr size_t size = 16384;
    const auto db = spectrumDb (x, start, size);
    double tone = -300.0, beside = -300.0;
    for (size_t k = 0; k < db.size(); ++k)
    {
        const double away = std::abs ((double) k * rate / (double) size - hz);
        if (away < 20.0) tone = std::max (tone, db[k]);
        else if (away > distance && away < 900.0) beside = std::max (beside, db[k]);
    }
    return beside - tone;
}

/** The first sample at which two sounds differ, counted from this one on. */
inline int firstDifference (const std::vector<float>& a, const std::vector<float>& b, int start = 0)
{
    return (int) (std::mismatch (a.begin(), a.end(), b.begin(), b.end()).first - a.begin()) - start;
}
/** Between two sounds, within this part. */
inline double largestDifference (const std::vector<float>& a, const std::vector<float>& b, size_t start = 0, size_t n = (size_t) -1)
{
    n = std::min (n, a.size() - std::min (start, a.size()));
    double worst = 0.0;
    for (size_t i = 0; i < n; ++i) worst = std::max (worst, std::fabs ((double) a[start + i] - b[start + i]));
    return worst;
}

/** What a sound has kept of its full level around this sample, when nothing else is different: the position of its volume control. */
inline double gainAt (const std::vector<float>& x, const std::vector<float>& full, size_t at)
{
    double both = 0.0, power = 0.0;
    for (size_t i = at - 32; i < at + 32; ++i)
    {
        both += (double) x[i] * full[i];
        power += (double) full[i] * full[i];
    }
    return both / power;
}

/** The path is UTF-8; Windows' own fopen would read it as text in the system's old code page. */
inline FILE* openForWriting (const std::string& path)
{
   #if defined (_WIN32)
    return _wfopen (std::filesystem::path (std::u8string (path.begin(), path.end())).c_str(), L"wb");
   #else
    return std::fopen (path.c_str(), "wb");
   #endif
}

/** 32-bit float stereo WAV. Returns false on I/O error. */
inline bool writeWav (const std::string& path, const std::vector<float>& l, const std::vector<float>& r, int sampleRate)
{
    FILE* f = openForWriting (path);
    if (f == nullptr) return false;
    const uint32_t frames = (uint32_t) std::min (l.size(), r.size()), dataBytes = frames * 8;
    auto u32 = [f] (uint32_t v) { std::fwrite (&v, 4, 1, f); };
    auto u16 = [f] (uint16_t v) { std::fwrite (&v, 2, 1, f); };
    std::fwrite ("RIFF", 1, 4, f); u32 (36 + dataBytes); std::fwrite ("WAVEfmt ", 1, 8, f);
    u32 (16); u16 (3); u16 (2); u32 ((uint32_t) sampleRate); u32 ((uint32_t) sampleRate * 8); u16 (8); u16 (32);
    std::fwrite ("data", 1, 4, f); u32 (dataBytes);
    for (uint32_t i = 0; i < frames; ++i) { const float s[2] { l[i], r[i] }; std::fwrite (s, 4, 2, f); }
    return std::fclose (f) == 0;
}
} // namespace analysis
