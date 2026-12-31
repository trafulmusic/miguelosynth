// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt
// The sounds that come with Miguelo Synth.
#include "plugin/PluginProcessor.h"
#include "support/MiniTest.h"

#include <MigueloAssets.h>

#include <set>

using namespace miguelo;

TEST_CASE ("factory: the bank is complete, and the plugin understands all of it")
{
    const auto& sounds = PresetLibrary::getFactoryPresets();
    CHECK (sounds.size() == 128); // as many as a host can choose with program changes
    REQUIRE (! sounds.empty());
    CHECK (sounds[(size_t) PresetLibrary::getStartPreset()].name == "Going Bananas");

    std::set<juce::String> names;
    std::set<std::vector<float>> patches;
    for (const auto& p : sounds)
    {
        CHECK (p.name.isNotEmpty() && p.name == p.name.trim() && p.name.length() <= 24);
        CHECK (! p.name.containsAnyOf ("\"\\")); // the LV2 bundle quotes them as they are
        CHECK (names.insert (p.name.toLowerCase()).second);
        CHECK (patches.insert ({ p.values.begin(), p.values.end() }).second);
        CHECK (PresetLibrary::getCategories().contains (p.category) && p.category != "User");
        CHECK (p.author.isNotEmpty() && p.comment.isNotEmpty());
    }

    // An unknown id or name would be passed over in silence, and a value out of range corrected
    for (int i = 0; i < MigueloAssets::namedResourceListSize; ++i)
    {
        const auto* resource = MigueloAssets::namedResourceList[i];
        if (! juce::String (MigueloAssets::getNamedResourceOriginalFilename (resource)).endsWith (".miguelobank")) continue;
        int size = 0;
        const char* data = MigueloAssets::getNamedResource (resource, size);
        const auto bank = juce::JSON::parse (juce::String::fromUTF8 (data, size));
        REQUIRE (bank["presets"].isArray());
        for (const auto& item : *bank["presets"].getArray())
        {
            PresetInfo p;
            REQUIRE (PresetLibrary::fromJson (item, p));
            for (const auto& entry : item["params"].getDynamicObject()->getProperties())
            {
                const int index = findParam (entry.name.toString().toStdString());
                bool understood = index >= 0 && paramInfo (index).inPreset;
                if (understood)
                {
                    const float value = p.values[(size_t) index];
                    if (entry.value.isString())    understood = entry.value.toString() == juce::String::fromUTF8 (valueToText (paramInfo (index), value).c_str());
                    else if (entry.value.isBool()) understood = paramInfo (index).type == ParamType::Bool;
                    else                           understood = std::abs (value - (float) (double) entry.value) <= 1.0e-4f * std::max (1.0f, std::abs (value));
                }
                if (! understood) INFO ("%s: %s = %s", p.name.toRawUTF8(), entry.name.toString().toRawUTF8(), entry.value.toString().toRawUTF8());
                CHECK (understood);
            }
        }
    }
}

TEST_CASE ("factory: every sound plays at a sensible level, and ends")
{
    constexpr int block = 512, held = 260, let = 700; // three seconds, and up to eight more
    MigueloProcessor synth;
    synth.prepareToPlay (44100.0, block);
    juce::AudioBuffer<float> audio (2, block);
    const auto& sounds = PresetLibrary::getFactoryPresets();
    float quietest = 1000.0f, loudest = 0.0f, longest = 0.0f;
    juce::String quiet, loud, endless;
    for (size_t i = 0; i < sounds.size(); ++i)
    {
        synth.getPresets().loadFactoryPreset ((int) i);
        synth.reset();
        auto isA = [&] (auto... categories) { return ((sounds[i].category == categories) || ...); };
        const std::vector<int> notes = isA ("Bass", "Drums")         ? std::vector<int> { 36 }
                                     : isA ("Lead", "Chord", "FX")   ? std::vector<int> { 60 }
                                                                     : std::vector<int> { 48, 55, 60, 64 };
        float peak = 0.0f, last = 0.0f;
        for (int b = 0; b < held + let; ++b)
        {
            juce::MidiBuffer midi;
            for (int note : notes)
            {
                if (b == 0)    midi.addEvent (juce::MidiMessage::noteOn (1, note, 0.8f), 0);
                if (b == held) midi.addEvent (juce::MidiMessage::noteOff (1, note), 0);
            }
            synth.processBlock (audio, midi);
            const float level = audio.getMagnitude (0, block);
            CHECK (std::isfinite (level));
            peak = std::max (peak, level);
            if (level > 1.0e-3f) last = (float) (b + 1 - held) * (float) block / 44100.0f;
        }
        if (peak < quietest) { quietest = peak; quiet = sounds[i].name; }
        if (peak > loudest)  { loudest = peak;  loud = sounds[i].name; }
        if (last > longest)  { longest = last;  endless = sounds[i].name; }
    }
    INFO ("peaks from %.1f dBFS (%s) to %.1f dBFS (%s)", gainToDb (quietest), quiet.toRawUTF8(), gainToDb (loudest), loud.toRawUTF8());
    INFO ("longest tail above -60 dBFS: %.1f s (%s)", longest, endless.toRawUTF8());
    CHECK_GT (gainToDb (quietest), -24.0f);
    CHECK_LT (gainToDb (loudest), -1.0f); // the phases are random, so the next time it can be a little more
}
