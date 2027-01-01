// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt
// Miguelo Synth — one sounding note: 4 unison oscillators -> 2 stereo filters -> 2 amplifiers, with
// its own envelopes, LFOs and glide.
//
// An amplitude envelope acts twice: its part's oscillators go through it on their way into the filters,
// and its part's filter on the way out. A decaying note therefore drives its filter less and less, and
// closes a filter that belongs to the other part.
#pragma once

#include "Envelope.h"
#include "Filter.h"
#include "Lfo.h"
#include "Oscillator.h"
#include "Params.h"

#include <array>

namespace miguelo
{

//==============================================================================
/** The parameter values decoded into what the voices need. Plain data, rebuilt on every change. */
struct PatchSettings
{
    struct Osc
    {
        Wave  wave = Wave::Saw;
        int   voices = 0;
        float semitones = 0.0f;    // octave + note + fine
        float volume = 0.0f, startPhase = 0.0f, detune = 0.0f, stereo = 0.0f, pan = 0.0f, width = 0.0f; // knob positions
        float polarity = 1.0f;
        bool  retrig = true;
    };
    struct Filter
    {
        FilterType type = FilterType::LowPass;
        bool  slope24 = false;
        bool  input[kNumParts] {}; // which oscillator pairs it receives
        float cutoffNote = 135.0f; // cutoff as a MIDI note number, Filter Control included
        float reso = 0.0f, drive = 0.0f;
    };
    struct Env { float attackMs = 0.0f, decayMs = 0.0f, sustain = 1.0f, releaseMs = 0.0f; };
    struct LfoSettings
    {
        LfoWave    wave = LfoWave::Sine;
        LfoTrigger trigger = LfoTrigger::Poly;
        bool       sync = false;
        int        division = 0;   // cycle length when synced, index into kTempoDivisions
        float      rateHz = 1.0f;  // when not synced
        float      gain = 1.0f, offset = 0.0f;

        /** Cycles per second with modulation added (1 = ten octaves faster), synced or not. */
        float modulatedRate (double bpm, float modulation) const;

        /** What it adds up to as a source, from the plain waveform (-1..1) and the modulation of the gain. */
        float output (float waveform, float gainModulation) const;
    };
    /** One connection. A+B destinations are split in two; amount is already in the units of the
        destination: semitones (pitch, cutoff), ten octaves (LFO rates), cycles (phase) or what the knobs
        do (the rest). Params.h has the depths. */
    struct Route { ModSource source = ModSource::None; ModDest dest = ModDest::None; float amount = 0.0f; };

    uint32_t revision = 0;         // changes whenever anything below does
    std::array<Osc, kNumOscillators> osc;
    std::array<Filter, kNumParts> filter;
    std::array<Env, kNumParts> ampEnv;
    std::array<Env, 2> modEnv;
    std::array<LfoSettings, 2> lfo;
    std::array<Route, 32> routes;
    int numRoutes = 0;

    float ctrlReso = 0.0f, keytrack = 0.0f;
    bool  warmDrive = false;
    std::array<float, kNumParts> mix {};     // knob positions
    std::array<bool, kNumParts> partOn {};   // false: muted by Solo or nothing feeds its filter

    int   polyphony = kMaxVoices;
    bool  monoLegato = false;
    float portaMs = 0.0f;
    PortaMode portaMode = PortaMode::Normal;
    float bendRange = 2.0f;        // semitones
    float tuneSemitones = 0.0f;

    void decode (const float* params);
};

//==============================================================================
/** Performance state shared by all notes during one control block. */
struct GlobalModulation
{
    float pitchBend = 0.0f;                                         // -1..1
    float modWheel = 0.0f, aftertouch = 0.0f, expression = 1.0f;    // 0..1
    float stepVelocity = 0.0f, stepHold = 0.0f;                     // current arpeggiator step
    double bpm = 120.0;
    std::array<float, 2> sharedLfo {};                              // output of the Mono / Free LFOs
    std::array<uint32_t, 2> lfoRestarts {};                         // how often a note has restarted them
};

using ModSources = std::array<float, (size_t) ModSource::Count>;

/** Sum of all modulation per destination, in the units documented at PatchSettings::Route. */
struct ModFrame
{
    std::array<float, (size_t) ModDest::Count> v {};

    float operator[] (ModDest d) const { return v[(size_t) d]; }
    /** For the A/B/AB groups: the A destination plus the part index. */
    float part (ModDest destA, int partIndex) const { return v[(size_t) destA + (size_t) partIndex]; }

    void evaluate (const PatchSettings& s, const ModSources& sources)
    {
        v.fill (0.0f);
        for (int i = 0; i < s.numRoutes; ++i)
            v[(size_t) s.routes[(size_t) i].dest] += sources[(size_t) s.routes[(size_t) i].source] * s.routes[(size_t) i].amount;
    }
};

//==============================================================================
class Voice
{
public:
    void prepare (double hostRate, int oversamplingFactor, double maxPartialHz);
    void reset();                              // silent immediately

    /** glideFrom: pitch to glide from (note number, may be fractional) or negative for no glide. */
    void start (int note, float velocity, float glideFrom, uint64_t order,
                const PatchSettings&, const GlobalModulation&, Rng&);
    void glideTo (int note, float velocity, const PatchSettings&); // legato: another key, envelopes keep running
    void release();
    void kill();                               // voice stealing: fades out in a few ms

    bool isActive() const    { return active; }
    bool isHeld() const      { return active && held; }
    bool isDying() const     { return dying; }
    int  getNote() const     { return note; }
    uint64_t getOrder() const { return order; }
    float getPitch() const   { return pitch; } // glide included
    float getLevel() const   { return std::max (ampEnv[0].value(), ampEnv[1].value()); }
    const ModSources& getSources() const { return sources; }
    const std::array<float, 2>& getLfoValues() const { return lfoValue; }

    /** Adds n host samples (n * oversampling internal ones) to the bus. n <= kControlBlock. */
    void render (const PatchSettings&, const GlobalModulation&, float* busL, float* busR, int n);

private:
    void updateEnvelopes (const PatchSettings&);

    double sampleRate = 44100.0, internalRate = 88200.0, maxPartial = 20000.0;
    int oversampling = 2;

    bool active = false, held = false, dying = false, firstBlock = true;
    int note = 60;
    float noteRandom = 0.0f;
    float pitch = 60.0f, targetPitch = 60.0f, velocity = 0.0f, targetVelocity = 0.0f;
    float glideLeft = 0.0f;                      // host samples until pitch and velocity are there
    float drift = 0.0f;                          // semitones, a little different for every note
    uint64_t order = 0;
    uint32_t patchRevision = 0;

    std::array<UnisonOscillator, kNumOscillators> osc;
    VoiceFilter filter;
    std::array<Adsr, kNumParts> ampEnv;
    std::array<Adsr, 2> modEnv;
    std::array<Lfo, 2> lfo;
    std::array<float, 2> lfoValue {};
    std::array<float, 2> lfoRest {};             // what is left of its cycle after another note has restarted a Mono LFO
    std::array<uint32_t, 2> lfoRestarts {};
    std::array<float, kNumParts> partGain {};
    // Switches as gains, which take a few ms from one side to the other
    std::array<float, kNumParts> partLevel {};
    std::array<std::array<float, kNumParts>, kNumParts> inputLevel {}; // [filter][oscillator pair]
    std::array<float, kNumOscillators> polarity {};
    ModSources sources {};                       // those that jump are rounded off
    ModFrame mods;
};

} // namespace miguelo
