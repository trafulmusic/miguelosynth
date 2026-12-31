// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt
// Miguelo Synth — band-limited single-cycle waveforms, built once and shared by all oscillators.
//
// A table stores one period as cubic polynomials, one per node, fitted by least squares to the exact
// Fourier series of the waveform. Reading it takes one aligned load and three multiply-adds per sample,
// less than interpolating stored samples, and the strongest false partial stays more than 100 dB below
// the fundamental.
//
// The ideal waveforms run from -1 to 1; what is stored is free of DC, which moves the narrow pulses down.
//   Saw           rises through zero at phase 0 and drops in the middle of the period
//   Triangle, Sine   rise through zero at phase 0, too
//   Pulse, HalfPulse, QuarterPulse   are low for the first 1/2, 1/4, 1/8 of the period
//   TriSaw        falls from 1 to 0 in the first half and rises from -1 to 0 in the second
//   Banana        traces the outline of a banana. As loud as the saw, in step with it
// It matters where they start and which way up they are: retriggered oscillators add up or cancel. The
// pulses work against the others.
#pragma once

#include "Types.h"

#include <array>
#include <vector>

namespace miguelo
{

/** One period. The node is phase >> shift and x the remaining low bits of the 32-bit phase, as a plain
    integer: value = c0 + x (c1 + x (c2 + x c3)), where c0..c3 are the four floats of the node. */
struct Wavetable
{
    const float* nodes = nullptr; // nullptr = silence
    int shift = 0;
};

/** The jumps of a waveform. */
struct WaveSteps
{
    struct Step { uint32_t phase = 0; float height = 0.0f; };
    std::array<Step, 2> step {};
    int count = 0;
};

class WaveBank
{
public:
    static constexpr int kMaxHarmonics = 2048; // of the largest table

    WaveBank();
    WaveBank (const WaveBank&) = delete;
    WaveBank& operator= (const WaveBank&) = delete;

    /** The richest level whose harmonics all fit within the given number (>= 0). Level 0 has no limit:
        there the waveforms with jumps are ideal straight lines, to be completed with stepCorrection(). */
    int levelFor (float harmonicsAllowed) const
    {
        return levels[(size_t) std::min ((float) (kMaxHarmonics + 1), harmonicsAllowed)];
    }

    /** Not for Wave::Noise. */
    const Wavetable& table (Wave wave, int level) const { return tables[(size_t) wave][(size_t) level]; }
    const WaveSteps& steps (Wave wave) const            { return waveSteps[(size_t) wave]; }

    /** What has to be added to an ideal unit step at time 0 to band-limit it. The time is in cycles of the
        highest partial allowed; the correction is zero from kStepReach on. */
    float stepCorrection (float time) const
    {
        const float x = std::fabs (time) * (float) kStepResolution;
        if (x >= (float) (kStepReach * kStepResolution)) return 0.0f;
        const auto i = (size_t) x;
        const float y = lerp (stepTail[i], stepTail[i + 1], x - (float) i);
        return time < 0.0f ? y : -y;
    }

    static constexpr int kStepReach = 17;

private:
    static constexpr int kStepResolution = 128; // points per cycle

    std::vector<std::vector<float>> storage;
    std::array<std::vector<Wavetable>, (size_t) Wave::Count> tables; // by level
    std::array<WaveSteps, (size_t) Wave::Count> waveSteps {};
    std::array<uint8_t, (size_t) kMaxHarmonics + 2> levels {};       // by number of harmonics allowed
    std::vector<float> stepTail;
};

} // namespace miguelo
