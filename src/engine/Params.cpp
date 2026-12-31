// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt

#include "Params.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <unordered_map>

namespace miguelo
{
namespace
{

using Choices = std::vector<std::string>;

struct Builder
{
    std::vector<ParamInfo> table;

    ParamInfo& add (std::string id, std::string name, std::string label, std::string unit, ParamType type,
                    float min, float max, float def)
    {
        ParamInfo p;
        p.id = std::move (id);
        p.name = std::move (name);
        p.label = std::move (label);
        p.unit = std::move (unit);
        p.type = type;
        p.min = min;
        p.max = max;
        p.def = def;
        p.mid = 0.5f * (min + max);
        table.push_back (std::move (p));
        return table.back();
    }

    ParamInfo& flt (std::string id, std::string name, std::string label, std::string unit, float min, float max, float def)
    {
        return add (std::move (id), std::move (name), std::move (label), std::move (unit), ParamType::Float, min, max, def);
    }

    ParamInfo& percent (std::string id, std::string name, std::string label, float def)
    {
        return flt (std::move (id), std::move (name), std::move (label), "%", 0.0f, 100.0f, def);
    }

    ParamInfo& bipolar (std::string id, std::string name, std::string label, float def = 0.0f)
    {
        return flt (std::move (id), std::move (name), std::move (label), "%", -100.0f, 100.0f, def);
    }

    /** Power-law knob with the given value at its centre. */
    ParamInfo& power (std::string id, std::string name, std::string label, std::string unit, float min, float max, float mid, float def)
    {
        auto& p = flt (std::move (id), std::move (name), std::move (label), std::move (unit), min, max, def);
        p.curve = Curve::Power;
        p.mid = mid;
        return p;
    }

    /** Logarithmic knob (min > 0). */
    ParamInfo& log (std::string id, std::string name, std::string label, std::string unit, float min, float max, float def)
    {
        auto& p = flt (std::move (id), std::move (name), std::move (label), std::move (unit), min, max, def);
        p.curve = Curve::Log;
        p.mid = std::sqrt (min * max);
        return p;
    }

    ParamInfo& integer (std::string id, std::string name, std::string label, std::string unit, int min, int max, int def)
    {
        return add (std::move (id), std::move (name), std::move (label), std::move (unit), ParamType::Int, (float) min, (float) max, (float) def);
    }

    ParamInfo& toggle (std::string id, std::string name, std::string label, bool def)
    {
        return add (std::move (id), std::move (name), std::move (label), "", ParamType::Bool, 0.0f, 1.0f, def ? 1.0f : 0.0f);
    }

    ParamInfo& choice (std::string id, std::string name, std::string label, const Choices& choices, int def)
    {
        auto& p = add (std::move (id), std::move (name), std::move (label), "", ParamType::Choice, 0.0f, (float) choices.size() - 1.0f, (float) def);
        p.choices = choices;
        return p;
    }
};

const Choices& waveNames()
{
    static const Choices c { "Saw", "Pulse", "Half Pulse", "Quarter Pulse", "Triangle", "Sine", "Tri-Saw", "Noise", "Banana" };
    return c;
}
const Choices& lfoWaveNames()
{
    static const Choices c { "Sine", "Saw", "Ramp", "Triangle", "Pulse", "Half Pulse", "Quarter Pulse", "Tri-Saw", "Lorenz", "Random", "S&H" };
    return c;
}
const Choices& sourceNames()
{
    static const Choices c { "None", "Velocity", "Mod Wheel", "Key Track", "Aftertouch", "Pitch Bend", "Expression",
                             "Amp Env A", "Amp Env B", "Mod Env 1", "Mod Env 2", "LFO 1", "LFO 2",
                             "Step Velocity", "Step Hold", "Note Random" };
    return c;
}
const Choices& destNames()
{
    static const Choices c { "None",
                             "Volume A", "Volume B", "Volume AB",
                             "Pan A", "Pan B", "Pan AB",
                             "Pitch A", "Pitch B", "Pitch AB",
                             "Phase A", "Phase B", "Phase AB",
                             "Detune A", "Detune B", "Detune AB",
                             "Cutoff A", "Cutoff B", "Cutoff AB",
                             "Reso A", "Reso B", "Reso AB",
                             "Mix A", "Mix B", "Mix AB",
                             "LFO 1 Rate", "LFO 1 Gain", "LFO 2 Rate", "LFO 2 Gain",
                             "Distort Amount", "Phaser Freq", "Delay Mix", "Reverb Mix",
                             "Pulse Width A", "Pulse Width B", "Pulse Width AB" };
    return c;
}
/** Names of count divisions; index turns a choice into its place in kTempoDivisions. */
Choices divisionNames (int count, int (*index) (int))
{
    Choices r;
    for (int i = 0; i < count; ++i) r.emplace_back (kTempoDivisions[index (i)].name);
    return r;
}
int find (const Choices& choices, const char* name)
{
    return (int) (std::find (choices.begin(), choices.end(), name) - choices.begin());
}

std::vector<ParamInfo> buildTable()
{
    Builder b;
    b.table.reserve ((size_t) kNumParams);

    auto destination = [&b] (std::string id, std::string name, std::string label)
    {
        b.choice (std::move (id), std::move (name), std::move (label), destNames(), 0).firstChoices = 33;
    };
    const auto divisions = divisionNames (kNumTempoDivisions, [] (int i) { return i; });
    const auto arpDivisions = divisionNames (kNumStepDivisions, arpDivision);
    const auto delayDivisions = divisionNames (kNumStepDivisions, delayDivision);

    static_assert ((int) Wave::Count == 9 && (int) LfoWave::Count == 11 && (int) ModSource::Count == 16 && (int) ModDest::Count == 36);

    //==== Oscillators
    const char* oscIds[]   { "a1", "a2", "b1", "b2" };
    const char* oscNames[] { "Osc A1", "Osc A2", "Osc B1", "Osc B2" };
    for (int o = 0; o < kNumOscillators; ++o)
    {
        const std::string i = std::string (oscIds[o]) + "_", n = std::string (oscNames[o]) + " ";
        const int cc = 10 + 5 * o;
        b.choice  (i + "wave", n + "Wave", "Wave", waveNames(), (int) Wave::Saw);
        b.integer (i + "voices", n + "Voices", "Voices", "", 0, kMaxUnison, o == 0 ? 1 : 0).minText = "Off";
        b.integer (i + "octave", n + "Octave", "Octave", "", -4, 4, 0);
        b.integer (i + "note", n + "Note", "Note", "st", -12, 12, 0);
        b.flt     (i + "fine", n + "Fine", "Fine", "ct", -100.0f, 100.0f, 0.0f);
        b.percent (i + "volume", n + "Volume", "Volume", 100.0f).defaultCC = cc;
        b.flt     (i + "phase", n + "Phase", "Phase", "deg", 0.0f, 360.0f, 0.0f).defaultCC = o == 0 ? -1 : cc + 1; // 11 is the expression pedal
        b.percent (i + "detune", n + "Detune", "Detune", 25.0f).defaultCC = cc + 2;
        b.percent (i + "stereo", n + "Stereo", "Stereo", 100.0f).defaultCC = cc + 3;
        b.bipolar (i + "pan", n + "Pan", "Pan").defaultCC = cc + 4;
        b.toggle  (i + "retrig", n + "Retrig", "Retrig", true);
        b.toggle  (i + "invert", n + "Invert", "Inv", false);
    }

    //==== Filters
    for (int f = 0; f < kNumParts; ++f)
    {
        const std::string i = f == 0 ? "flt_a_" : "flt_b_", n = f == 0 ? "Filter A " : "Filter B ";
        b.choice  (i + "type", n + "Type", "Type", { "Bypass", "Low Pass", "Band Pass", "High Pass" }, (int) FilterType::LowPass);
        b.choice  (i + "slope", n + "Slope", "Slope", { "12 dB", "24 dB" }, 0);
        b.choice  (i + "input", n + "Input", "Input", { "None", "A", "B", "AB" }, f == 0 ? (int) FilterInput::PartA : (int) FilterInput::PartB);
        b.log     (i + "cutoff", n + "Cutoff", "Cutoff", "Hz", kMinCutoffHz, kMinCutoffHz * std::exp2 (kCutoffSemitones / 12.0f), kOpenCutoffHz).defaultCC = 72 + f;
        b.percent (i + "reso", n + "Resonance", "Reso", 0.0f).defaultCC = 69 + f;
        b.percent (i + "drive", n + "Drive", "Drive", 0.0f).defaultCC = 67 + f;
    }

    //==== Filter control (applies to both filters)
    b.bipolar ("fc_cutoff", "Filter Ctrl Cutoff", "Cutoff").defaultCC = 74;
    auto& ctrlReso = b.bipolar ("fc_reso", "Filter Ctrl Resonance", "Reso");
    ctrlReso.defaultCC = 71;
    ctrlReso.controllerStart = 0.5f; // a fader that is down leaves the resonance as it is
    b.percent ("fc_keytrack", "Filter Ctrl Keytrack", "Keytrack", 0.0f).defaultCC = 75;
    b.toggle  ("fc_warm", "Filter Ctrl Warm Drive", "Warm Drive", false);

    //==== Amplitude envelopes
    for (int e = 0; e < kNumParts; ++e)
    {
        const std::string i = e == 0 ? "amp_a_" : "amp_b_", n = e == 0 ? "Amp Env A " : "Amp Env B ";
        const int cc = 76 + 4 * e;
        b.power   (i + "attack", n + "Attack", "A", "ms", 0.0f, 30000.0f, 700.0f, 1.0f).defaultCC = cc;
        b.power   (i + "decay", n + "Decay", "D", "ms", 0.0f, 30000.0f, 700.0f, 600.0f).defaultCC = cc + 1;
        b.percent (i + "sustain", n + "Sustain", "S", 100.0f).defaultCC = cc + 2;
        b.power   (i + "release", n + "Release", "R", "ms", 0.0f, 30000.0f, 700.0f, 60.0f).defaultCC = cc + 3;
    }

    //==== Modulation envelopes
    for (int e = 0; e < 2; ++e)
    {
        const std::string i = "menv" + std::to_string (e + 1) + "_", n = "Mod Env " + std::to_string (e + 1) + " ";
        b.power   (i + "attack", n + "Attack", "A", "ms", 0.0f, 30000.0f, 700.0f, 0.0f);
        b.power   (i + "decay", n + "Decay", "D", "ms", 0.0f, 30000.0f, 700.0f, 400.0f);
        b.percent (i + "sustain", n + "Sustain", "S", 0.0f);
        b.power   (i + "release", n + "Release", "R", "ms", 0.0f, 30000.0f, 700.0f, 200.0f);
        destination (i + "dest1", n + "Dest 1", "Dest 1");
        b.bipolar (i + "amount1", n + "Amount 1", "Amount 1");
        destination (i + "dest2", n + "Dest 2", "Dest 2");
        b.bipolar (i + "amount2", n + "Amount 2", "Amount 2");
    }

    //==== LFOs
    for (int l = 0; l < 2; ++l)
    {
        const std::string i = "lfo" + std::to_string (l + 1) + "_", n = "LFO " + std::to_string (l + 1) + " ";
        const int cc = 84 + 3 * l;
        b.choice  (i + "wave", n + "Wave", "Wave", lfoWaveNames(), (int) LfoWave::Sine);
        b.choice  (i + "trig", n + "Trigger", "Trig", { "Poly", "Mono", "Free" }, (int) LfoTrigger::Poly);
        b.toggle  (i + "sync", n + "Sync", "Sync", false);
        b.log     (i + "rate", n + "Rate", "Rate", "Hz", 0.01f, 200.0f, 4.0f).defaultCC = cc;
        b.choice  (i + "div", n + "Division", "Rate", divisions, find (divisions, "1/4"));
        b.percent (i + "gain", n + "Gain", "Gain", 100.0f).defaultCC = cc + 1;
        b.bipolar (i + "offset", n + "Offset", "Offset").defaultCC = cc + 2;
        destination (i + "dest1", n + "Dest 1", "Dest 1");
        b.bipolar (i + "amount1", n + "Amount 1", "Amount 1");
        destination (i + "dest2", n + "Dest 2", "Dest 2");
        b.bipolar (i + "amount2", n + "Amount 2", "Amount 2");
    }

    //==== Misc modulation slots
    for (int m = 0; m < kNumMiscSlots; ++m)
    {
        const std::string i = "misc" + std::to_string (m + 1) + "_", n = "Misc " + std::to_string (m + 1) + " ";
        b.choice  (i + "source", n + "Source", "Source", sourceNames(), 0);
        destination (i + "dest1", n + "Dest 1", "Dest 1");
        b.bipolar (i + "amount1", n + "Amount 1", "Amount 1");
        destination (i + "dest2", n + "Dest 2", "Dest 2");
        b.bipolar (i + "amount2", n + "Amount 2", "Amount 2");
    }

    //==== Arpeggiator
    b.toggle  ("arp_on", "Arp On", "Arp", false);
    b.choice  ("arp_mode", "Arp Mode", "Mode", { "Up", "Down", "Up/Down", "Up/Down 2", "Down/Up", "Down/Up 2", "Random", "Ordered", "Step Seq", "Step Chord" }, 0);
    b.toggle  ("arp_sync", "Arp Sync", "Sync", true);
    b.choice  ("arp_div", "Arp Time", "Time", arpDivisions, find (arpDivisions, "1/16"));
    b.power   ("arp_time", "Arp Time (free)", "Time", "ms", 10.0f, 2000.0f, 200.0f, 125.0f);
    b.percent ("arp_gate", "Arp Gate", "Gate", 50.0f);
    b.integer ("arp_octaves", "Arp Octaves", "Octave", "", 1, 4, 1);
    b.integer ("arp_wrap", "Arp Wrap", "Wrap", "", 0, kNumArpSteps, 0).minText = "Off";
    b.choice  ("arp_velocity", "Arp Velocity", "Velocity", { "Key", "Hold", "Step", "Step+Key", "Step+Hold" }, 0);
    for (int s = 0; s < kNumArpSteps; ++s)
    {
        char num[16];
        std::snprintf (num, sizeof (num), "%02d", s + 1);
        const std::string i = std::string ("step") + num + "_", n = std::string ("Step ") + num + " ";
        b.integer (i + "velocity", n + "Velocity", "Velocity", "", 0, 127, 100);
        b.integer (i + "transpose", n + "Transpose", "Transpose", "st", -24, 24, 0);
        b.toggle  (i + "hold", n + "Hold", "Hold", false);
    }

    //==== Distortion
    b.toggle  ("dist_on", "Distortion On", "Distort", false);
    b.choice  ("dist_type", "Distortion Type", "Type", { "Overdrive", "Foldback", "Clip", "Decimate", "Bitcrush" }, 0);
    b.percent ("dist_amount", "Distortion Amount", "Amount", 30.0f).defaultCC = 93;
    b.percent ("dist_mix", "Distortion Dry/Wet", "Dry/Wet", 100.0f).defaultCC = 94;

    //==== Phaser
    b.toggle  ("phaser_on", "Phaser On", "Phaser", false);
    b.log     ("phaser_freq", "Phaser Center Freq", "Center", "Hz", kPhaserCentreHz / kPhaserCentreSpan, kPhaserCentreHz * kPhaserCentreSpan, kPhaserCentreHz).defaultCC = 96;
    b.percent ("phaser_spread", "Phaser Spread", "Spread", 25.0f).defaultCC = 97;
    b.bipolar ("phaser_offset", "Phaser LR Offset", "L/R Offset", 10.0f).defaultCC = 114;
    b.percent ("phaser_width", "Phaser Width", "Width", 100.0f).defaultCC = 115;
    b.toggle  ("phaser_sync", "Phaser LFO Sync", "Sync", false);
    b.log     ("phaser_rate", "Phaser LFO Rate", "LFO Rate", "Hz", 0.01f, 200.0f, 0.25f).defaultCC = 116;
    b.choice  ("phaser_div", "Phaser LFO Division", "LFO Rate", divisions, find (divisions, "2/1"));
    b.percent ("phaser_gain", "Phaser LFO Gain", "LFO Gain", 10.0f).defaultCC = 117;
    b.percent ("phaser_feedback", "Phaser Feedback", "Feedback", 30.0f).defaultCC = 118;
    b.percent ("phaser_mix", "Phaser Dry/Wet", "Dry/Wet", 50.0f).defaultCC = 95;

    //==== Chorus / flanger
    b.toggle  ("chorus_on", "Chorus On", "Chorus", false);
    b.flt     ("chorus_delay", "Chorus Delay", "Delay", "ms", 1.0f, 40.0f, 12.0f).defaultCC = 65;
    b.log     ("chorus_rate", "Chorus Rate", "Rate", "Hz", 0.01f, 30.0f, 0.4f);
    b.percent ("chorus_depth", "Chorus Depth", "Depth", 50.0f);
    b.percent ("chorus_feedback", "Chorus Feedback", "Feedback", 0.0f);
    b.percent ("chorus_width", "Chorus Width", "Width", 100.0f);
    b.toggle  ("chorus_dual", "Chorus Dual Mode", "Dual", true);
    b.percent ("chorus_mix", "Chorus Dry/Wet", "Dry/Wet", 50.0f).defaultCC = 66;

    //==== Equaliser
    b.toggle  ("eq_on", "EQ On", "EQ", false);
    b.choice  ("eq_mode", "EQ Mode", "Mode", { "1 Pole", "2 Pole" }, 0);
    auto& bass = b.flt ("eq_bass", "EQ Bass", "Bass", "dB", -15.0f, 15.0f, 0.0f);
    bass.defaultCC = 119;
    bass.controllerStart = 0.5f;
    b.log     ("eq_bass_freq", "EQ Bass Freq", "Bass Freq", "Hz", 13.75f, 880.0f, 110.0f);
    b.flt     ("eq_treble", "EQ Treble", "Treble", "dB", -15.0f, 15.0f, 0.0f);
    b.log     ("eq_treble_freq", "EQ Treble Freq", "Treble Freq", "Hz", 440.0f, 28160.0f, 3520.0f);

    //==== Reverb
    b.toggle  ("reverb_on", "Reverb On", "Reverb", false);
    b.flt     ("reverb_predelay", "Reverb Predelay", "Predelay", "ms", 0.0f, 200.0f, 10.0f).defaultCC = 102;
    b.percent ("reverb_damp", "Reverb Damp", "Damp", 40.0f).defaultCC = 103;
    b.percent ("reverb_size", "Reverb Size", "Size", 50.0f).defaultCC = 104;
    b.percent ("reverb_width", "Reverb Width", "Width", 100.0f).defaultCC = 105;
    b.percent ("reverb_mix", "Reverb Dry/Wet", "Dry/Wet", 50.0f).defaultCC = 91;

    //==== Delay
    b.toggle  ("delay_on", "Delay On", "Delay", false);
    b.toggle  ("delay_sync", "Delay Sync", "Sync", true);
    b.choice  ("delay_div_l", "Delay Time Left", "Delay L", delayDivisions, find (delayDivisions, "1/8D")).defaultCC = 106;
    b.choice  ("delay_div_r", "Delay Time Right", "Delay R", delayDivisions, find (delayDivisions, "1/4")).defaultCC = 107;
    b.power   ("delay_ms_l", "Delay Time Left (free)", "Delay L", "ms", 1.0f, 2000.0f, 350.0f, 375.0f);
    b.power   ("delay_ms_r", "Delay Time Right (free)", "Delay R", "ms", 1.0f, 2000.0f, 350.0f, 500.0f);
    b.percent ("delay_feedback", "Delay Feedback", "Feedback", 40.0f).defaultCC = 112;
    b.toggle  ("delay_pingpong", "Delay Ping Pong", "Ping Pong", false);
    b.percent ("delay_spread", "Delay Spread", "Spread", 100.0f).defaultCC = 111;
    b.percent ("delay_width", "Delay Width", "Width", 100.0f).defaultCC = 113;
    b.log     ("delay_lowcut", "Delay Low Cut", "Low Cut", "Hz", 2.0f, 20000.0f, 20.0f).defaultCC = 108;
    auto& highCut = b.log ("delay_highcut", "Delay High Cut", "High Cut", "Hz", 80.0f, 28160.0f, 28160.0f);
    highCut.defaultCC = 109;
    highCut.reversed = true; // the more, the duller
    b.percent ("delay_smear", "Delay Smear", "Smear", 0.0f).defaultCC = 110;
    b.percent ("delay_mix", "Delay Dry/Wet", "Dry/Wet", 50.0f).defaultCC = 92;

    //==== Compressor
    b.toggle  ("comp_on", "Compressor On", "Compr", false);
    auto& threshold = b.flt ("comp_threshold", "Compressor Threshold", "Threshold", "dB", -40.0f, 0.0f, -20.0f);
    threshold.defaultCC = 124;
    threshold.reversed = true; // the more, the denser
    b.power   ("comp_ratio", "Compressor Ratio", "Ratio", ":1", 1.0f, 100.0f, 4.0f, 3.0f);
    b.power   ("comp_attack", "Compressor Attack", "Attack", "ms", 0.1f, 300.0f, 30.0f, 10.0f).defaultCC = 125;
    b.power   ("comp_release", "Compressor Release", "Release", "ms", 1.0f, 1000.0f, 150.0f, 120.0f).defaultCC = 127;
    b.flt     ("comp_gain", "Compressor Gain", "Gain", "dB", -12.0f, 12.0f, 0.0f);

    //==== Mixer
    b.percent ("mix_a", "Mix A", "Mix A", 50.0f).defaultCC = 8;
    b.percent ("mix_b", "Mix B", "Mix B", 50.0f).defaultCC = 9;
    b.percent ("main_volume", "Main Volume", "Main", 70.0f).defaultCC = 7;

    //==== Global
    b.integer ("polyphony", "Polyphony", "Polyphony", "", 1, kMaxVoices, kMaxVoices);
    b.toggle  ("mono_legato", "Mono Legato", "Mono Legato", false);
    b.power   ("porta_time", "Portamento", "Portamento", "ms", 0.0f, 10000.0f, 300.0f, 0.0f).defaultCC = 5;
    b.choice  ("porta_mode", "Portamento Mode", "Mode", { "Normal", "Slide" }, 0);
    b.integer ("bend_range", "Pitch Bend Range", "Bend Range", "st", 0, 24, 2);
    b.flt     ("tune", "Master Tune", "Tune", "ct", -100.0f, 100.0f, 0.0f);
    auto& solo = b.choice ("solo", "Solo Part", "Solo", { "Off", "Part A", "Part B" }, 0);
    solo.inPreset = false;
    solo.automatable = false;
    auto& quality = b.choice ("quality", "Quality", "Quality", { "Eco (1x)", "Standard (2x)", "Ultra (4x)" }, (int) Quality::Standard);
    quality.inPreset = false;
    quality.automatable = false;

    //==== Version 1.1
    for (int o = 0; o < kNumOscillators; ++o)
        b.bipolar (std::string (oscIds[o]) + "_width", std::string (oscNames[o]) + " Pulse Width", "Width");
    b.percent ("arp_swing", "Arp Swing", "Swing", 0.0f);
    b.toggle  ("amp_link", "Amp Env Link", "Link", false);

    return std::move (b.table);
}

std::string formatNumber (float v, int decimals)
{
    char buf[64];
    std::snprintf (buf, sizeof (buf), "%.*f", decimals, (double) v);
    for (char* c = buf; *c != 0; ++c)
        if (*c == ',') *c = '.'; // some hosts switch printf to the decimal comma
    // avoid "-0.0"
    bool allZero = true;
    for (const char* c = buf; *c != 0; ++c)
        if (std::isdigit ((unsigned char) *c) && *c != '0') allZero = false;
    return (allZero && buf[0] == '-') ? std::string (buf + 1) : std::string (buf);
}

/** Reads "3.5" as well as "3,5"; strtof only understands the one that fits the language set by the host.
    Returns the first character after the number, or nullptr if there is no number here. */
const char* readNumber (const char* s, float& result)
{
    const bool negative = *s == '-';
    if (*s == '-' || *s == '+') ++s;
    while (*s == ' ') ++s;
    double value = 0.0, place = 1.0;
    bool anyDigit = false, fraction = false;
    for (;; ++s)
    {
        if (std::isdigit ((unsigned char) *s))
        {
            anyDigit = true;
            value = 10.0 * value + (*s - '0');
            if (fraction) place *= 10.0;
        }
        else if ((*s == '.' || *s == ',') && ! fraction) fraction = true;
        else break;
    }
    if (! anyDigit) return nullptr;
    result = (float) ((negative ? -value : value) / place);
    return s;
}

/** The filter cutoff is the only frequency whose range goes on where the filter is fully open. */
bool goesBeyondOpen (const ParamInfo& p) { return p.unit == "Hz" && p.max > 2.0f * kOpenCutoffHz && p.label == "Cutoff"; }

std::string lower (std::string s)
{
    for (auto& c : s) c = (char) std::tolower ((unsigned char) c);
    return s;
}

} // namespace

//==============================================================================
const std::vector<ParamSection>& paramSections()
{
    static const std::vector<ParamSection> sections = []
    {
        std::vector<ParamSection> all;
        auto add = [&all] (std::string name, int first, int count, std::initializer_list<int> later = {})
        {
            ParamSection s { std::move (name), {} };
            for (int i = 0; i < count; ++i) s.params.push_back (first + i);
            s.params.insert (s.params.end(), later);
            all.push_back (std::move (s));
        };
        const std::string part[kNumParts] { "A", "B" };
        for (int o = 0; o < kNumOscillators; ++o) add ("Osc " + part[o / 2] + std::to_string (o % 2 + 1), oscParam (o, 0), kOscStride, { oscWidthParam (o) });
        for (int f = 0; f < kNumParts; ++f)       add ("Filter " + part[f], filterParam (f, 0), kFltStride);
        add ("Filter Ctrl", kFcBase, kFcStride);
        for (int p = 0; p < kNumParts; ++p)       add ("Amp Env " + part[p], ampEnvParam (p, 0), kAmpStride);
        add ("Amp Env Link", kAmpLinkParam, 1);
        for (int e = 0; e < 2; ++e) add ("Mod Env " + std::to_string (e + 1), modEnvParam (e, 0), kMenvStride);
        for (int l = 0; l < 2; ++l) add ("LFO " + std::to_string (l + 1), lfoParam (l, 0), kLfoStride);
        add ("Mod Matrix", kMiscBase, kNumMiscSlots * kMiscStride);
        add ("Arpeggiator", kArpBase, kArpStride + kNumArpSteps * kStepStride, { kArpSwingParam });
        add ("Distortion", kDistBase, kDistStride);
        add ("Phaser", kPhaserBase, kPhsStride);
        add ("Chorus", kChorusBase, kChoStride);
        add ("EQ", kEqBase, kEqStride);
        add ("Reverb", kReverbBase, kRevStride);
        add ("Delay", kDelayBase, kDlyStride);
        add ("Compressor", kCompBase, kCmpStride);
        add ("Mixer", kMixerBase, kMixStride);
        add ("Voice", kGlobalBase, GloSolo);
        return all;
    }();
    return sections;
}

ParamSection sectionOf (int param, bool ampsAreLinked)
{
    if (ampsAreLinked && (param == kAmpLinkParam || (param >= kAmpBase && param < kAmpBase + kNumParts * kAmpStride)))
    {
        ParamSection both { "Amp Env A+B", { kAmpLinkParam } };
        for (int i = 0; i < kAmpStride; ++i) both.params.push_back (ampEnvParam (0, i));
        return both;
    }
    for (const auto& s : paramSections())
        if (std::find (s.params.begin(), s.params.end(), param) != s.params.end()) return s;
    return {};
}

//==============================================================================
const std::vector<ParamInfo>& paramTable()
{
    static const std::vector<ParamInfo> table = buildTable();
    return table;
}

int findParam (const std::string& id)
{
    static const std::unordered_map<std::string, int> map = []
    {
        std::unordered_map<std::string, int> m;
        const auto& t = paramTable();
        for (int i = 0; i < (int) t.size(); ++i) m.emplace (t[(size_t) i].id, i);
        return m;
    }();
    const auto it = map.find (id);
    return it == map.end() ? -1 : it->second;
}

float sanitiseValue (const ParamInfo& p, float v)
{
    if (! std::isfinite (v)) return p.def;
    v = std::clamp (v, p.min, p.max);
    return p.type == ParamType::Float ? v : std::round (v);
}

float normalisedToValue (const ParamInfo& p, float n)
{
    n = std::isfinite (n) ? std::clamp (n, 0.0f, 1.0f) : 0.0f;
    if (p.reversed) n = 1.0f - n;
    float v = p.min + (p.max - p.min) * n;

    if (p.curve == Curve::Log)
        v = p.min * std::pow (p.max / p.min, n);
    else if (p.curve == Curve::Power)
        v = p.min + (p.max - p.min) * std::pow (n, std::log ((p.mid - p.min) / (p.max - p.min)) / std::log (0.5f));

    return sanitiseValue (p, v);
}

float valueToNormalised (const ParamInfo& p, float v)
{
    v = sanitiseValue (p, v);
    float n = (v - p.min) / (p.max - p.min);

    if (p.curve == Curve::Log)
        n = std::log (v / p.min) / std::log (p.max / p.min);
    else if (p.curve == Curve::Power)
        n = std::pow (std::max (0.0f, n), std::log (0.5f) / std::log ((p.mid - p.min) / (p.max - p.min)));

    n = std::clamp (n, 0.0f, 1.0f);
    return p.reversed ? 1.0f - n : n;
}

float hostToValue (const ParamInfo& p, float position)
{
    if (p.firstChoices == 0) return normalisedToValue (p, position);

    // Wide enough for a position with 14 bits or four decimals, and too narrow for a controller with its 7 or 8 bits to hit it by accident
    constexpr float tolerance = 1.0f / 512.0f;
    const float last = (float) p.firstChoices - 1.0f; // of the first version
    const float x = std::isfinite (position) ? std::clamp (position, 0.0f, 1.0f) * last : 0.0f, below = std::floor (x);
    const float added = last + 1.0f + below;
    return std::fabs (x - below - 0.5f) < tolerance && added <= p.max ? added : std::round (x);
}

float valueToHost (const ParamInfo& p, float value)
{
    if (p.firstChoices == 0) return valueToNormalised (p, value);

    const float last = (float) p.firstChoices - 1.0f, entry = sanitiseValue (p, value);
    return (entry <= last ? entry : entry - last - 0.5f) / last;
}

std::string valueToText (const ParamInfo& p, float v)
{
    v = sanitiseValue (p, v);

    if (p.type == ParamType::Bool)   return v >= 0.5f ? "On" : "Off";
    if (p.type == ParamType::Choice) return p.choices[(size_t) v];
    if (! p.minText.empty() && v <= p.min) return p.minText;

    const bool isBipolar = p.min < 0.0f && p.max > 0.0f;
    const std::string sign = isBipolar && v > 0.0f ? "+" : "";

    if (p.type == ParamType::Int)
        return sign + formatNumber (v, 0) + (p.unit.empty() ? "" : " " + p.unit);

    if (p.unit == "Hz")
    {
        if (goesBeyondOpen (p) && v > 1.001f * kOpenCutoffHz)
            return "Open +" + formatNumber (12.0f * std::log2 (v / kOpenCutoffHz), 0) + " st";
        if (v >= 1.0e6f)  return formatNumber (v * 1.0e-6f, 2) + " MHz";
        if (v >= 1000.0f) return formatNumber (v * 0.001f, 2) + " kHz";
        return formatNumber (v, v < 0.1f ? 3 : v < 10.0f ? 2 : v < 100.0f ? 1 : 0) + " Hz";
    }
    if (p.unit == "ms")
    {
        if (v >= 1000.0f) return formatNumber (v * 0.001f, 2) + " s";
        return formatNumber (v, v < 10.0f ? 2 : v < 100.0f ? 1 : 0) + " ms";
    }
    if (p.unit == "%")   return sign + formatNumber (v, 1) + " %";
    if (p.unit == "deg") return formatNumber (v, 0) + "\xC2\xB0";
    if (p.unit == ":1")  return formatNumber (v, v < 100.0f ? 1 : 0) + ":1";
    return sign + formatNumber (v, 1) + (p.unit.empty() ? "" : " " + p.unit);
}

float textToValue (const ParamInfo& p, const std::string& text)
{
    const std::string t = lower (text);

    if (p.type == ParamType::Bool)
    {
        if (t.find ("on") != std::string::npos || t.find ("true") != std::string::npos || t.find ("yes") != std::string::npos) return 1.0f;
        if (t.find ("off") != std::string::npos || t.find ("false") != std::string::npos || t.find ("no") != std::string::npos) return 0.0f;
        float n = 0.0f;
        return readNumber (t.c_str(), n) != nullptr && n >= 0.5f ? 1.0f : 0.0f;
    }
    if (p.type == ParamType::Choice)
    {
        for (size_t i = 0; i < p.choices.size(); ++i)
            if (lower (p.choices[i]) == t) return (float) i;
        float n = 0.0f;
        const char* end = readNumber (t.c_str(), n);
        return end != nullptr && *end == 0 ? sanitiseValue (p, n) : p.def;
    }

    if (! p.minText.empty() && t.find (lower (p.minText)) != std::string::npos) return p.min;

    float v = 0.0f;
    const char* end = nullptr;
    for (const char* c = t.c_str(); *c != 0 && end == nullptr; ++c) end = readNumber (c, v);
    if (goesBeyondOpen (p) && t.find ("open") != std::string::npos)
        return sanitiseValue (p, kOpenCutoffHz * std::exp2 (v / 12.0f));
    if (end == nullptr) return p.def;
    while (*end == ' ') ++end;

    if (p.unit == "Hz" && *end == 'k') v *= 1000.0f;
    if (p.unit == "Hz" && *end == 'm' && p.max > 1.0e6f) v *= 1.0e6f;
    if (p.unit == "ms" && *end == 's') v *= 1000.0f;
    return sanitiseValue (p, v);
}

void getDefaultValues (float* dest)
{
    const auto& t = paramTable();
    for (int i = 0; i < kNumParams; ++i) dest[i] = t[(size_t) i].def;
}

} // namespace miguelo
