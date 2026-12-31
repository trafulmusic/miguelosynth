// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt
// Miguelo Synth — what Miguelo hears: a compact description of the sound, updated every frame.
#pragma once

#include "engine/Params.h"
#include "engine/Telemetry.h"

#include <array>
#include <memory>

namespace miguelo
{

struct SoundFeatures
{
    float level = 0.0f;                              // 0..1, perceived loudness right now
    float bass = 0.0f, mids = 0.0f, treble = 0.0f;   // 0..1, how much of each is in the sound
    float brightness = 0.0f;                         // 0..1, spectral centre of gravity on a log scale
    float clipping = 0.0f;                           // 0..1, how far the peaks exceed 0 dBFS
    float silentFor = 0.0f;                          // seconds since something was audible

    int   activeNotes = 0, heldNotes = 0;
    int   newNotes = 0;                              // note-ons since the previous frame
    int   lastNote = 60;
    float lastVelocity = 0.0f;
    float notesPerSecond = 0.0f;                     // smoothed
    float voiceLoad = 0.0f;                          // 0..1, notes in use / polyphony
    float pitchBend = 0.0f, modWheel = 0.0f;
    float bpm = 120.0f;

    float distortion = 0.0f;                         // 0..1, how much dirt the patch adds
    float space = 0.0f;                              // 0..1, reverb and delay

    static constexpr int kScopeSize = 512;
    std::array<float, kScopeSize> scope {};          // the latest waveform, aligned to a rising edge
};

/** Turns the engine's telemetry into SoundFeatures. One instance per editor, message thread only. */
class SoundAnalyser
{
public:
    SoundAnalyser();
    ~SoundAnalyser();

    /** values: the kNumParams current parameter values in real units. dt: seconds since the last call. */
    SoundFeatures analyse (Telemetry&, const float* values, double sampleRate, float dt);

private:
    struct Memory;
    std::unique_ptr<Memory> memory; // the last moments of sound
};

} // namespace miguelo
