// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt
// Miguelo Synth — the single source of truth for every parameter.
//
// The engine, the host-facing parameter layout, the GUI, the presets and the docs all
// read this table. Parameters live in regular blocks (4 oscillators, 2 filters, ...), so
// code addresses them as oscParam (osc, OscVolume), filterParam (part, FltCutoff), etc.
//
// Values are always stored and passed around in REAL units (Hz, ms, %, dB, choice index),
// never normalised. String ids are part of the preset format: never change them.
#pragma once

#include "Types.h"

#include <string>
#include <vector>

namespace miguelo
{

//==============================================================================
// Block layouts

enum OscParam : int { OscWave, OscVoices, OscOctave, OscNote, OscFine, OscVolume, OscPhase, OscDetune, OscStereo, OscPan, OscRetrig, OscInvert, kOscStride };
enum FilterParam : int { FltType, FltSlope, FltInput, FltCutoff, FltReso, FltDrive, kFltStride };
enum FilterCtrlParam : int { FcCutoff, FcReso, FcKeytrack, FcWarm, kFcStride };
enum AmpEnvParam : int { AmpAttack, AmpDecay, AmpSustain, AmpRelease, kAmpStride };
enum ModEnvParam : int { MenvAttack, MenvDecay, MenvSustain, MenvRelease, MenvDest1, MenvAmount1, MenvDest2, MenvAmount2, kMenvStride };
enum LfoParam : int { LfoWaveform, LfoTrig, LfoSync, LfoRate, LfoDivision, LfoGain, LfoOffset, LfoDest1, LfoAmount1, LfoDest2, LfoAmount2, kLfoStride };
enum MiscParam : int { MiscSource, MiscDest1, MiscAmount1, MiscDest2, MiscAmount2, kMiscStride };
enum ArpParam : int { ArpOn, ArpModeSel, ArpSync, ArpDivision, ArpTimeMs, ArpGate, ArpOctaves, ArpWrap, ArpVelocityMode, kArpStride };
enum ArpStepParam : int { StepVelocity, StepTranspose, StepHold, kStepStride };
enum DistParam : int { DistOn, DistTypeSel, DistAmount, DistMix, kDistStride };
enum PhaserParam : int { PhsOn, PhsFreq, PhsSpread, PhsOffset, PhsWidth, PhsSync, PhsRate, PhsDivision, PhsGain, PhsFeedback, PhsMix, kPhsStride };
enum ChorusParam : int { ChoOn, ChoDelay, ChoRate, ChoDepth, ChoFeedback, ChoWidth, ChoDual, ChoMix, kChoStride };
enum EqParam : int { EqOn, EqModeSel, EqBass, EqBassFreq, EqTreble, EqTrebleFreq, kEqStride };
enum ReverbParam : int { RevOn, RevPredelay, RevDamp, RevSize, RevWidth, RevMix, kRevStride };
enum DelayParam : int { DlyOn, DlySync, DlyDivL, DlyDivR, DlyMsL, DlyMsR, DlyFeedback, DlyPingPong, DlySpread, DlyWidth, DlyLowCut, DlyHighCut, DlySmear, DlyMix, kDlyStride };
enum CompParam : int { CmpOn, CmpThreshold, CmpRatio, CmpAttack, CmpRelease, CmpGain, kCmpStride };
enum MixerParam : int { MixPartA, MixPartB, MixMain, kMixStride };
enum GlobalParam : int { GloPolyphony, GloMonoLegato, GloPortaTime, GloPortaMode, GloBendRange, GloTune, GloSolo, GloQuality, kGloStride };

//==============================================================================
// Block bases (contiguous)

constexpr int kOscBase     = 0;
constexpr int kFltBase     = kOscBase     + kNumOscillators * kOscStride;
constexpr int kFcBase      = kFltBase     + kNumParts * kFltStride;
constexpr int kAmpBase     = kFcBase      + kFcStride;
constexpr int kMenvBase    = kAmpBase     + kNumParts * kAmpStride;
constexpr int kLfoBase     = kMenvBase    + 2 * kMenvStride;
constexpr int kMiscBase    = kLfoBase     + 2 * kLfoStride;
constexpr int kArpBase     = kMiscBase    + kNumMiscSlots * kMiscStride;
constexpr int kStepBase    = kArpBase     + kArpStride;
constexpr int kDistBase    = kStepBase    + kNumArpSteps * kStepStride;
constexpr int kPhaserBase  = kDistBase    + kDistStride;
constexpr int kChorusBase  = kPhaserBase  + kPhsStride;
constexpr int kEqBase      = kChorusBase  + kChoStride;
constexpr int kReverbBase  = kEqBase      + kEqStride;
constexpr int kDelayBase   = kReverbBase  + kRevStride;
constexpr int kCompBase    = kDelayBase   + kDlyStride;
constexpr int kMixerBase   = kCompBase    + kCmpStride;
constexpr int kGlobalBase  = kMixerBase   + kMixStride;

// Hosts find their automation by the place of a parameter. So whatever a later version adds goes to the end, wherever it belongs.
constexpr int kNumFirstParams   = kGlobalBase    + kGloStride;     // in version 1.0
// Version 1.1:
constexpr int kWidthBase        = kNumFirstParams;                 // one per oscillator
constexpr int kArpSwingParam    = kWidthBase     + kNumOscillators;
constexpr int kAmpLinkParam     = kArpSwingParam + 1;

constexpr int kNumParams   = kAmpLinkParam + 1;

constexpr int oscParam (int osc, int p)      { return kOscBase + osc * kOscStride + p; }     // osc: 0 A1, 1 A2, 2 B1, 3 B2
constexpr int filterParam (int part, int p)  { return kFltBase + part * kFltStride + p; }    // part: 0 A, 1 B
constexpr int filterCtrlParam (int p)        { return kFcBase + p; }
constexpr int ampEnvParam (int part, int p)  { return kAmpBase + part * kAmpStride + p; }
constexpr int modEnvParam (int env, int p)   { return kMenvBase + env * kMenvStride + p; }   // env: 0, 1
constexpr int lfoParam (int lfo, int p)      { return kLfoBase + lfo * kLfoStride + p; }     // lfo: 0, 1
constexpr int miscParam (int slot, int p)    { return kMiscBase + slot * kMiscStride + p; }  // slot: 0..3
constexpr int arpParam (int p)               { return kArpBase + p; }
constexpr int arpStepParam (int step, int p) { return kStepBase + step * kStepStride + p; }  // step: 0..15
constexpr int distParam (int p)              { return kDistBase + p; }
constexpr int phaserParam (int p)            { return kPhaserBase + p; }
constexpr int chorusParam (int p)            { return kChorusBase + p; }
constexpr int eqParam (int p)                { return kEqBase + p; }
constexpr int reverbParam (int p)            { return kReverbBase + p; }
constexpr int delayParam (int p)             { return kDelayBase + p; }
constexpr int compParam (int p)              { return kCompBase + p; }
constexpr int mixerParam (int p)             { return kMixerBase + p; }
constexpr int globalParam (int p)            { return kGlobalBase + p; }
constexpr int oscWidthParam (int osc)        { return kWidthBase + osc; }

/** A speed or a time is two parameters: one in Hz or ms, and a note length that takes its place while Sync is on. */
struct SyncedTime { int free, synced, sync; };
constexpr SyncedTime kSyncedTimes[]
{
    { lfoParam (0, LfoRate), lfoParam (0, LfoDivision), lfoParam (0, LfoSync) },
    { lfoParam (1, LfoRate), lfoParam (1, LfoDivision), lfoParam (1, LfoSync) },
    { phaserParam (PhsRate), phaserParam (PhsDivision), phaserParam (PhsSync) },
    { delayParam (DlyMsL),   delayParam (DlyDivL),      delayParam (DlySync)  },
    { delayParam (DlyMsR),   delayParam (DlyDivR),      delayParam (DlySync)  },
    { arpParam (ArpTimeMs),  arpParam (ArpDivision),    arpParam (ArpSync)    }
};

/** The parameter whose value counts for this one: while the amp envelopes are linked, part B plays that of part A. Its own settings stay
    as they are. */
inline int sourceOf (int param, const float* values)
{
    const bool follows = values[kAmpLinkParam] >= 0.5f && param >= ampEnvParam (1, 0) && param < ampEnvParam (1, kAmpStride);
    return follows ? param - kAmpStride : param;
}

//==============================================================================
enum class ParamType : int { Float, Int, Bool, Choice };
enum class Curve : int { Linear, Power, Log };

struct ParamInfo
{
    std::string id;         // stable, e.g. "a1_volume"
    std::string name;       // host-visible, e.g. "Osc A1 Volume"
    std::string label;      // short GUI caption, e.g. "Volume"
    std::string unit;       // "", "%", "Hz", "ms", "dB", "st", "ct", "deg", ":1"
    ParamType   type = ParamType::Float;
    Curve       curve = Curve::Linear;
    float       min = 0.0f, max = 1.0f, def = 0.0f;
    float       mid = 0.5f;                 // value at the knob's centre (Power curve only)
    bool        reversed = false;           // the knob starts at the highest value and turns towards the lowest
    std::vector<std::string> choices;       // Choice only
    int         firstChoices = 0;           // how many of them the first version had, if there are more now: see valueToHost()
    std::string minText;                    // shown instead of the lowest value, e.g. "Off"
    bool        inPreset = true;            // false for monitoring / per-instance settings
    bool        automatable = true;
    int         defaultCC = -1;             // factory MIDI CC assignment, -1 = none
    float       controllerStart = 0.0f;     // the knob position (0..1) that 0 on that controller means
};

/** Every parameter, indexed by the ids above. Built once, immutable afterwards. */
const std::vector<ParamInfo>& paramTable();
inline const ParamInfo& paramInfo (int index) { return paramTable()[(size_t) index]; }

/** Index for a string id, or -1. */
int findParam (const std::string& id);

/** Knob position (0..1) <-> real value. Results are clamped; Int/Bool/Choice snap to whole steps. */
float normalisedToValue (const ParamInfo&, float normalised);
float valueToNormalised (const ParamInfo&, float value);

/** The same as hosts and controllers see it. It differs for lists that have grown: a song holds positions that are spread evenly over
    the entries of the first version, and they have to go on meaning the same. So the entries that came later lie half way between two
    of those, from the last gap backwards: most lines of automation leave from the first entry, "None", and end long before. */
float hostToValue (const ParamInfo&, float position);
float valueToHost (const ParamInfo&, float value);

/** Clamps to the legal range and snaps discrete types. NaN becomes the default. */
float sanitiseValue (const ParamInfo&, float value);

/** Human-readable text with unit ("1.25 kHz", "-12 st", "Low Pass", "On") and its tolerant inverse. */
std::string valueToText (const ParamInfo&, float value);
float textToValue (const ParamInfo&, const std::string& text);

/** Fills dest[kNumParams] with the default ("Init") patch. */
void getDefaultValues (float* dest);

//==============================================================================
/** What belongs together on screen, wherever it stands in the table. */
struct ParamSection
{
    std::string name;           // "Osc A1"
    std::vector<int> params;    // two sections of the same kind have them in the same order
};

/** Every parameter of a preset is in exactly one of these. */
const std::vector<ParamSection>& paramSections();
/** What a parameter shares its module on the screen with. While the amp envelopes are linked, there is one for both parts.
    Empty for those that are not part of a preset. */
ParamSection sectionOf (int param, bool ampsAreLinked);

//==============================================================================
// Main Volume is a fader: its gain is the square of its position, which is also what MIDI expects of CC 7.
// Half way is -12 dB, so there is a fine grip where patches live and room for the quiet ones.
inline float mainGain (float position) { return 1.0e-4f * position * position; }
inline float mainPosition (float gain) { return 100.0f * std::sqrt (std::max (0.0f, gain)); }

//==============================================================================
// Modulation: what an amount of 100 % adds to its destination while the source is at 1.
//
//   Volume, Detune, effects     the whole range of the knob
//   Pan, Width                  from one end to the other
//   Resonance, Mix              0.8 and 0.7 of the knob's range
//   Pitch, Cutoff, LFO rates    ten octaves
//   Phase                       one cycle
//   LFO gains                   twice the range of the knob
//
// Everything adds up with the knob, and only the sum is limited, where the destination ends: Volume, Mix
// and Resonance can be driven beyond their knobs.
//
// The sources go from 0 to 1, Pitch Bend and Note Random from -1 to 1. An LFO at full gain swings from -0.5
// to 0.5, so that its whole swing is the amount; its offset moves the waveform before the gain. Key Track is
// 0.5 at A4 and moves by 0.1 per octave: at 100 % the cutoff follows the keyboard exactly.

constexpr float kModOctaves = 10.0f;
constexpr float kPanModDepth = 2.0f, kWidthModDepth = 2.0f, kResoModDepth = 0.8f, kMixModDepth = 0.7f; // the knobs reach -1..1 and 0..1

/** Modulation amount (-1..1) to pitch in semitones. Quadratic, for fine control around zero:
    10 % = 1.2 semitones, 32 % = one octave, 100 % = ten octaves. */
inline float pitchModSemitones (float amount) { return 12.0f * kModOctaves * amount * std::fabs (amount); }

/** Cutoff knobs count in semitones: the filters' own ones span kCutoffSemitones, the global one
    in Filter Control reaches half of that to either side. */
constexpr float kCutoffSemitones = 175.77f;
constexpr float kFilterCtrlSemitones = 0.5f * kCutoffSemitones;
/** The filter knob goes on beyond the point where the filter is fully open, so that modulation and
    Filter Control have something to pull against. */
constexpr float kMinCutoffHz = 10.37f, kOpenCutoffHz = 20000.0f;

/** Middle of the phaser's centre knob, which multiplies the frequency by e^10 to either side. The ends are far
    outside the audible range, because the LFO, the spread and the modulation all count from the centre. */
constexpr float kPhaserCentreHz = 480.0f, kPhaserCentreSpan = 22026.466f;
/** Modulation of the centre at an amount of 100 %. The same distance as spread and L/R offset at full scale. */
constexpr float kPhaserModOctaves = 9.75f;

} // namespace miguelo
