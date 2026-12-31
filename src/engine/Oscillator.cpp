// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt

#include "Oscillator.h"
#include "Wavetables.h"

#include <atomic>
#include <utility>

namespace miguelo
{
namespace
{
std::atomic<const WaveBank*> sharedBank { nullptr };

constexpr float kFadeSeconds = 0.006f;
constexpr float kMaxSpeed = 0.4999f; // cycles per sample; beyond the highest partial, so already silent
constexpr float kDetuneRange = 0.0298f; // of the outermost voices at full detune, times the number of voices
constexpr double kNoiseLevel = 3.2;  // of a noise with the peak level of the other waves
constexpr float kNarrowest = 0.01f;  // of all pulses, in periods

/** Offsets of the evenly spaced voices relative to the outermost ones, by number of voices: first the
    centre voice of an odd number, then left, right, left, right... Both sides get sharp and flat voices. */
alignas (16) constexpr float kOffsets[kMaxUnison + 1][kMaxUnison]
{
    {},
    { 0.0f },
    { -1.0f, 1.0f },
    { 0.0f, -1.0f, 1.0f },
    { -1.0f, -1.0f / 3, 1.0f / 3, 1.0f },
    { 0.0f, -1.0f, -0.5f, 0.5f, 1.0f },
    { -1.0f, -0.6f, 0.2f, -0.2f, 0.6f, 1.0f },
    { 0.0f, -1.0f, -2.0f / 3, -1.0f / 3, 1.0f / 3, 2.0f / 3, 1.0f },
    { -1.0f, -5.0f / 7, -1.0f / 7, -3.0f / 7, 3.0f / 7, 1.0f / 7, 5.0f / 7, 1.0f }
};

//==============================================================================
/** How much faster or slower a voice of the unison runs: 1 + x above the centre and 1 / (1 - x) below, so
    that both sides are equally far away from it. */
f32x4 detuneRatio (f32x4 x)
{
    const f32x4 one = f32x4::set1 (1.0f), up = one + abs (x);
    return select (x < f32x4::zero(), one / up, up);
}

/** The part of its period that a pulse is low, as it is in the tables and with the width. 0 for other waves. */
float storedLow (Wave wave) { return wave == Wave::Pulse ? 0.5f : wave == Wave::HalfPulse ? 0.25f : wave == Wave::QuarterPulse ? 0.125f : 0.0f; }
float lowPart (Wave wave, float width)
{
    const float stored = storedLow (wave);
    return stored > 0.0f ? std::clamp (stored * (1.0f + width), kNarrowest, 1.0f - kNarrowest) : 0.0f;
}

/** Cycles as a wrapping 32-bit phase. */
uint32_t toPhase (float cycles) { return (uint32_t) (int64_t) ((double) cycles * 4294967296.0); }

/** The same for speeds, which stay within half a cycle per sample. */
u32x4 toPhase (f32x4 cycles)
{
    const f32x4 x = cycles * 4294967296.0f;
#if MIGUELO_SSE2
    return { _mm_cvttps_epi32 (x.v) };
#elif MIGUELO_NEON
    return { vreinterpretq_u32_s32 (vcvtq_s32_f32 (x.v)) };
#else
    u32x4 r;
    for (int i = 0; i < 4; ++i) r.v[i] = (uint32_t) (int32_t) x.v[i];
    return r;
#endif
}

/** Phase of a voice from sample to sample; the step to the next sample grows linearly. */
struct PhaseRamp
{
    uint32_t start, step, growth;
    uint32_t at (uint32_t i) const { return start + i * step + i * (i - 1) / 2 * growth; }
};

//==============================================================================
/** Four integers, lane by lane. Loading them from an array would have to wait for its stores. */
MIGUELO_INLINE u32x4 lanes (uint32_t a, uint32_t b, uint32_t c, uint32_t d)
{
#if MIGUELO_SSE2
    return { _mm_setr_epi32 ((int) a, (int) b, (int) c, (int) d) };
#else
    const uint32_t t[4] { a, b, c, d };
    return u32x4::load (t);
#endif
}

/** transpose() using only the shuffle that recent Intel cores run two of per cycle. */
MIGUELO_INLINE void rowsToColumns (f32x4& a, f32x4& b, f32x4& c, f32x4& d)
{
#if MIGUELO_SSE2
    const __m128 ab02 = _mm_shuffle_ps (a.v, b.v, 0x88), ab13 = _mm_shuffle_ps (a.v, b.v, 0xdd);
    const __m128 cd02 = _mm_shuffle_ps (c.v, d.v, 0x88), cd13 = _mm_shuffle_ps (c.v, d.v, 0xdd);
    a.v = _mm_shuffle_ps (ab02, cd02, 0x88);
    b.v = _mm_shuffle_ps (ab13, cd13, 0x88);
    c.v = _mm_shuffle_ps (ab02, cd02, 0xdd);
    d.v = _mm_shuffle_ps (ab13, cd13, 0xdd);
#else
    transpose (a, b, c, d);
#endif
}

/** Adds a stretch of a waveform, in groups of four samples (the bus has room for the last one). Looking up
    the nodes of the whole block first keeps the second loop free of integer work, which is faster than
    doing both at once. */
void addTable (const Wavetable& table, const PhaseRamp& phase, float* bus, int n)
{
    alignas (16) uint32_t node[kMaxInternalBlock];
    alignas (16) float x[kMaxInternalBlock];

    const u32x4 row = u32x4::set1 (~3u), fraction = u32x4::set1 ((1u << table.shift) - 1);
    const uint32_t s = 4 * phase.step, g = phase.growth;
    u32x4 p = lanes (phase.at (0), phase.at (1), phase.at (2), phase.at (3));
    u32x4 step = lanes (s + 6 * g, s + 10 * g, s + 14 * g, s + 18 * g);
    const u32x4 stepGrowth = u32x4::set1 (16 * g);
    for (int i = 0; i < n; i += 4)
    {
        (p.shr (table.shift - 2) & row).store (node + i);
        (p & fraction).toFloatSigned().store (x + i);
        p += step;
        step += stepGrowth;
    }
    for (int i = 0; i < n; i += 4)
    {
        f32x4 c0 = f32x4::load (table.nodes + node[i]),     c1 = f32x4::load (table.nodes + node[i + 1]);
        f32x4 c2 = f32x4::load (table.nodes + node[i + 2]), c3 = f32x4::load (table.nodes + node[i + 3]);
        rowsToColumns (c0, c1, c2, c3);
        const f32x4 t = f32x4::load (x + i);
        (f32x4::load (bus + i) + mulAdd (mulAdd (mulAdd (c3, t, c2), t, c1), t, c0)).store (bus + i);
    }
}

/** Adds a signal to one channel while its gain moves from one value to another. */
void addWithGain (const float* in, float from, float to, float* out, int n)
{
    const float slope = (to - from) / (float) n;
    f32x4 gain = f32x4::set (from, from + slope, from + 2.0f * slope, from + 3.0f * slope);
    const f32x4 step = f32x4::set1 (4.0f * slope);
    int i = 0;
    for (; i + 4 <= n; i += 4)
    {
        mulAdd (f32x4::load (in + i), gain, f32x4::load (out + i)).store (out + i);
        gain += step;
    }
    for (; i < n; ++i) out[i] += in[i] * (from + slope * (float) i);
}
} // namespace

//==============================================================================
/** Where the voices go within one block. */
struct UnisonOscillator::Path
{
    int oldLevel = 0, level = 0;               // of the wavetables
    std::array<PhaseRamp, kMaxUnison> phase;
    std::array<float, kMaxUnison> from, to;    // speeds, phase modulation included
};

/** The current block. */
struct UnisonOscillator::Motion
{
    const WaveBank& bank;
    int samples;
    double internalRate, maxPartialHz;
    Path path;

    Motion (const WaveBank& b, int n, double rate, double limit) : bank (b), samples (n), internalRate (rate), maxPartialHz (limit) {}

    int levelFor (float fastest) const { return bank.levelFor ((float) (maxPartialHz / internalRate) / fastest); }
    void addStepCorrections (const WaveSteps&, const PhaseRamp&, float from, float to, float* bus) const;
};

/** Rounds off the jumps of an ideal waveform. The slower it moves, the narrower they are in terms of its
    phase. */
void UnisonOscillator::Motion::addStepCorrections (const WaveSteps& steps, const PhaseRamp& ramp, float from, float to, float* bus) const
{
    const float limit = (float) (maxPartialHz / internalRate); // cycles per sample of the highest partial
    const float reach = std::max (std::fabs (from), std::fabs (to)) * ((float) WaveBank::kStepReach / limit + (float) samples);
    for (int s = 0; s < steps.count; ++s)
    {
        const auto& step = steps.step[(size_t) s];
        auto distance = [&] (int i) { return (float) (int32_t) (ramp.at ((uint32_t) i) - step.phase) * (1.0f / 4294967296.0f); };
        if (std::fabs (distance (0)) > reach) continue;
        for (int i = 0; i < samples; ++i)
        {
            const float now = std::max (std::fabs (lerp (from, to, (float) i / (float) samples)), 1.0e-12f);
            bus[i] += step.height * bank.stepCorrection (distance (i) * limit / now);
        }
    }
}

//==============================================================================
void UnisonOscillator::initialiseTables()
{
    static const WaveBank bank;
    sharedBank.store (&bank, std::memory_order_release);
}

void UnisonOscillator::start (bool retrigger, float startPhase, Rng& rng)
{
    for (auto& p : phase) p = retrigger ? toPhase (startPhase) : rng.nextU32();
    noise.start (rng.nextU32());
    layer.voices = oldLayer.voices = 0;
    fade = 1.0f;
    firstBlock = true;
    moving = false;
}

void UnisonOscillator::process (const OscBlock& b, float* outL, float* outR, int n, double internalRate, double maxPartialHz)
{
    if (b.voices == 0 && layer.voices == 0 && oldLayer.voices == 0)
    {
        firstBlock = false; // switching on later is a change like any other
        moving = false;
        return;
    }

    const Wave wave = b.voices > 0 ? b.wave : layer.wave;                  // silence has no waveform
    const int voices = wave == Wave::Noise ? std::min (b.voices, 2) : b.voices; // it has two streams
    if (fade >= 1.0f && (firstBlock || wave != layer.wave || voices != layer.voices))
    {
        if (! firstBlock)
        {
            oldLayer = layer;
            fade = 0.0f;
        }
        layer = { wave, voices, gainsFor (wave, voices, b), lowPart (wave, b.width) };
        firstBlock = false;
    }

    const Motion motion = moveVoices (b, n, internalRate, maxPartialHz);
    if (fade >= 1.0f) renderLayer (layer, b, motion, outL, outR);
    else renderFade (b, motion, outL, outR);
}

/** Smooth from sample to sample: with a gain that is straight within each block, the corners between the
    blocks would be 25 dB louder than what remains here. */
void UnisonOscillator::renderFade (const OscBlock& b, const Motion& m, float* outL, float* outR)
{
    alignas (16) float newL[kMaxInternalBlock] {}, newR[kMaxInternalBlock] {}, oldL[kMaxInternalBlock] {}, oldR[kMaxInternalBlock] {};
    renderLayer (layer, b, m, newL, newR);
    renderLayer (oldLayer, b, m, oldL, oldR);

    const float step = 1.0f / (kFadeSeconds * (float) m.internalRate);
    for (int i = 0; i < m.samples; ++i)
    {
        const float share = fade * fade * (3.0f - 2.0f * fade);
        outL[i] += lerp (oldL[i], newL[i], share);
        outR[i] += lerp (oldR[i], newR[i], share);
        fade = std::min (1.0f, fade + step);
    }
    if (fade >= 1.0f) oldLayer.voices = 0;
}

/** Advances all eight voices: working out which ones are needed would take longer, and those that join in
    later will be in step. */
UnisonOscillator::Motion UnisonOscillator::moveVoices (const OscBlock& b, int n, double internalRate, double maxPartialHz)
{
    Motion m (*sharedBank.load (std::memory_order_acquire), n, internalRate, maxPartialHz);
    Path& path = m.path;
    if (! moving) phaseMod = b.phaseMod;

    const float perSample = 1.0f / (float) n;
    const float modSpeed = (b.phaseMod - phaseMod) * perSample;
    const float centreSpeed = (float) (b.freqHz / internalRate);
    const int voices = std::max (layer.voices, oldLayer.voices);
    const float width = kDetuneRange * (float) voices * b.detune * b.detune * b.detune; // to each side
    const float* const offsets = kOffsets[voices];
    alignas (16) uint32_t mean[kMaxUnison], growth[kMaxUnison]; // step of the phase and its change per sample
    alignas (16) float fastest[4];
    f32x4 fast = f32x4::zero();
    for (size_t v = 0; v < kMaxUnison; v += 4)
    {
        const f32x4 to = min (f32x4::set1 (kMaxSpeed), centreSpeed * detuneRatio (width * f32x4::load (offsets + v)));
        const f32x4 from = moving ? f32x4::load (&speed[v]) : to;
        const f32x4 change = (to - from) * perSample, mod = f32x4::set1 (modSpeed);
        toPhase (from + change * (0.5f * (float) (n + 1))).store (mean + v);
        toPhase (change).store (growth + v);
        (from + mod).store (&path.from[v]);
        (to + mod).store (&path.to[v]);
        fast = max (fast, max (abs (from + mod), abs (to + mod)));
        to.store (&speed[v]);
    }
    fast.store (fastest);

    const uint32_t modStart = toPhase (phaseMod), modStep = toPhase (modSpeed);
    for (size_t v = 0; v < kMaxUnison; ++v)
    {
        const int32_t halfway = (int32_t) growth[v] * (n - 1) / 2;
        const PhaseRamp ramp { phase[v], mean[v] - (uint32_t) halfway, growth[v] };
        path.phase[v] = { ramp.start + modStart, ramp.step + modStep, ramp.growth };
        phase[v] = ramp.at ((uint32_t) n);
    }
    phaseMod = b.phaseMod;

    path.level = m.levelFor (std::max ({ fastest[0], fastest[1], fastest[2], fastest[3] }));
    path.oldLevel = moving ? tableLevel : path.level;
    tableLevel = path.level;
    moving = true;
    return m;
}

UnisonOscillator::GroupGains UnisonOscillator::gainsFor (Wave wave, int voices, const OscBlock& b)
{
    const float share = 1.0f / (float) std::max (1, voices);
    const float gain = b.gain * (wave == Wave::Noise ? share : 0.2f + 0.8f * share);
    const float l = gain * (1.0f - b.pan), r = gain * (1.0f + b.pan), near = 1.0f + b.stereo, far = 1.0f - b.stereo;
    return { ChannelGains { l, r }, { near * l, far * r }, { far * l, near * r } };
}

void UnisonOscillator::renderLayer (Layer& l, const OscBlock& b, const Motion& m, float* outL, float* outR)
{
    const GroupGains target = gainsFor (l.wave, l.voices, b);
    const float stored = storedLow (l.wave), from = std::exchange (l.low, lowPart (l.wave, b.width)), to = l.low;
    if (from == stored && to == stored && (l.edgeLevel < 0 || l.edgeLevel == m.path.oldLevel))
    {
        l.edgeLevel = -1;
        renderPath (l, l.wave, m.path, target, m, outL, outR);
    }
    else
    {
        // A pulse of any other width is made of two saws. One has the falling edges, and the other one the rising
        // edges, because it is played backwards, which turns it upside down. When the width moves, these are
        // faster or slower and need tables of their own
        Path falling = m.path, rising = m.path;
        const float slope = (to - from) / (float) m.samples;
        float fastest = 0.0f;
        for (size_t v = 0; v < (size_t) l.voices; ++v)
        {
            PhaseRamp& p = falling.phase[v];
            p.start += 0x80000000u;
            rising.phase[v] = { toPhase (from) - p.start, toPhase (slope) - p.step, 0u - p.growth };
            rising.from[v] = slope - falling.from[v];
            rising.to[v] = slope - falling.to[v];
            fastest = std::max ({ fastest, std::fabs (rising.from[v]), std::fabs (rising.to[v]) });
        }
        if (l.edgeLevel >= 0) rising.oldLevel = l.edgeLevel;
        l.edgeLevel = rising.level = m.levelFor (fastest);
        renderPath (l, Wave::Saw, falling, target, m, outL, outR);
        renderPath (l, Wave::Saw, rising, target, m, outL, outR);
    }
    l.gains = target;
}

void UnisonOscillator::renderPath (const Layer& l, Wave wave, const Path& path, const GroupGains& target, const Motion& m, float* outL, float* outR)
{
    constexpr GroupGains silence {};
    if (l.voices == 0 || (l.gains == silence && target == silence)) return;

    if (wave == Wave::Noise || m.bank.table (wave, path.oldLevel).nodes == m.bank.table (wave, path.level).nodes)
        renderVoices (l.voices, wave, path, path.level, l.gains, target, m, outL, outR);
    else
    {
        renderVoices (l.voices, wave, path, path.oldLevel, l.gains, silence, m, outL, outR);
        renderVoices (l.voices, wave, path, path.level, silence, target, m, outL, outR);
    }
}

void UnisonOscillator::renderVoices (int voices, Wave wave, const Path& path, int level, const GroupGains& from, const GroupGains& to,
                                     const Motion& m, float* outL, float* outR)
{
    const int n = m.samples;
    const bool odd = voices % 2 == 1;
    const size_t firstGroup = odd ? centre : left, endGroup = voices == 1 ? left : numGroups;
    alignas (16) float bus[numGroups][kMaxInternalBlock];

    if (wave == Wave::Noise)
        noise.render (bus[firstGroup], bus[firstGroup + 1], n, m.internalRate, m.maxPartialHz);
    else
    {
        const Wavetable& table = m.bank.table (wave, level);
        if (table.nodes == nullptr) return;
        for (size_t g = firstGroup; g < endGroup; ++g) std::fill_n (bus[g], kMaxInternalBlock, 0.0f);
        for (size_t v = 0; v < (size_t) voices; ++v)
        {
            const size_t order = odd ? v : v + 1; // centre, left, right, left...
            float* const group = bus[order == 0 ? centre : order % 2 == 1 ? left : right];
            addTable (table, path.phase[v], group, n);
            if (level == 0) m.addStepCorrections (m.bank.steps (wave), path.phase[v], path.from[v], path.to[v], group);
        }
    }
    for (size_t g = firstGroup; g < endGroup; ++g)
    {
        addWithGain (bus[g], from[g].l, to[g].l, outL, n);
        addWithGain (bus[g], from[g].r, to[g].r, outR, n);
    }
}

//==============================================================================
/** The seeds come out of a generator like the one in here. Used as they are, they would give every note the
    same noise a few samples later, and chords would sound like a flanger. */
void UnisonOscillator::NoiseSource::start (uint32_t seed)
{
    for (int i = 0; i < 2; ++i) seed = (seed ^ (seed >> 16)) * 0x45D9F3Bu;
    rng.seed (seed ^ (seed >> 16));
}

void UnisonOscillator::NoiseSource::render (float* a, float* b, int n, double internalRate, double maxPartialHz)
{
    if (rate != internalRate || limit != maxPartialHz) designFilter (internalRate, maxPartialHz);
    for (int i = 0; i < n; ++i)
    {
        const uint32_t random = rng.nextU32();
        const float x = (float) (int32_t) (random >> 16) - 32767.5f, y = (float) (int32_t) (random & 0xffffu) - 32767.5f;
        const f32x4 w = (f32x4::set (x, y, x, y) - a2 * z2) - a1 * z1;
        alignas (16) float sections[4];
        (b0 * w + b1 * z1 + b2 * z2).store (sections);
        z2 = z1;
        z1 = w;
        a[i] = direct * x + sections[0] + sections[2];
        b[i] = direct * y + sections[1] + sections[3];
    }
}

/** Elliptic low-pass of 4th order (0.1 dB ripple, 40 dB rejection) written as a sum of sections:
    0.01 + sum (r s + q) / (s^2 + c s + d), with the passband ending at s = i. The bilinear transform puts
    that point at 0.9 of the limit, so the audible spectrum is the same at every rate. */
void UnisonOscillator::NoiseSource::designFilter (double internalRate, double maxPartialHz)
{
    rate = internalRate;
    limit = maxPartialHz;
    const double w = std::tan (kPiD * std::min (0.9 * maxPartialHz / internalRate, 0.49));
    const double gain = kNoiseLevel * std::sqrt (internalRate / 44100.0) / 32768.0; // the density it has at 44.1 kHz
    struct Section { double r, q, c, d; };
    constexpr Section sections[2] { { 0.305795102, 0.985494108, 1.346122435, 0.746909976 },
                                    { -0.323504766, -0.440063805, 0.424843934, 1.290982410 } };
    float k[5][2];
    for (int i = 0; i < 2; ++i)
    {
        const auto [r, q, c, d] = sections[i];
        const double scale = 1.0 / (1.0 + w * (c + w * d));
        k[0][i] = (float) (gain * scale * w * (q * w + r));
        k[1][i] = (float) (gain * scale * w * (q * w * 2.0));
        k[2][i] = (float) (gain * scale * w * (q * w - r));
        k[3][i] = (float) (scale * 2.0 * (w * w * d - 1.0));
        k[4][i] = (float) (scale * (1.0 + w * (w * d - c)));
    }
    auto pairs = [&k] (int row) { return f32x4::set (k[row][0], k[row][0], k[row][1], k[row][1]); };
    b0 = pairs (0);
    b1 = pairs (1);
    b2 = pairs (2);
    a1 = pairs (3);
    a2 = pairs (4);
    direct = (float) (0.01 * gain);
}

} // namespace miguelo
