// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt
// Miguelo Synth — reads the presets (.fxp) and banks (.fxb) of LennarDigital Sylenth1.
//
// Lets people take the sounds they own with them. Every number in a file is a knob position, which the
// laws in the .cpp file turn into Hz, ms and dB. Three of these laws, the cutoff and both filters of the
// delay, are those of AudioVSTToolbox by Per Ivar Nerseth, which reads these files, too:
// https://github.com/perivar/AudioVSTToolbox. Nothing here is part of Sylenth1, and neither its
// presets nor its name belong to this program.
#pragma once

#include "engine/Params.h"

#include <array>
#include <cstddef>
#include <functional>
#include <string>
#include <vector>

namespace miguelo::sylenth
{

/** The numbers of a preset in the order of the file. Each of them is a knob position from 0 to 1. */
enum Index : int
{
    AmpEnvA = 0, AmpEnvB = 4,                                             // + EnvAttack ...
    ArpGate = 8, ArpMode, ArpOctave, ArpTime, ArpVelocity, ArpWrap,
    ChorusDelay, ChorusDepth, ChorusMix, ChorusFeedback, ChorusMode, ChorusRate, ChorusWidth,
    CompAttack, CompRatio, CompRelease, CompThreshold,
    DelayMix, DelayFeedback, DelayHighCut, DelayLowCut, DelayPingPong, DelaySmear, DelaySpread, DelayTimeL, DelayTimeR, DelayWidth,
    DistAmount, DistMix, DistType,
    EqBass, EqBassFreq, EqTreble, EqTrebleFreq,
    FilterA, FilterB = FilterA + 6,                                       // + FilterCutoff ...
    CtrlCutoff = FilterB + 6, CtrlKeytrack, CtrlReso, CtrlWarmDrive,
    Lfo1, Lfo2 = Lfo1 + 5,                                                // + LfoIsFree ...
    MainVolume = Lfo2 + 5, MixA, MixB,
    ModEnv1, ModEnv2 = ModEnv1 + 4,                                       // + EnvAttack ...
    ModWheel = ModEnv2 + 4, MonoLegato,
    OscA1,                                                                // + kNumOscValues * oscillator + OscDetunes ...
    PhaserCenter = OscA1 + 4 * 12, PhaserMix, PhaserFeedback, PhaserLfoGain, PhaserLfoRate, PhaserOffset, PhaserSpread, PhaserWidth,
    PitchBend, BendRange, Polyphony, PortaMode, PortaTime,
    ReverbDamp, ReverbMix, ReverbPredelay, ReverbSize, ReverbWidth,
    SoloOn, SyncOn,
    StepHolds, StepTransposes = StepHolds + 16, StepVelocities = StepTransposes + 16,
    EnvLfoAmounts = StepVelocities + 16,                                  // two each: mod env 1, mod env 2, LFO 1, LFO 2
    MiscSlots = EnvLfoAmounts + 8,                                        // three each: amount 1, amount 2, source
    ArpOn = MiscSlots + 12, ChorusOn, CompOn, DelayOn, DistOn, EqOn, PhaserOn, ReverbOn,
    EnvLfoDests,                                                          // as EnvLfoAmounts
    MiscDests = EnvLfoDests + 8,                                          // two each
    SelectedPart = MiscDests + 8,
    EqTwoPole,                                                            // missing in the oldest files
    kNumValues,

    // Places within the groups above
    EnvAttack = 0, EnvDecay, EnvRelease, EnvSustain,
    FilterCutoff = 0, FilterDrive, FilterInputs, FilterReso, FilterTypes, FilterSlope,
    LfoIsFree = 0, LfoGains, LfoOffsets, LfoRates, LfoWaves,
    OscDetunes = 0, OscFines, OscInverted, OscNotes, OscOctaves, OscPans, OscPhases, OscRetrigs, OscStereos, OscVoiceCounts, OscVolumes, OscWaves, kNumOscValues
};
static_assert (kNumValues == 243);

struct Patch
{
    std::string name;                       // UTF-8
    std::array<float, kNumValues> raw {};
};

struct File
{
    bool isBank = false;
    bool isNewer = false;                   // than this code: there were more values than it knows, which it has skipped
    std::vector<Patch> patches;             // a bank without its unused slots
};

/** Unpacks a zlib stream; an empty result means that it is damaged. */
using Inflate = std::function<std::vector<uint8_t> (const uint8_t* data, size_t size)>;

/** Returns why the file cannot be read, or an empty string. Safe with files of any content. */
std::string parse (const uint8_t* data, size_t size, const Inflate& inflate, File& dest);

/** Translates a patch into this synth's parameters. Fills values[kNumParams]. */
void toParameters (const Patch&, float* values);

/** Best guess from the usual prefixes ("BS", "LD", "PAD" ...), else "User". */
std::string guessCategory (const std::string& name);

} // namespace miguelo::sylenth
