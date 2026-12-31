// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt
// Miguelo Synth — five stereo distortion types, 4x oversampled (2x at host rates from 88.2 kHz up).
//
//     band limiter -> 4x up -> shaper -> dry / wet mix -> 4x down -> DC blocker
//
// Levels are relative to a full-scale oscillator (peak 1 = 0 dBFS on the bus of the voices), a = amount 0..1.
//
//   Overdrive  (v + v^2) / (1 + v + v^2) for v > 0, odd; soft, close to tanh
//   Foldback   v / (1 + v^2 / 4): peaks at v = 2, then falls
//   Clip       v limited to +-1, exactly linear below
//              v = input * (1 + 200 a^3) / 4, output gain (1 + 3 (1 - a)^4) / sqrt 2
//   Decimate   ideal sample and hold at 88.2 kHz / 2^(12 a)
//   BitCrush   uniform quantiser with steps of 64/3 / 2^(12.5 - 10 a)
//
// The three curves thus bend (v = 1) at +12 dBFS without any amount, at -16 dBFS in the middle and at
// -34 dBFS at full amount, below a ceiling of +9, -1.5 and -3 dBFS. Without any amount every type is
// just 3 dB quieter than the dry signal. Wet and dry are mixed linearly and go through the same filters,
// so no mix combs. Both come out about 8 samples late, and without DC. What cannot be heard stays out, because Decimate
// would turn it into something that can.
#pragma once

#include "../Decimator.h"
#include "FxCommon.h"
#include "FxTypes.h"

#include <array>

namespace miguelo
{

class Distortion
{
public:
    void prepare (double sampleRate);
    void reset();
    void process (float* left, float* right, int n, const DistortionSettings& settings);

private:
    static constexpr int kBlock = 16;                // host samples between parameter updates
    static constexpr int kMaxPoints = 4 * kBlock;    // oversampled samples per block
    static constexpr int kMaxCells = 2 * kMaxPoints; // the curves work on half-sample cells
    static constexpr int kInterpolatorHistory = 3, kMergeHistory = 6;

    template <int size>
    using Stereo = std::array<std::array<float, (size_t) size>, 2>;
    using Oversampled = Stereo<kMaxPoints>;
    using Points = Stereo<kMaxCells + 1>; // cell i lies between the points i and i + 1
    using Cells = Stereo<kMaxCells>;

    /** Smoothed controls at one end of a block. */
    struct Controls
    {
        float amount = 0.0f, mix = 0.0f;
        float zero = 0.0f;     // BitCrush: where silence lies within its step, 0 = in the middle
        float typeFade = 1.0f;
    };

    void start (const DistortionSettings&);
    void processBlock (float* left, float* right, int n, const DistortionSettings&);
    Controls advance (int n, const DistortionSettings&) const;
    void interpolate (const Oversampled&, Points& out, int numPoints);
    void render (DistType, const Points&, Cells& out, int numCells, const Controls& to);
    void renderHold (const Points&, Cells& out, int numCells, float toAmount);
    void merge (const Cells&, Oversampled& out, int numPoints);

    double sampleRate = 44100.0;
    int oversampling = 4;
    float blockerCoeff = 0.0f;
    FxFade fade;
    bool running = false;

    Controls controls;
    DistType type = DistType::Overdrive, previousType = DistType::Overdrive;
    float holdPhase = 1.0f;          // Decimate: 1 = time to take a sample
    std::array<float, 2> held {};

    BandLimiter limiter;
    Interpolator up;
    Decimator down;
    Stereo<kInterpolatorHistory> lastInputs {};
    Stereo<kMergeHistory> lastCells {};
    std::array<float, 2> offset {};  // DC found so far
};

} // namespace miguelo
