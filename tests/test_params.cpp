// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt

#include "support/MiniTest.h"
#include "engine/Params.h"

#include <clocale>
#include <cmath>
#include <set>

using namespace miguelo;

TEST_CASE ("params: table is complete, unique and self-consistent")
{
    const auto& t = paramTable();
    CHECK ((int) t.size() == kNumParams);

    std::set<std::string> ids, names;
    std::set<int> ccs { 1, 11, 64 }; // modulation wheel, expression and sustain pedal have functions of their own
    for (int i = 0; i < (int) t.size(); ++i)
    {
        const auto& p = t[(size_t) i];
        CHECK (ids.insert (p.id).second);
        CHECK (names.insert (p.name).second);
        CHECK (p.defaultCC < 0 || ccs.insert (p.defaultCC).second);
        CHECK (findParam (p.id) == i);
        CHECK (p.min < p.max && p.def >= p.min && p.def <= p.max);
        CHECK (p.type != ParamType::Choice || (int) p.choices.size() == (int) p.max + 1);
    }
    CHECK (findParam ("does_not_exist") == -1);
}

TEST_CASE ("params: block addressing matches the table order")
{
    auto is = [] (int index, const char* id) { return paramInfo (index).id == id; };
    CHECK (is (oscParam (0, OscWave), "a1_wave"));
    CHECK (is (oscParam (3, OscInvert), "b2_invert"));
    CHECK (is (filterParam (1, FltDrive), "flt_b_drive"));
    CHECK (is (filterCtrlParam (FcWarm), "fc_warm"));
    CHECK (is (ampEnvParam (1, AmpRelease), "amp_b_release"));
    CHECK (is (modEnvParam (1, MenvAmount2), "menv2_amount2"));
    CHECK (is (lfoParam (1, LfoAmount2), "lfo2_amount2"));
    CHECK (is (miscParam (3, MiscAmount2), "misc4_amount2"));
    CHECK (is (arpParam (ArpVelocityMode), "arp_velocity"));
    CHECK (is (arpStepParam (15, StepHold), "step16_hold"));
    CHECK (is (distParam (DistMix), "dist_mix"));
    CHECK (is (phaserParam (PhsMix), "phaser_mix"));
    CHECK (is (chorusParam (ChoMix), "chorus_mix"));
    CHECK (is (eqParam (EqTrebleFreq), "eq_treble_freq"));
    CHECK (is (reverbParam (RevMix), "reverb_mix"));
    CHECK (is (delayParam (DlyMix), "delay_mix"));
    CHECK (is (compParam (CmpGain), "comp_gain"));
    CHECK (is (mixerParam (MixMain), "main_volume"));
    CHECK (is (globalParam (GloQuality), "quality"));
}

TEST_CASE ("params: knob position and text round-trip")
{
    for (const auto& p : paramTable())
        for (float n : { 0.0f, 0.13f, 0.5f, 0.77f, 1.0f })
        {
            const float v = normalisedToValue (p, n);
            CHECK (v >= p.min && v <= p.max);
            const float range = p.max - p.min;
            CHECK_NEAR (normalisedToValue (p, valueToNormalised (p, v)), v, 1.0e-3f * range);
            // Cutoffs beyond the audible range are shown in semitones, everything else with three digits
            const float digits = p.id.find ("cutoff") != std::string::npos ? 0.03f : 0.011f;
            CHECK_NEAR (textToValue (p, valueToText (p, v)), v, digits * std::max (1.0f, std::fabs (v)));
        }

    // These knobs do more the further they are turned, though their number gets smaller
    for (const int i : { delayParam (DlyHighCut), compParam (CmpThreshold) })
    {
        CHECK (paramInfo (i).reversed);
        CHECK (normalisedToValue (paramInfo (i), 0.0f) == paramInfo (i).max);
        CHECK (normalisedToValue (paramInfo (i), 1.0f) == paramInfo (i).min);
        CHECK (normalisedToValue (paramInfo (i), 0.4f) > normalisedToValue (paramInfo (i), 0.6f));
    }
    CHECK (valueToNormalised (paramInfo (delayParam (DlyHighCut)), 28160.0f) == 0.0f);

    CHECK (sanitiseValue (paramInfo (oscParam (0, OscVolume)), NAN) == 100.0f);
    CHECK (valueToText (paramInfo (oscParam (0, OscNote)), -7.0f) == "-7 st");

    // Decimal point or comma, whatever language the host has set
    const ParamInfo &cutoff = paramInfo (filterParam (0, FltCutoff)), &attack = paramInfo (ampEnvParam (0, AmpAttack)), &fine = paramInfo (oscParam (0, OscFine));
    for (const char* language : { "C", "es_ES.UTF-8", "de_DE.UTF-8", "Spanish_Spain.1252" })
    {
        if (std::setlocale (LC_NUMERIC, language) == nullptr) continue; // not installed
        for (const char* text : { "3.5k", "3,5k", "3.5 kHz", "3,50 khz", "3500", "about 3500 Hz" }) CHECK (textToValue (cutoff, text) == 3500.0f);
        for (const char* text : { "1.5 s", "1,5s", "1500", "1500,0 ms" }) CHECK (textToValue (attack, text) == 1500.0f);
        for (const char* text : { "-12.5", "-12,5 ct", "- 12.5" }) CHECK (textToValue (fine, text) == -12.5f);
        CHECK (textToValue (fine, ".5") == 0.5f);
        CHECK (textToValue (fine, "+0,5") == 0.5f);
        for (const char* text : { "", "-", ",", "hello, you" }) CHECK (textToValue (fine, text) == fine.def);
        CHECK (valueToText (cutoff, 3500.0f) == "3.50 kHz");
        CHECK (valueToText (fine, -12.5f) == "-12.5 ct");
    }
    std::setlocale (LC_NUMERIC, "C");

    // The centre of the phaser reaches far beyond the audible range on both sides
    const ParamInfo& centre = paramInfo (phaserParam (PhsFreq));
    CHECK (valueToText (centre, centre.def) == "480 Hz");
    CHECK (valueToText (centre, centre.min) == "0.022 Hz");
    CHECK (valueToText (centre, centre.max) == "10.57 MHz");
    CHECK (valueToText (centre, 30000.0f) == "30.00 kHz");
    CHECK (textToValue (centre, "1.5 MHz") == 1.5e6f);
    CHECK_NEAR (normalisedToValue (centre, 0.5f), centre.def, 0.1f);
}
