// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt
// Miguelo Synth — stereo-linked compressor with automatic make-up gain.
//
// Feed-forward, in decibels: power of both channels -> static curve -> attack / release -> gain.
//   - The level is the mean power of the two channels, averaged over 3 ms. This lag shows as a short
//     overshoot at the start of a note even with the fastest attack.
//   - 0 dB on the threshold knob is an RMS level of +10 dB, where 0 dB is a square wave of one
//     oscillator at full volume. Only loud patches get there, so that threshold hardly compresses.
//   - Attack and release are the times to cover 63 % of a change of the reduction in dB.
//   - The knee is a parabola from 3 dB below to 3 dB above the threshold.
//   - Make-up gain: 40 % of the reduction at the level of a 0 dB threshold, plus the gainDb trim. This
//     keeps the loudness of typical patches in place.
//   - Turning a knob under a steady note moves the gain there in a few ms, not in the attack time.
#pragma once

#include "FxCommon.h"
#include "FxTypes.h"

namespace miguelo
{

class Compressor
{
public:
    void prepare (double sampleRate);
    void reset();
    void process (float* left, float* right, int n, const CompressorSettings& settings);

    static constexpr float kReferenceDb = 10.0f; // RMS level of a 0 dB threshold

    /** The static curve: a steady level comes out as level + gain - reduction (level). */
    struct Curve
    {
        float threshold = 0.0f, slope = 0.0f, gain = 0.0f; // dB RMS, 1 - 1 / ratio, dB
        float reduction (float levelDb) const;
    };
    static Curve curveFor (const CompressorSettings&);

private:

    bool glide (const Curve& target);

    double sampleRate = 44100.0;
    FxFade fade;
    bool running = false;
    Curve curve;
    float glideCoeff = 1.0f, levelCoeff = 1.0f;
    float power = 0.0f;
    float reduction = 0.0f; // dB, after attack and release
};

} // namespace miguelo
