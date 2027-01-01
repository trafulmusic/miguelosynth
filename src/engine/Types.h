// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt
// Miguelo Synth — shared enums, constants and small helpers for the DSP engine.
//
// The order of every enum here matches the order of the corresponding choice list
// in Params.cpp. Both are part of the saved-preset format: append, never reorder.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace miguelo
{

//==============================================================================
constexpr int kMaxVoices       = 16;  // notes that can sound at once
constexpr int kMaxUnison       = 8;   // unison voices per oscillator
constexpr int kNumOscillators  = 4;   // A1, A2, B1, B2
constexpr int kNumParts        = 2;   // A, B
constexpr int kNumArpSteps     = 16;
constexpr int kNumMiscSlots    = 4;
constexpr int kControlBlock    = 16;  // host samples between modulation updates
constexpr int kMaxOversampling = 4;   // voice engine oversampling (1, 2 or 4)
constexpr int kMaxInternalBlock = kControlBlock * kMaxOversampling;

constexpr float  kPi    = 3.14159265358979323846f;
constexpr double kPiD   = 3.14159265358979323846;
constexpr double kTwoPiD = 2.0 * kPiD;

//==============================================================================
enum class Wave : int { Saw, Pulse, HalfPulse, QuarterPulse, Triangle, Sine, TriSaw, Noise, Banana, Count };

enum class FilterType  : int { Bypass, LowPass, BandPass, HighPass };
enum class FilterInput : int { None, PartA, PartB, Both };

enum class LfoWave : int { Sine, Saw, Ramp, Triangle, Pulse, HalfPulse, QuarterPulse, TriSaw, Lorenz, Random, SampleHold, Count };

/** Poly: every note owns its LFO, started with the note.
    Mono: one shared LFO, restarted by every new note.
    Free: one shared LFO, never reset (locked to the song position when synced and the host is playing). */
enum class LfoTrigger : int { Poly, Mono, Free, Count };

enum class ModSource : int
{
    None,
    Velocity, ModWheel, KeyTrack, Aftertouch, PitchBend, Expression,
    AmpEnvA, AmpEnvB, ModEnv1, ModEnv2, Lfo1, Lfo2,
    StepVelocity, StepHold,     // current arpeggiator step
    NoteRandom,                 // new random value per note
    Count
};

/** "Volume" is the oscillator level going INTO the filter, "Mix" is the level of the part after
    filter and amp envelope. */
enum class ModDest : int
{
    None,
    VolumeA, VolumeB, VolumeAB,
    PanA, PanB, PanAB,
    PitchA, PitchB, PitchAB,
    PhaseA, PhaseB, PhaseAB,
    DetuneA, DetuneB, DetuneAB,
    CutoffA, CutoffB, CutoffAB,
    ResoA, ResoB, ResoAB,
    MixA, MixB, MixAB,
    Lfo1Rate, Lfo1Gain, Lfo2Rate, Lfo2Gain,
    DistAmount, PhaserFreq, DelayMix, ReverbMix,
    WidthA, WidthB, WidthAB,
    Count
};

enum class ArpMode : int { Up, Down, UpDown, UpDown2, DownUp, DownUp2, Random, Ordered, StepSeq, StepChord, Count };
enum class ArpVelocity : int { Key, Hold, Step, StepKey, StepHold, Count };

enum class DistType : int { Overdrive, Foldback, Clip, Decimate, BitCrush, Count };

/** Normal: glide only between overlapping notes. Slide: always glide from the previous note. */
enum class PortaMode : int { Normal, Slide };
enum class Solo : int { Off, PartA, PartB };

enum class Quality : int { Eco, Standard, Ultra }; // 1x, 2x, 4x voice oversampling

//==============================================================================
/** Tempo-synced note lengths, from the slowest to the fastest. The LFOs and the phaser offer all of them. */
struct TempoDivision { const char* name; double quarterNotes; };

constexpr TempoDivision kTempoDivisions[] =
{
    { "8/1D", 48.0 },        { "8/1", 32.0 },          { "4/1D", 24.0 },         { "8/1T", 64.0 / 3.0 },
    { "4/1", 16.0 },         { "2/1D", 12.0 },         { "4/1T", 32.0 / 3.0 },   { "2/1", 8.0 },
    { "1/1D", 6.0 },         { "2/1T", 16.0 / 3.0 },   { "1/1", 4.0 },           { "1/2D", 3.0 },
    { "1/1T", 8.0 / 3.0 },   { "1/2", 2.0 },           { "1/4D", 1.5 },          { "1/2T", 4.0 / 3.0 },
    { "1/4", 1.0 },          { "1/8D", 0.75 },         { "1/4T", 2.0 / 3.0 },    { "1/8", 0.5 },
    { "1/16D", 0.375 },      { "1/8T", 1.0 / 3.0 },    { "1/16", 0.25 },         { "1/32D", 0.1875 },
    { "1/16T", 1.0 / 6.0 },  { "1/32", 0.125 },        { "1/64D", 0.09375 },     { "1/32T", 1.0 / 12.0 },
    { "1/64", 0.0625 },      { "1/128D", 0.046875 },   { "1/64T", 1.0 / 24.0 },  { "1/128", 0.03125 },
    { "1/256D", 0.0234375 }, { "1/128T", 1.0 / 48.0 }, { "1/256", 0.015625 },    { "1/256T", 1.0 / 96.0 }
};
constexpr int kNumTempoDivisions = (int) (sizeof (kTempoDivisions) / sizeof (kTempoDivisions[0]));

/** The arpeggiator and the delay offer the part from 1/1 to 1/64. The delay lists it from short to
    long, so its knobs get longer to the right. These turn a choice into an index of kTempoDivisions. */
constexpr int kFirstStepDivision = 10, kNumStepDivisions = 19;
constexpr int arpDivision (int choice)   { return kFirstStepDivision + choice; }
constexpr int delayDivision (int choice) { return kFirstStepDivision + kNumStepDivisions - 1 - choice; }

inline double divisionToSeconds (int index, double bpm)
{
    return kTempoDivisions[std::clamp (index, 0, kNumTempoDivisions - 1)].quarterNotes * 60.0 / std::max (1.0, bpm);
}

/** Host transport at the first sample of the block being rendered. */
struct Transport
{
    double bpm = 120.0;
    double ppq = 0.0;       // position in quarter notes; only meaningful while playing
    bool   playing = false;
};

//==============================================================================
inline float  dbToGain (float db)        { return std::pow (10.0f, db * 0.05f); }
inline float  gainToDb (float g)         { return 20.0f * std::log10 (std::max (g, 1.0e-9f)); }
inline double midiToHz (double note)     { return 440.0 * std::exp2 ((note - 69.0) / 12.0); }
inline float  lerp (float a, float b, float t) { return a + (b - a) * t; }

/** Small, fast, allocation-free PRNG (xorshift32). Never seed it with 0. */
struct Rng
{
    uint32_t state = 0x9E3779B9u;

    void seed (uint32_t s) { state = s != 0 ? s : 0x9E3779B9u; }

    uint32_t nextU32()
    {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        return state;
    }
    float next01() { return (float) (nextU32() >> 8) * (1.0f / 16777216.0f); }        // [0, 1)
    float nextBipolar() { return (float) (int32_t) nextU32() * (1.0f / 2147483648.0f); } // [-1, 1)
};

/** One-pole smoother for click-free parameter changes. */
struct Smoother
{
    float value = 0.0f, target = 0.0f, coeff = 1.0f;

    void prepare (double sampleRate, float timeMs)
    {
        coeff = timeMs <= 0.0f ? 1.0f : 1.0f - (float) std::exp (-1.0 / (0.001 * timeMs * sampleRate));
    }
    void snap (float x)      { value = target = x; }
    void setTarget (float x) { target = x; }
    float next()
    {
        const float before = value;
        value += coeff * (target - value);
        if (std::fabs (target - value) < 1.0e-7f || ! (value < before || value > before)) value = target; // arrived, or too close to move on
        return value;
    }
    bool isSettled() const { return ! (value < target || value > target); }
};

} // namespace miguelo
