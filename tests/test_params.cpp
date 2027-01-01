// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt

#include "support/MiniTest.h"
#include "engine/Params.h"

#include <array>
#include <clocale>
#include <cmath>
#include <cstdio>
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
    CHECK (is (oscWidthParam (3), "b2_width"));
    CHECK (is (kArpSwingParam, "arp_swing"));
    CHECK (is (kAmpLinkParam, "amp_link"));
}

TEST_CASE ("params: what version 1.1 added comes last and leaves an older sound as it is")
{
    constexpr int first = 253; // version 1.0 had this many
    CHECK (paramInfo (first - 1).id == "quality");
    CHECK (paramInfo (first).id == "a1_width");
    std::array<float, (size_t) kNumParams> init;
    getDefaultValues (init.data());
    for (int i = first; i < kNumParams; ++i) CHECK (init[(size_t) i] == 0.0f);

    // Sessions, presets, automation and imported sounds depend on every range, curve, default and name of the older ones
    uint64_t sum = 14695981039346656037u; // FNV-1a
    auto add = [&sum] (const std::string& text) { for (const char c : text) sum = (sum ^ (uint8_t) c) * 1099511628211u; };
    for (int i = 0; i < first; ++i)
    {
        const auto& p = paramInfo (i);
        const int entries = p.firstChoices > 0 ? p.firstChoices : (int) p.choices.size(); // a list may grow at its end
        char numbers[120];
        std::snprintf (numbers, sizeof (numbers), " %d %d %.5g %.5g %.5g %.5g %d %d\n", (int) p.type, (int) p.curve, (double) p.min, entries > 0 ? (double) (entries - 1) : (double) p.max,
                       (double) (p.curve == Curve::Power ? p.mid : 0.0f), (double) p.def, (int) p.reversed, (int) p.inPreset);
        add (p.id + numbers);
        for (int c = 0; c < entries; ++c) add (p.choices[(size_t) c] + "\n");
    }
    CHECK (sum == 0x55cdf057f6af39e2u);
}

TEST_CASE ("params: every parameter of a preset belongs to one section")
{
    std::array<int, (size_t) kNumParams> found {};
    for (const auto& s : paramSections())
        for (const int i : s.params) ++found[(size_t) i];
    for (int i = 0; i < kNumParams; ++i)
    {
        CHECK (found[(size_t) i] == (paramInfo (i).inPreset ? 1 : 0));
        for (const bool linked : { false, true }) CHECK (sectionOf (i, linked).params.empty() != paramInfo (i).inPreset);
    }
    // One oscillator can be pasted into another
    const auto a1 = sectionOf (oscParam (0, OscVolume), false).params, b2 = sectionOf (oscParam (3, OscVolume), false).params;
    CHECK (a1.size() == b2.size());
    for (size_t i = 0; i < a1.size(); ++i) CHECK (paramInfo (a1[i]).label == paramInfo (b2[i]).label);
    CHECK (sectionOf (oscWidthParam (2), false).name == "Osc B1");
    CHECK (sectionOf (kArpSwingParam, false).name == "Arpeggiator");
    // While they are linked, there is one envelope on the screen
    CHECK (sectionOf (ampEnvParam (1, AmpDecay), false).name == "Amp Env B" && sectionOf (ampEnvParam (1, AmpDecay), false).params.size() == 4);
    const auto both = sectionOf (kAmpLinkParam, true);
    CHECK (both.name == "Amp Env A+B" && both.params.size() == 5 && sectionOf (ampEnvParam (0, AmpSustain), true).params == both.params);
}

TEST_CASE ("params: a list that has grown means the same to hosts and controllers as before")
{
    int grown = 0;
    for (const auto& p : paramTable())
    {
        const int now = (int) p.max + 1;
        if (p.firstChoices == 0) // everything else: just the knob
        {
            for (const float n : { 0.0f, 0.3f, 0.5f, 1.0f }) CHECK (hostToValue (p, n) == normalisedToValue (p, n));
            CHECK (valueToHost (p, p.def) == valueToNormalised (p, p.def));
            continue;
        }
        ++grown;
        const int before = p.firstChoices, steps = before - 1;
        CHECK (now > before && now < 2 * before); // there is one gap for each new entry

        // Every entry has a position of its own, and the old ones that of version 1.0
        for (int i = 0; i < now; ++i)
        {
            CHECK (hostToValue (p, valueToHost (p, (float) i)) == (float) i);
            CHECK (i >= before || valueToHost (p, (float) i) == (float) i / (float) steps);
        }
        // What a controller sends means what it did, and so does nearly all that a line of automation passes on its way. One that starts
        // at the first entry gets far before it meets a new one
        int others = 0, passed = 0;
        for (const int bits : { 7, 8 })
            for (int c = 0; c < 1 << bits; ++c)
                if (const float n = (float) c / (float) ((1 << bits) - 1); hostToValue (p, n) != std::round (n * (float) steps)) ++others;
        for (int k = 0; k <= 100000; ++k)
            if (const float n = (float) k / 100000.0f, value = hostToValue (p, n); value != std::round (n * (float) steps))
            {
                ++passed;
                CHECK (value >= (float) before && n * (float) steps > (float) (steps - (now - before)));
            }
        CHECK (others == 0);
        CHECK (passed > 0 && passed < 25);
        CHECK (hostToValue (p, NAN) == 0.0f);

        // A host may keep the position of a new one with 14 bits, or as a text
        for (int i = before; i < now; ++i)
            for (const float grid : { 16383.0f, 65535.0f, 10000.0f }) CHECK (hostToValue (p, std::round (valueToHost (p, (float) i) * grid) / grid) == (float) i);
    }
    CHECK (grown == 16); // the destinations of envelopes, LFOs and matrix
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
