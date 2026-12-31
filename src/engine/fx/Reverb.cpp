// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt

#include "Reverb.h"

namespace miguelo
{
namespace
{
constexpr float kMaxPredelayMs = 200.0f;
constexpr float kSmoothingMs = 20.0f, kLossSmoothingMs = 50.0f;     // the losses act on a loud tail: they move gently

constexpr float kTurnMs = 28.8f;            // mean length of a turn; they are spread evenly between 16 and 43 ms
constexpr float kMostDamping = 0.4f;        // pole of the low-pass at 44.1 kHz

// Amplitude of the sixteen inputs of the network. The two matrices before them have a gain of 4 each.
constexpr float kInputGain = 0.0571f / 16.0f;

// Delays in ms. The taps of turn n are spread like the arrivals after n turns and a series of all-passes with 52 ms
// in total, which makes the sound build up slowly. The rest is chance: these are the best of 800 random sets, with
// the steadiest build-up and decay, the most even spectrum in third octaves, the fewest strong peaks in the tail
// and the least in common between left and right.
constexpr float kSpreadMs[16]
{
    1.48f, 4.84f, 1.63f, 4.28f, 1.00f, 3.01f, 0.70f, 4.65f, 3.69f, 0.50f, 2.03f, 3.41f, 2.47f, 4.01f, 0.13f, 2.76f
};
constexpr float kDiffuserMs[16]
{
    16.5f, 3.8f, 23.5f, 34.0f, 6.9f, 27.0f, 36.9f, 11.3f, 39.1f, 29.9f, 19.4f, 12.9f, 20.6f, 30.2f, 1.8f, 8.8f
};
constexpr float kEarlyMs[4][16]
{
    { 32.6f, 86.7f, 49.3f, 22.6f, 82.0f, 27.5f, 52.6f, 47.8f, 38.0f, 14.0f, 59.1f, 69.8f, 14.9f, 41.2f, 36.5f, 63.3f },
    { 63.6f, 86.8f, 76.8f, 97.0f, 47.6f, 121.8f, 89.0f, 73.5f, 69.7f, 117.4f, 53.4f, 37.8f, 59.6f, 81.4f, 100.6f, 33.8f },
    { 111.2f, 114.5f, 129.9f, 98.8f, 65.2f, 137.0f, 175.1f, 106.2f, 49.4f, 80.7f, 84.6f, 140.4f, 93.0f, 74.0f, 121.2f, 100.5f },
    { 122.7f, 150.9f, 177.6f, 185.3f, 199.4f, 82.4f, 111.9f, 93.4f, 119.5f, 105.8f, 136.2f, 64.2f, 142.0f, 169.9f, 133.6f, 158.7f }
};
constexpr float kLateMs[16]
{
    89.1f, 132.5f, 145.4f, 74.7f, 114.6f, 159.0f, 166.1f, 104.7f, 83.5f, 122.6f, 78.7f, 98.3f, 65.1f, 119.8f, 139.1f, 149.9f
};

// Slow, small and different for every line: breaks up the resonances of the tail, yet a held note stays within
// a few cents.
constexpr float kModulationMs = 0.3f;

constexpr float kSilence = 1.0e-9f;

/** Gain of one turn at low frequencies. */
float gainPerTurn (float size) { return 0.998f * 7.0f * size / (1.0f + 6.0f * size); }

/** Pole p of the low-pass y = (1 - p) x + p y'. Its power loss is 1 + (n^2 - 1) sin^2 (pi f / fs), where n is the loss
    at half the sample rate. The pole is 0.4 damp at 44.1 kHz; other rates get the one with the same loss at 10 kHz. */
float polePerTurn (float damp, float sampleRate)
{
    auto sine = [] (float rate) { return std::sin (kPi * std::min (0.5f, 10000.0f / rate)); };
    const float pole = kMostDamping * damp, nyquistLoss = (1.0f + pole) / (1.0f - pole), ratio = sine (44100.0f) / sine (sampleRate);
    const float loss = std::sqrt (1.0f + (nyquistLoss * nyquistLoss - 1.0f) * ratio * ratio);
    return (loss - 1.0f) / (loss + 1.0f);
}

/** Two parabolas, close to a sine; phase from -1 to 1. */
MIGUELO_INLINE f32x4 slowWave (f32x4 phase) { return 4.0f * phase * (f32x4::set1 (1.0f) - abs (phase)); }

/** Four-point Hadamard transform: sums and differences. */
MIGUELO_INLINE void butterfly (f32x4& a, f32x4& b, f32x4& c, f32x4& d)
{
    const f32x4 s0 = a + b, d0 = a - b, s1 = c + d, d1 = c - d;
    a = s0 + s1;
    b = d0 + d1;
    c = s0 - s1;
    d = d0 - d1;
}
} // namespace

//==============================================================================
void Reverb::BlockDelay::prepare (int maxDelay)
{
    size = maxDelay + kBlock + 8;       // 8: reach of the interpolation
    memory.assign ((size_t) (size + kBlock + 8), 0.0f);
    clear();
}

void Reverb::BlockDelay::clear()
{
    // Wiping megabytes would stall the audio thread. Counting what has been written since does the same.
    position = 4;
    age = 0;
    for (int i = 0; i < position; ++i) memory[(size_t) i] = memory[(size_t) (size + i)] = 0.0f;     // for the interpolation
}

void Reverb::BlockDelay::advance()
{
    float* const m = memory.data();
    const int end = position + kBlock, copies = kBlock + 8;
    if (end > size)               std::copy (m + size, m + end, m);
    else if (position < copies)   std::copy (m + position, m + std::min (end, copies), m + size + position);
    position = end >= size ? end - size : end;
    age = std::min (age + kBlock, size);
}

const float* Reverb::BlockDelay::read (int delay, Samples& scratch) const
{
    const float* const in = pointerTo (delay);
    if (delay <= age) return in;
    const int blank = std::min (kBlock, delay - age);
    std::fill (scratch.data(), scratch.data() + blank, 0.0f);
    std::copy (in + blank, in + kBlock, scratch.data() + blank);
    return scratch.data();
}

void Reverb::BlockDelay::readMoving (float delay, float slope, Samples& out) const
{
    // Over one block the delay moves by a small fraction of a sample, so one integer part serves all of it
    const int whole = (int) (delay + slope * (0.5f * (float) kBlock));
    const float* const in = pointerTo (whole + 2);
    const f32x4 half = f32x4::set1 (0.5f), step = f32x4::set1 (4.0f * slope);
    f32x4 f = f32x4::set1 (delay - (float) whole) + f32x4::set (0.0f, 1.0f, 2.0f, 3.0f) * slope;
    for (int t = 0; t < kBlock; t += 4)
    {
        // Hermite: b and c are the neighbours, a the sample after b, d the one before c
        const f32x4 d = f32x4::load (in + t), c = f32x4::load (in + t + 1), b = f32x4::load (in + t + 2), a = f32x4::load (in + t + 3);
        const f32x4 rise = c - b, slopeB = (c - a) * half, slopeC = (d - b) * half;
        const f32x4 c3 = slopeB + slopeC - (rise + rise);
        const f32x4 c2 = rise - slopeB - c3;
        mulAdd (mulAdd (mulAdd (c3, f, c2), f, slopeB), f, b).store (out.data() + t);
        f += step;
    }
    if (whole > age) std::fill (out.data(), out.data() + std::min (kBlock, whole - age), 0.0f);
}

void Reverb::Ramp::startBlock (float approach)
{
    value += step * (float) kBlock;
    const float distance = target - value;
    const bool settled = std::abs (distance) < 1.0e-5f;
    if (settled) value = target;
    step = settled ? 0.0f : distance * approach / (float) kBlock;
}

//==============================================================================
void Reverb::prepare (double newSampleRate)
{
    sampleRate = (float) newSampleRate;
    const float perMs = 0.001f * sampleRate;
    fade.prepare (newSampleRate);
    smoothing = 1.0f - std::exp (-(float) kBlock / (kSmoothingMs * perMs));
    lossSmoothing = 1.0f - std::exp (-(float) kBlock / (kLossSmoothingMs * perMs));
    inputLowCoeff = 1.0f - std::exp (-2.0f * kPi * 10.0f / sampleRate);

    auto samples = [perMs] (float ms) { return (int) std::lround (ms * perMs); };
    blocksPerFade = std::max (1, samples (kSmoothingMs) / kBlock);
    predelay.prepare (samples (kMaxPredelayMs) + kBlock);

    int longest = 0;
    for (size_t i = 0; i < kLines; ++i)
    {
        spreadDelay[i] = samples (kSpreadMs[i]);
        longest = std::max (longest, spreadDelay[i]);
        diffuserDelay[i] = samples (kDiffuserMs[i]);
        diffuser[i].prepare (diffuserDelay[i] + kBlock);
        lateDelay[i] = samples (kLateMs[i]);
        lateLines[i].prepare (lateDelay[i] + samples (kModulationMs) + 1);
    }
    spread.prepare (longest + kBlock);

    // Every turn listens to other lines than the one before, so that no line repeats itself. The block that it takes
    // to compute the wet signal is made up for here.
    for (size_t turn = 0; turn < kTurns; ++turn)
        for (size_t i = 0; i < kLines; ++i) earlyDelay[turn][i] = samples (kEarlyMs[turn][i]) - kBlock;
    for (size_t line = 0; line < kLines; ++line)
    {
        int furthest = 0;
        for (size_t turn = 0; turn < kTurns; ++turn)
            for (size_t i = 0; i < kLines; ++i)
                if ((i + 5 * turn) % kLines == line) furthest = std::max (furthest, earlyDelay[turn][i]);
        earlyLines[line].prepare (furthest + kBlock);
    }

    for (size_t line = 0; line < kLines; line += 4)
    {
        float step[4];
        for (size_t i = 0; i < 4; ++i)
        {
            const float rateHz = 0.19f + 0.031f * (float) ((7 * (line + i)) % kLines);
            step[i] = 2.0f * rateHz * (float) kBlock / sampleRate;
        }
        lfoStep[line / 4] = f32x4::load (step);
    }
    reset();
}

void Reverb::reset()
{
    fade.reset();
    clear();
    for (size_t line = 0; line < kLines; line += 4)
    {
        float phase[4];
        for (size_t i = 0; i < 4; ++i) phase[i] = 2.0f * std::fmod (0.6180339887f * (float) (line + i), 1.0f) - 1.0f;    // golden ratio: all different
        lfoPhase[line / 4] = f32x4::load (phase);
        lfoValue[line / 4] = slowWave (lfoPhase[line / 4]);
    }
}

void Reverb::clear()
{
    predelay.clear();
    spread.clear();
    for (auto* lines : { &diffuser, &earlyLines, &lateLines })
        for (auto& line : *lines) line.clear();
    for (auto& turn : lossState) turn.fill (f32x4::zero());
    inputLow = 0.0f;
    for (auto& o : output) o.fill (0.0f);
    filled = silentSamples = 0;
    running = false;
}

float Reverb::decaySeconds (float size)
{
    const float gain = gainPerTurn (std::clamp (size, 0.0f, 1.0f));
    return gain > 0.0f ? 0.001f * kTurnMs * -3.0f / std::log10 (gain) : 0.0f;
}

void Reverb::setTargets (const ReverbSettings& s)
{
    auto unit = [] (float x) { return std::clamp (x, 0.0f, 1.0f); };
    dry.target = std::cos (0.5f * kPi * unit (s.mix));
    mid.target = 1.0f - dry.target;
    side.target = mid.target * unit (s.width);
    turnGain.target = gainPerTurn (unit (s.size));
    turnPole.target = polePerTurn (unit (s.damp), sampleRate);
    // Fractions are cut off; the hundredth makes up for the rounding of the ms
    wantedPredelay = (int) (0.001 * (double) std::clamp (s.predelayMs, 0.0f, kMaxPredelayMs) * (double) sampleRate + 0.01);

    if (running) return;
    running = true;
    for (auto* r : { &dry, &mid, &side, &turnGain, &turnPole }) r->snap();
    predelaySamples = nextPredelay = wantedPredelay;
}

//==============================================================================
void Reverb::process (float* left, float* right, int n, const ReverbSettings& settings)
{
    if (! fade.begin (settings.on))
    {
        if (running) clear();
        return;
    }
    const bool silent = isSilent (left, n) && isSilent (right, n);
    if (silent && (float) silentSamples > sampleRate) clear();      // nothing takes a second to come out
    if (silent && ! running)
    {
        fade.reset();       // nothing to hear: the next sound finds the effect fully on
        return;
    }
    setTargets (settings);

    while (n > 0)
    {
        if (filled == 0)
        {
            for (auto* r : { &dry, &mid, &side }) r->startBlock (smoothing);
            for (auto* r : { &turnGain, &turnPole }) r->startBlock (lossSmoothing);
        }
        const int now = std::min (n, kBlock - filled);
        exchange (left, right, now);
        filled += now;
        left += now;
        right += now;
        n -= now;
        if (filled < kBlock) continue;
        filled = 0;
        renderBlock();
    }
    if (! silent) silentSamples = 0;
}

/** Collects the input and mixes in the wet signal of the block before. */
void Reverb::exchange (float* left, float* right, int n)
{
    const int first = filled;
    Samples amount;
    for (int t = 0; t < n; ++t) amount[(size_t) t] = fade.next();
    for (int t = 0; t < n; ++t)
    {
        const auto i = (size_t) t, at = (size_t) (first + t);
        input[at] = amount[i] * 0.5f * (left[t] + right[t]);        // a sound cut off at its beginning would click in every echo
        const float m = mid.at (first + t) * output[0][at], s = side.at (first + t) * output[1][at], dryChange = dry.at (first + t) - 1.0f;
        left[t] += amount[i] * (dryChange * left[t] + m + s);
        right[t] += amount[i] * (dryChange * right[t] + m - s);
    }
}

void Reverb::renderBlock()
{
    diffuse();
    std::array<LineBlock, kTurns> earlyScratch;
    std::array<Signals, kTurns> early;
    for (size_t turn = 0; turn < kTurns; ++turn)
        for (size_t i = 0; i < kLines; ++i)
            early[turn][i] = earlyLines[(i + 5 * turn) % kLines].read (earlyDelay[turn][i] + kBlock, earlyScratch[turn][i]);

    LineBlock lateScratch, half;
    f32x4 taps[kGroups][kBlock];
    const Signals late = readNetwork (lateScratch);
    for (size_t g = 0; g < kGroups; ++g) recirculate (g, late, early, taps[g], half);
    for (size_t i = 0; i < 4; ++i)      // second half of the feedback matrix
        butterflies<false> ({ half[i].data(), half[i + 4].data(), half[i + 8].data(), half[i + 12].data() },
                            { lateLines[i].writePointer(), lateLines[i + 4].writePointer(), lateLines[i + 8].writePointer(), lateLines[i + 12].writePointer() });
    for (auto& line : lateLines) line.advance();

    // The signs of the sixteen lines are + + + - within each group; the groups are added as + + + - for the left
    // and + - + + for the right output. The two sets are orthogonal, hence unrelated signals. Both are bent
    // sequences: they share only a sixteenth of their energy with any row of the matrix. A plain row would send
    // the whole output into a single line, to be heard again as an echo.
    f32x4 loudest = f32x4::zero();
    for (int t = 0; t < kBlock; t += 4)
    {
        f32x4 both[4], opposite[4];
        for (int i = 0; i < 4; ++i)
        {
            both[i] = taps[0][t + i] + taps[2][t + i];
            opposite[i] = taps[1][t + i] - taps[3][t + i];
        }
        transpose (both[0], both[1], both[2], both[3]);
        transpose (opposite[0], opposite[1], opposite[2], opposite[3]);
        const f32x4 m = both[0] + both[1] + both[2] - both[3], s = opposite[0] + opposite[1] + opposite[2] - opposite[3];
        m.store (output[0].data() + t);
        s.store (output[1].data() + t);
        loudest = max (loudest, max (abs (m), abs (s)));
    }
    float peaks[4];
    loudest.store (peaks);
    silentSamples = *std::max_element (peaks, peaks + 4) < kSilence ? silentSamples + kBlock : 0;
}

/** Crossfades to a new predelay; one that changes meanwhile waits for the next round. */
void Reverb::readPredelay (float* out)
{
    Samples a, b;
    const float* const from = predelay.read (predelaySamples + kBlock, a);
    if (predelaySamples == nextPredelay)
    {
        std::copy (from, from + kBlock, out);
        nextPredelay = wantedPredelay;
        fadeBlock = 0;
        return;
    }
    const float* const to = predelay.read (nextPredelay + kBlock, b);
    const float step = 1.0f / (float) (blocksPerFade * kBlock), start = step * (float) (fadeBlock * kBlock);
    for (int t = 0; t < kBlock; ++t) out[t] = lerp (from[t], to[t], start + step * (float) t);
    if (++fadeBlock == blocksPerFade) predelaySamples = nextPredelay;
}

/** Spreads the input over sixteen lines; each of the two stages multiplies the number of echoes by sixteen. */
void Reverb::diffuse()
{
    // An offset would build up in the network: the slope below 10 Hz takes it away
    float* const in = predelay.writePointer();
    for (size_t t = 0; t < (size_t) kBlock; ++t)
    {
        inputLow += inputLowCoeff * (input[t] - inputLow);
        in[t] = kInputGain * (input[t] - inputLow);
    }
    predelay.advance();
    readPredelay (spread.writePointer());
    spread.advance();

    LineBlock scratch;
    Signals signals;
    for (size_t i = 0; i < kLines; ++i) signals[i] = spread.read (spreadDelay[i] + kBlock, scratch[i]);
    mix<true> (signals, diffuser);
    for (size_t i = 0; i < kLines; ++i) signals[i] = diffuser[i].read (diffuserDelay[i] + kBlock, scratch[i]);
    mix<false> (signals, earlyLines);
}

/** Four-point Hadamard transform of four lines. bent: with the last input negated. */
template <bool bent>
void Reverb::butterflies (const std::array<const float*, 4>& in, const std::array<float*, 4>& out)
{
    for (int t = 0; t < kBlock; t += 4)
    {
        f32x4 a = f32x4::load (in[0] + t), b = f32x4::load (in[1] + t), c = f32x4::load (in[2] + t), d = f32x4::load (in[3] + t);
        if constexpr (bent) d = f32x4::zero() - d;
        butterfly (a, b, c, d);
        a.store (out[0] + t);
        b.store (out[1] + t);
        c.store (out[2] + t);
        d.store (out[3] + t);
    }
}

/** Sixteen-point Hadamard transform into the next lines. Copies of one signal need the bent one: it spreads them
    evenly over all lines, where the plain one would add them up in the first. */
template <bool bent>
void Reverb::mix (const Signals& in, std::array<BlockDelay, kLines>& out)
{
    LineBlock half;
    for (size_t i = 0; i < kLines; i += 4)
        butterflies<bent> ({ in[i], in[i + 1], in[i + 2], in[i + 3] }, { half[i].data(), half[i + 1].data(), half[i + 2].data(), half[i + 3].data() });
    for (size_t i = 0; i < 4; ++i)
        butterflies<bent> ({ half[i].data(), half[i + 4].data(), half[i + 8].data(), half[i + 12].data() },
                           { out[i].writePointer(), out[i + 4].writePointer(), out[i + 8].writePointer(), out[i + 12].writePointer() });
    for (auto& line : out) line.advance();
}

Reverb::Signals Reverb::readNetwork (LineBlock& scratch)
{
    Signals signals;
    const f32x4 one = f32x4::set1 (1.0f), two = f32x4::set1 (2.0f);
    const float depth = 0.001f * kModulationMs * sampleRate;
    for (size_t g = 0; g < kGroups; ++g)
    {
        const f32x4 phase = lfoPhase[g] + lfoStep[g];
        lfoPhase[g] = select (phase > one, phase - two, phase);
        const f32x4 wave = slowWave (lfoPhase[g]);
        float offset[4], slope[4];
        (lfoValue[g] * depth).store (offset);
        ((wave - lfoValue[g]) * (depth / (float) kBlock)).store (slope);
        lfoValue[g] = wave;
        for (size_t i = 0; i < 4; ++i)
        {
            const size_t line = 4 * g + i;
            lateLines[line].readMoving ((float) lateDelay[line] + offset[i], slope[i], scratch[line]);
            signals[line] = scratch[line].data();
        }
    }
    return signals;
}

/** What happens to four lines between their ends and the feedback matrix. */
void Reverb::recirculate (size_t group, const Signals& late, const std::array<Signals, kTurns>& early, f32x4* taps, LineBlock& out)
{
    const size_t first = 4 * group;
    const f32x4 quarter = f32x4::set1 (0.25f);      // the matrix has a gain of 4
    f32x4 state[kTurns];
    for (size_t turn = 0; turn < kTurns; ++turn) state[turn] = lossState[turn][group];
    for (int t = 0; t < kBlock; t += 4)
    {
        const f32x4 pole = f32x4::set1 (turnPole.at (t)), gain = f32x4::set1 (turnGain.at (t) * (1.0f - turnPole.at (t)));
        f32x4 x[4];
        for (size_t i = 0; i < 4; ++i) x[i] = quarter * f32x4::load (late[first + i] + t);
        transpose (x[0], x[1], x[2], x[3]);
        for (size_t turn = kTurns; turn-- > 0;)
        {
            f32x4 e[4], y = state[turn];
            for (size_t i = 0; i < 4; ++i) e[i] = f32x4::load (early[turn][first + i] + t);
            transpose (e[0], e[1], e[2], e[3]);
            for (size_t i = 0; i < 4; ++i)
            {
                y = gain * x[i] + pole * y;
                x[i] = y + e[i];
            }
            state[turn] = y;
        }
        for (int i = 0; i < 4; ++i) taps[t + i] = x[i];
        transpose (x[0], x[1], x[2], x[3]);
        butterfly (x[0], x[1], x[2], x[3]);     // first half of the feedback matrix
        for (size_t i = 0; i < 4; ++i) x[i].store (out[first + i].data() + t);
    }
    for (size_t turn = 0; turn < kTurns; ++turn) lossState[turn][group] = state[turn];
}

} // namespace miguelo
