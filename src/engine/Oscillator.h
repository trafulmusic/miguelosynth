// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt
// Miguelo Synth — alias-free unison oscillator (one per note and oscillator slot).
//
// Plays up to 8 detuned copies of a band-limited waveform, or white noise. Wavetables.h describes the
// waveforms, their levels and their common phase origin.
//
//   Detune   spreads n voices evenly around the centre pitch. The outermost ones are 1 + 0.0298 n x^3 times
//            faster and slower, 103 n x^3 cents apart: a fine control for a slow chorus over most of the
//            knob, and more than half an octave wide for 8 voices at the top.
//   Stereo   moves half of the voices to the left and the other half to the right, sharp and flat ones on
//            each side; the centre voice of an odd number stays where it is.
//   Pan      turns down one channel and turns up the other.
//
// Both are linear: whatever the position of a voice, the sum of the channels, and with it the sound in
// mono, stays the same. In the centre each channel has a gain of 1.
//
//   Level    Each of n voices is 0.2 + 0.8 / n as loud as a single one: together 1 + 0.2 (n - 1) when they
//            start in phase, and about 1.5 dB below a single voice when their phases are free.
//   Width    makes the time that a pulse is low (1/2, 1/4 or 1/8 of the period) up to twice as long, or as short
//            as 1 % of the period. The edge at phase 0 stays where it is.
//   Noise    is flat and 10 dB louder than a saw. One voice sounds the same on both sides; with more, every
//            side has its own noise at the same level (at full Stereo), however many voices there are.
#pragma once

#include "Simd.h"
#include "Types.h"

#include <array>

namespace miguelo
{

/** Values for one control block. Continuous values describe the END of the block: the
    oscillator ramps linearly from the previous block, so a moving control is free of steps. Only a jump
    of gain, pan or stereo across much of its range within one block can still be heard, as a soft tick
    on a pure tone: let those glide for a few milliseconds.
    A new wave or number of voices fades in over a few milliseconds by itself. If they change again
    meanwhile, the next fade starts when the running one is over. */
struct OscBlock
{
    Wave  wave     = Wave::Saw;
    int   voices   = 1;       // 0..8 unison voices, 0 = off (noise: 1 mono, 2 or more stereo)
    float freqHz   = 440.0f;  // centre pitch, everything included (octave, bend, glide, modulation)
    float detune   = 0.0f;    // 0..1 knob position
    float stereo   = 0.0f;    // 0..1, only audible with 2+ voices
    float pan      = 0.0f;    // -1 left .. +1 right
    float gain     = 1.0f;    // linear; negative = inverted output
    float phaseMod = 0.0f;    // phase offset in cycles added to every voice (unbounded)
    float width    = 0.0f;    // -1..1, pulses only: they are low for 1 + width times as long
};

class UnisonOscillator
{
public:
    /** Builds the shared wavetables (16 MB). Call once off the audio thread before processing. Further
        calls return at once; several threads may call it at the same time. */
    static void initialiseTables();

    /** The part of its period that a pulse is low, 0..1, with a width of -1..1. 0 for all other waves: they have no width. */
    static float lowPart (Wave, float width);

    /** Note on. retrigger: every voice starts at startPhase (cycles, 0..1). Otherwise each voice
        starts at its own random phase drawn from rng. The next process() snaps to its values. */
    void start (bool retrigger, float startPhase, Rng& rng);

    /** ADDS n samples to outL/outR. internalRate is the (oversampled) rate of these buffers;
        no partial above maxPartialHz is generated. 1 <= n <= kMaxInternalBlock. */
    void process (const OscBlock& block, float* outL, float* outR, int n,
                  double internalRate, double maxPartialHz);

private:
    /** Voices are mixed in groups that share a stereo position. */
    enum Group { centre, left, right, numGroups };
    struct ChannelGains
    {
        float l = 0.0f, r = 0.0f;
        bool operator== (const ChannelGains&) const = default;
    };
    using GroupGains = std::array<ChannelGains, numGroups>;

    /** One wave played by a number of voices. */
    struct Layer
    {
        Wave wave = Wave::Saw;
        int voices = 0;
        GroupGains gains {}; // at the end of the last block, like the rest
        float low = 0.0f;    // the part of its period that a pulse is low
        int edgeLevel = -1;  // of the table for its rising edges; -1 while a table holds the whole pulse
    };

    /** Two independent streams of white noise, limited to the audible band. */
    class NoiseSource
    {
    public:
        void start (uint32_t seed);
        void render (float* a, float* b, int n, double internalRate, double maxPartialHz);

    private:
        void designFilter (double internalRate, double maxPartialHz);

        Rng rng;
        f32x4 z1 = f32x4::zero(), z2 = f32x4::zero(); // two second-order sections for each stream
        f32x4 b0 = f32x4::zero(), b1 = f32x4::zero(), b2 = f32x4::zero(), a1 = f32x4::zero(), a2 = f32x4::zero();
        float direct = 0.0f;
        double rate = 0.0, limit = 0.0;               // of the current design
    };

    struct Path;
    struct Motion;
    Motion moveVoices (const OscBlock&, int n, double internalRate, double maxPartialHz);
    static GroupGains gainsFor (Wave, int voices, const OscBlock&);
    void renderFade (const OscBlock&, const Motion&, float* outL, float* outR);
    void renderLayer (Layer&, const OscBlock&, const Motion&, float* outL, float* outR);
    void renderPath (const Layer&, Wave, const Path&, const GroupGains& target, const Motion&, float* outL, float* outR);
    void renderVoices (int voices, Wave, const Path&, int level, const GroupGains& from, const GroupGains& to, const Motion&, float* outL, float* outR);

    Layer layer, oldLayer;                     // the old one sounds while the new one fades in
    float fade = 1.0f;                         // 1 = only the current layer
    bool firstBlock = true;                    // of the note

    bool moving = false;                       // the values below belong to a sounding oscillator
    std::array<uint32_t, kMaxUnison> phase {}; // of the next sample, without phase modulation
    std::array<float, kMaxUnison> speed {};    // cycles per sample at the end of the last block
    float phaseMod = 0.0f;                     // at the end of the last block
    int tableLevel = 0;                        // in the last block
    NoiseSource noise;
};

} // namespace miguelo
