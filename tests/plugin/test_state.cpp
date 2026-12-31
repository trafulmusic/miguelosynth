// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt
// Host parameters and session state.
#include "plugin/ParamLocks.h"
#include "plugin/PluginProcessor.h"
#include "support/MiniTest.h"

#include <locale>

#if JUCE_LINUX || JUCE_BSD
namespace juce::detail { bool dispatchNextMessageOnSystemQueue (bool returnIfNoPendingMessages); }
#endif

using namespace miguelo;

namespace
{
void randomiseEverything (MigueloProcessor& p, Rng& rng)
{
    for (int i = 0; i < kNumParams; ++i) p.getParam (i).setValueNotifyingHost (rng.next01());
}

/** How many parameters are not exactly alike. */
int differences (MigueloProcessor& a, MigueloProcessor& b)
{
    int count = 0;
    for (int i = 0; i < kNumParams; ++i)
        if (! juce::exactlyEqual (a.getParam (i).getValue(), b.getParam (i).getValue()) || ! juce::exactlyEqual (a.getValue (i), b.getValue (i)))
        {
            if (++count == 1) INFO ("%s: %.9g, %.9g", paramInfo (i).name.c_str(), a.getValue (i), b.getValue (i));
        }
    return count;
}
} // namespace

TEST_CASE ("plugin: the host sees every parameter of the table, with the same texts")
{
    MigueloProcessor p;
    CHECK (p.getParameters().size() == kNumParams);
    Rng rng;
    juce::StringArray names;
    for (int i = 0; i < kNumParams; ++i)
    {
        const auto& info = paramInfo (i);
        auto& param = p.getParam (i);
        const auto check = [&] (bool ok, const char* what) { if (! ok) INFO ("%s: %s", info.name.c_str(), what); CHECK (ok); };
        names.addIfNotAlreadyThere (param.getName (100));
        check (param.getParameterID() == juce::String (info.id) && param.getName (100) == juce::String (info.name), "name");
        check (std::abs (param.getDefaultValue() - valueToHost (info, info.def)) < 1.0e-5f, "default");
        bool sameValue = true, sameText = true;
        for (int k = 0; k < 20; ++k)
        {
            const float n = rng.next01(), value = param.convertFrom0to1 (n);
            const auto text = param.getText (n, 128);
            const float expected = hostToValue (info, n);
            // The first steps of a very bent knob law (the compressor's ratio) are too small for a float: there only the value counts
            sameValue = sameValue && (std::abs (value - expected) <= 1.0e-6f * std::abs (expected)
                                      || (info.type == ParamType::Float && std::abs (valueToHost (info, value) - n) < 1.0e-5f));
            sameText = sameText && text == juce::String::fromUTF8 (valueToText (info, value).c_str())
                                && param.getText (param.getValueForText (text), 128) == text; // typing what is shown changes nothing
        }
        check (sameValue, "value");
        check (sameText, "text");
        check (param.getText (param.getValue(), 128).length() <= 14, "long text");
    }
    CHECK (names.size() == kNumParams); // no two alike
}

TEST_CASE ("plugin: automation of a list that has grown means the same in every format")
{
    using P = juce::AudioProcessor;
    constexpr int param = lfoParam (0, LfoDest1), first = 33; // so many destinations had version 1.0
    for (const auto format : { P::wrapperType_VST3, P::wrapperType_AudioUnit, P::wrapperType_LV2, P::wrapperType_Undefined })
    {
        P::setTypeOfNextNewPlugin (format);
        MigueloProcessor p;
        P::setTypeOfNextNewPlugin (P::wrapperType_Undefined);
        auto& dest = p.getParam (param);
        const auto entryAt = [&dest] (float position) { return juce::roundToInt (dest.convertFrom0to1 (position)); };

        // The host holds a position from 0 to 1 (VST3, CLAP), that times the last step (Audio Unit), or the number itself (LV2)
        for (int i = 0; i < first; ++i) CHECK (entryAt ((float) i / (float) (first - 1)) == i);
        if (format == P::wrapperType_AudioUnit) CHECK (dest.getNumSteps() == first);
        if (format == P::wrapperType_LV2)       CHECK (dest.getNumSteps() == (int) ModDest::Count);
        for (int i = 0; i < (int) ModDest::Count; ++i)
        {
            const float position = dest.convertTo0to1 ((float) i), step = position * (float) (dest.getNumSteps() - 1);
            const auto name = juce::String (paramInfo (param).choices[(size_t) i]);
            CHECK (entryAt (position) == i);
            CHECK (dest.getText (position, 0) == name);
            CHECK (dest.getAllValueStrings()[i] == name);
            if (format == P::wrapperType_VST3) CHECK (std::abs (step - std::round (step)) < 1.0e-6f); // hosts may round to whole steps
        }
        CHECK (p.getParam (oscParam (0, OscWave)).getNumSteps() == (int) Wave::Count); // the others are as they were
        p.setValue (param, (float) ModDest::WidthB);
        CHECK (juce::roundToInt (p.getValue (param)) == (int) ModDest::WidthB);
    }
}

TEST_CASE ("plugin: locks are kept as text")
{
    ParamLocks a, b;
    a.set (oscParam (0, OscVolume), true);
    a.set (kAmpLinkParam, true);
    a.set (globalParam (GloQuality), true); // not part of a preset
    CHECK (a.count() == 2);
    CHECK (a.toText() == "a1_volume amp_link");
    b.set (lfoParam (0, LfoRate), true);
    b.fromText (a.toText() + " something_new quality");
    CHECK (b.count() == 2 && b.isLocked (oscParam (0, OscVolume)) && b.isLocked (kAmpLinkParam) && ! b.isLocked (lfoParam (0, LfoRate)));
    b.set (kAmpLinkParam, false);
    CHECK (b.toText() == "a1_volume");
    b.clear();
    CHECK (b.count() == 0 && b.toText().isEmpty());
}

TEST_CASE ("plugin: a session comes back exactly, also in another instance")
{
    MigueloProcessor a, b;
    a.prepareToPlay (48000.0, 256);
    Rng rng;
    for (int round = 0; round < 5; ++round)
    {
        randomiseEverything (a, rng);
        a.setModWheelFromGui (0.625f);
        a.editorScale = 1.25f;
        juce::MemoryBlock state;
        a.getStateInformation (state);
        b.setStateInformation (state.getData(), (int) state.getSize());
        CHECK (differences (a, b) == 0);
        juce::MemoryBlock again;
        b.setModWheelFromGui (0.625f);
        b.getStateInformation (again);
        CHECK (again == state); // to the last byte
        CHECK_NEAR (b.editorScale.load(), 1.25f, 0.0f);

        b.prepareToPlay (44100.0, 128);
        juce::AudioBuffer<float> audio (2, 128);
        juce::MidiBuffer midi;
        b.processBlock (audio, midi);
        CHECK_NEAR (b.getTelemetry().modWheel.load(), 0.625f, 1.0e-6f);
    }
    CHECK (! b.getUndoManager().canUndo()); // opening a session is not something to undo
}

TEST_CASE ("plugin: a session of version 1.0 sounds as it did, in an export as well")
{
    constexpr int kOldParams = 253;
    MigueloProcessor a, b;
    Rng rng;
    randomiseEverything (a, rng);
    randomiseEverything (b, rng);
    juce::MemoryBlock state;
    a.getStateInformation (state);
    const auto xml = juce::AudioProcessor::getXmlFromBinary (state.getData(), (int) state.getSize());
    auto* values = xml->getChildByName ("MigueloSynth");
    REQUIRE (values != nullptr && values->getNumChildElements() == kNumParams);
    for (int i = kOldParams; i < kNumParams; ++i)
        values->removeChildElement (values->getChildByAttribute ("id", paramInfo (i).id), true);
    CHECK (values->getNumChildElements() == kOldParams);
    juce::AudioProcessor::copyXmlToBinary (*xml, state);
    b.setStateInformation (state.getData(), (int) state.getSize());

    int different = 0;
    for (int i = 0; i < kNumParams; ++i)
    {
        const float expected = i < kOldParams ? a.getValue (i) : i == kExportUltraParam ? 0.0f : paramInfo (i).def;
        if (! juce::exactlyEqual (b.getValue (i), expected)) ++different;
    }
    CHECK (different == 0);
    CHECK (MigueloProcessor().getValue (kExportUltraParam) >= 0.5f); // a new instance has it on
}

TEST_CASE ("plugin: a host that writes 1.234,5 changes neither sessions nor presets")
{
    struct Commas final : std::numpunct<char>
    {
        char do_decimal_point() const override   { return ','; }
        char do_thousands_sep() const override   { return '.'; }
        std::string do_grouping() const override { return "\3"; }
    };

    MigueloProcessor a, b;
    Rng rng;
    randomiseEverything (a, rng);
    a.editorScale = 1.25f;
    PresetInfo preset;
    for (int i = 0; i < kNumParams; ++i) preset.values[(size_t) i] = a.getValue (i);

    const auto save = [&] { juce::MemoryBlock m; a.getStateInformation (m); return m; };
    const auto text = [&] { return PresetLibrary::toText (PresetLibrary::toJson (preset), true); };
    const auto state = save();
    const auto json = text();

    const auto usual = std::locale::global (std::locale (std::locale(), new Commas)); // for the whole process
    CHECK (save() == state);
    CHECK (text() == json);
    b.setStateInformation (state.getData(), (int) state.getSize());
    CHECK (differences (a, b) == 0);
    std::locale::global (usual);
}

#if JUCE_LINUX || JUCE_BSD
TEST_CASE ("plugin: a VST3 host that deletes it on another thread waits for the message thread")
{
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_VST3);
    auto synth = std::make_unique<MigueloProcessor>();
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);

    std::atomic<bool> gone { false };
    std::thread host ([&] { synth.reset(); gone = true; });
    juce::Thread::sleep (100); // here the message thread could be in the middle of a timer callback
    CHECK (! gone);
    while (! gone) juce::detail::dispatchNextMessageOnSystemQueue (true);
    host.join();
}
#endif

TEST_CASE ("plugin: damaged session data changes nothing and never crashes")
{
    MigueloProcessor p, reference;
    Rng rng;
    randomiseEverything (p, rng);
    juce::MemoryBlock good;
    p.getStateInformation (good);
    reference.setStateInformation (good.getData(), (int) good.getSize());

    p.setStateInformation (nullptr, 0);
    for (int size : { 1, 3, 8, 200 })
    {
        std::vector<char> junk ((size_t) size);
        for (auto& c : junk) c = (char) rng.nextU32();
        p.setStateInformation (junk.data(), size);
    }
    CHECK (differences (p, reference) == 0);

    // Cut off or altered: whatever it makes of it, all values stay legal
    for (int round = 0; round < 150; ++round)
    {
        auto bad = good;
        if (round % 2 == 0) bad.setSize (rng.nextU32() % good.getSize());
        for (int k = 0; k < 10 && bad.getSize() > 0; ++k) static_cast<char*> (bad.getData())[rng.nextU32() % bad.getSize()] = (char) rng.nextU32();
        p.setStateInformation (bad.getData(), (int) bad.getSize());
    }
    bool legal = true;
    for (int i = 0; i < kNumParams; ++i) legal = legal && p.getValue (i) >= paramInfo (i).min && p.getValue (i) <= paramInfo (i).max;
    CHECK (legal);
}

TEST_CASE ("plugin: a session remembers its preset where that is not installed")
{
    const int cutoff = filterParam (0, FltCutoff);
    juce::MemoryBlock state;
    {
        MigueloProcessor p;
        p.setValue (cutoff, 500.0f);
        CHECK (p.getPresets().saveUserPreset ("Traveller", "Lead", "Me", "Hi", {}, false).wasOk());
        p.setValue (cutoff, 2000.0f);
        p.getStateInformation (state);
        CHECK (p.getPresets().deletePreset (p.getPresets().getCurrentIndex()).wasOk());
    }
    MigueloProcessor p;
    p.setStateInformation (state.getData(), (int) state.getSize());
    p.getPresets().update();
    const auto current = p.getPresets().getCurrent();
    CHECK (current.name == "Traveller" && current.category == "Lead" && current.author == "Me" && current.comment == "Hi");
    CHECK (p.getPresets().isModified());
    CHECK (p.getPresets().getCurrentIndex() == -1);
    CHECK_NEAR (p.getValue (cutoff), 2000.0f, 0.1f);
    p.getPresets().revert();
    CHECK_NEAR (p.getValue (cutoff), 500.0f, 0.1f);
    CHECK (! p.getPresets().isModified());
}
