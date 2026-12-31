// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt
// Miguelo Synth — small building blocks shared by the effects.
#pragma once

#include "../Types.h"

#include <vector>

namespace miguelo
{

/** Nothing to hear. Not "all zero": filters before can hold on to 1e-35 for ever, because the CPU flushes what is smaller. */
inline bool isSilent (const float* x, int n)
{
    return std::all_of (x, x + n, [] (float v) { return std::fabs (v) < 1.0e-9f; });
}

/** Click-free on/off switch. Usage:
        if (! fade.begin (settings.on)) { clear state once; return; }      // fully off: costs nothing
        ... out = dry + fade.next() * (processed - dry); */
class FxFade
{
public:
    void prepare (double sampleRate) { step = (float) (1.0 / (0.01 * sampleRate)); reset(); }
    void reset() { snap = true; }

    /** Start of a block. Returns false when the effect is completely off. */
    bool begin (bool on)
    {
        target = on ? 1.0f : 0.0f;
        if (snap) gain = target;
        snap = false;
        return on || gain > 0.0f;
    }
    float next()
    {
        gain = target > gain ? std::min (gain + step, target) : std::max (gain - step, target);
        return gain;
    }

private:
    float gain = 0.0f, target = 0.0f, step = 1.0f;
    bool snap = true;
};

/** Ring buffer with integer and fractional reads. read (0) is the sample pushed last. */
class DelayLine
{
public:
    /** Allocates room for delays up to maxDelay samples. */
    void prepare (int maxDelay)
    {
        int size = 16;
        while (size < maxDelay + 8) size *= 2;
        buffer.assign ((size_t) size, 0.0f);
        mask = size - 1;
        pos = 0;
    }
    void clear() { std::fill (buffer.begin(), buffer.end(), 0.0f); }

    void push (float x)
    {
        pos = (pos + 1) & mask;
        buffer[(size_t) pos] = x;
    }
    float read (int delay) const { return buffer[(size_t) ((pos - delay) & mask)]; }

    /** Four-point Hermite interpolation, delay >= 1. */
    float readFractional (float delay) const
    {
        const int i = (int) delay;
        const float f = delay - (float) i;
        const float a = read (i - 1), b = read (i), c = read (i + 1), d = read (i + 2);
        const float c1 = 0.5f * (c - a), c2 = a - 2.5f * b + 2.0f * c - 0.5f * d, c3 = 0.5f * (d - a) + 1.5f * (b - c);
        return ((c3 * f + c2) * f + c1) * f + b;
    }

private:
    std::vector<float> buffer { std::vector<float> (16, 0.0f) };
    int mask = 15, pos = 0;
};

} // namespace miguelo
