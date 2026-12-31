// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt
// Miguelo Synth — settings of the seven master effects, in real units.
//
// Every effect follows the same shape:
//     void prepare (double sampleRate);            // allocates; not real-time safe
//     void reset();                                // clears all state; real-time safe
//     void process (float* left, float* right, int n, const XxxSettings&);   // in place, any n >= 0
//
// The engine calls process() on short chunks (up to 64 samples) with the CURRENT target values;
// they may jump from one call to the next (automation, preset change), so each effect smooths
// internally: no zipper noise, no clicks. Switching `on` crossfades over about 10 ms; once fully
// off, the effect clears its state, costs nothing and leaves the buffer bit-identical.
#pragma once

#include "../Types.h"

namespace miguelo
{

struct DistortionSettings { bool on = false; DistType type = DistType::Overdrive; float amount = 0.3f; float mix = 1.0f; };

struct PhaserSettings
{
    bool  on = false;
    float centerHz = 480.0f;   // middle of the notches, may lie far outside the audible range
    float spread = 0.25f;      // 0..1 = up to 9.75 octaves from the centre to the outer stages
    float lrOffset = 0.1f;     // -1..1 = the right channel up to 9.75 octaves below or above the left one
    float width = 1.0f;        // 0..1 stereo width of the wet signal
    float rateHz = 0.25f;
    float lfoGain = 0.1f;      // 0..1 = up to 20 octaves to either side
    float feedback = 0.3f;     // 0..1
    float mix = 0.5f;
};

struct ChorusSettings
{
    bool  on = false;
    float delayMs = 12.0f;     // 1..40, the second taps of dual have 1.5 times as much
    float rateHz = 0.4f;
    float depth = 0.5f;        // 0..1 = up to 40 ms to either side, see Chorus::swingMs
    float feedback = 0.0f;     // 0..1, flanging
    float width = 1.0f;
    bool  dual = true;         // two moving taps per channel instead of one
    float mix = 0.5f;
};

/** Two shelves. twoPole: 12 instead of 6 dB per octave, with the same gains and corners. */
struct EqSettings { bool on = false; bool twoPole = false; float bassDb = 0.0f; float bassHz = 110.0f; float trebleDb = 0.0f; float trebleHz = 3520.0f; };

struct ReverbSettings
{
    bool  on = false;
    float predelayMs = 10.0f;  // 0..200
    float damp = 0.4f;         // 0..1
    float size = 0.5f;         // 0..1 decay time
    float width = 1.0f;
    float mix = 0.5f;
};

struct DelaySettings
{
    bool  on = false;
    float timeLeftMs = 375.0f; // tempo already resolved by the engine, up to kMaxDelayMs
    float timeRightMs = 500.0f;
    float feedback = 0.4f;     // 0..1, stable at 1
    bool  pingPong = false;
    float spread = 1.0f;       // ping-pong only: 0 = left-centre-right, 1 = hard left/right
    float width = 1.0f;
    float lowCutHz = 20.0f;
    float highCutHz = 28000.0f; // open
    float smear = 0.0f;        // 0..1 diffusion that builds up with every repeat
    float mix = 0.5f;
};
constexpr float kMaxDelayMs = 8000.0f; // a whole note at 30 bpm

struct CompressorSettings
{
    bool  on = false;
    float thresholdDb = -20.0f; // 0 = an RMS level of +10 dB on the bus
    float ratio = 3.0f;        // 1..100
    float attackMs = 10.0f;
    float releaseMs = 120.0f;
    float gainDb = 0.0f;       // trim on top of the automatic make-up gain
};

} // namespace miguelo
