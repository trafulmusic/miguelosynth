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
constexpr int kOldParams = 253; // version 1.0 had this many

void randomiseEverything (MigueloProcessor& p, Rng& rng)
{
    for (int i = 0; i < kNumParams; ++i) p.getParam (i).setValueNotifyingHost (rng.next01());
}

/** How many parameters are not exactly alike. The first steps of the compressor's ratio, whose knob law is very bent, are too small for a
    float: many positions are the same value there, and a session does not move it by a few bits. */
int differences (MigueloProcessor& a, MigueloProcessor& b)
{
    int count = 0;
    for (int i = 0; i < kNumParams; ++i)
    {
        const bool isSame = i == compParam (CmpRatio) ? std::abs (a.getValue (i) - b.getValue (i)) < 1.0e-6f
                                                      : juce::exactlyEqual (a.getValue (i), b.getValue (i))
                                                            && juce::exactlyEqual (a.getParam (i).getValue(), b.getParam (i).getValue());
        if (! isSame && ++count == 1) INFO ("%s: %.9g, %.9g", paramInfo (i).name.c_str(), a.getValue (i), b.getValue (i));
    }
    return count;
}

juce::MemoryBlock saved (MigueloProcessor& p)
{
    juce::MemoryBlock session;
    p.getStateInformation (session);
    return session;
}

void open (MigueloProcessor& p, const juce::MemoryBlock& session)
{
    p.setStateInformation (session.getData(), (int) session.getSize());
    p.update();
}

using Edit = std::function<void (juce::XmlElement& preset, juce::XmlElement& values)>;

juce::MemoryBlock edited (const juce::MemoryBlock& session, int version, const Edit& edit)
{
    const auto xml = juce::AudioProcessor::getXmlFromBinary (session.getData(), (int) session.getSize());
    xml->setAttribute ("version", version);
    if (version < 2) xml->removeAttribute ("exportUltra");
    edit (*xml->getChildByName ("Preset"), *xml->getChildByName ("MigueloSynth"));
    juce::MemoryBlock result;
    juce::AudioProcessor::copyXmlToBinary (*xml, result);
    return result;
}

/** A sound as version 1.0 describes it. */
juce::String withoutNews (PresetInfo sound)
{
    for (int i = 0; i < kNumParams; ++i)
        if (auto& value = sound.values[(size_t) i]; i >= kOldParams || (paramInfo (i).firstChoices > 0 && value >= (float) paramInfo (i).firstChoices)) value = paramInfo (i).def;
    return PresetLibrary::toText (PresetLibrary::toJson (sound), true);
}

/** Version 1.0 loads what it knows, passes on the rest as it is, and describes the preset anew. Then somebody may do something. */
juce::MemoryBlock throughVersion1 (const juce::MemoryBlock& session, const Edit& edit = {})
{
    return edited (session, 1, [&edit] (juce::XmlElement& preset, juce::XmlElement& values)
    {
        preset.removeAttribute ("locks");
        if (PresetInfo original; PresetLibrary::fromJson (juce::JSON::parse (preset.getStringAttribute ("original")), original)) preset.setAttribute ("original", withoutNews (original));
        for (auto* param : values.getChildIterator())
            if (const auto& info = paramInfo (findParam (param->getStringAttribute ("id").toStdString())); info.firstChoices > 0)
                param->setAttribute ("value", std::min ((double) info.firstChoices - 1.0, param->getDoubleAttribute ("value")));
        if (edit) edit (preset, values);
    });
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

TEST_CASE ("plugin: automation of version 1.0 means the same to the last bit")
{
    MigueloProcessor p;
    int different = 0;
    for (int i = 0; i < kOldParams; ++i)
    {
        const auto& info = paramInfo (i);
        if (info.type == ParamType::Float) continue; // see "params: what version 1.1 added..."
        const bool hasGrown = info.firstChoices > 0;
        const float steps = hasGrown ? (float) (info.firstChoices - 1) : info.max - info.min;
        for (int k = 0; k <= 1024; ++k)
        {
            const float n = (float) k / 1024.0f;
            if (hasGrown && juce::exactlyEqual (n * steps - std::floor (n * steps), 0.5f)) continue; // here are the new entries
            const float expected = hasGrown ? std::round (n * steps) : normalisedToValue (info, std::round (n * steps) / steps);
            if (! juce::exactlyEqual (p.getParam (i).convertFrom0to1 (n), expected) && ++different == 1) INFO ("%s at %d/1024", info.name.c_str(), k);
        }
    }
    CHECK (different == 0);
}

TEST_CASE ("plugin: automation of a list that has grown means the same in every format")
{
    using P = juce::AudioProcessor;
    constexpr int param = lfoParam (0, LfoDest1), first = 33; // version 1.0 had this many destinations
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

TEST_CASE ("plugin: a time is locked together with its Sync switch, or a preset could put the other one in its place")
{
    for (const auto& t : kSyncedTimes)
        for (const int touched : { t.free, t.synced })
        {
            ParamLocks locks;
            locks.set (touched, true);
            CHECK (locks.count() == 3 && locks.isLocked (t.free) && locks.isLocked (t.synced) && locks.isLocked (t.sync));
            locks.set (touched, false);
            CHECK (locks.count() == 0);
        }

    // Both sides of the delay have the same switch: it stays locked as long as one of them needs it
    const int sync = delayParam (DlySync);
    ParamLocks locks;
    locks.set (delayParam (DlyMsL), true);
    locks.set (delayParam (DlyDivR), true);
    CHECK (locks.count() == 5);
    locks.set (delayParam (DlyDivL), false);
    CHECK (locks.count() == 3 && locks.isLocked (delayParam (DlyMsR)) && locks.isLocked (sync));
    locks.set (sync, false); // without it the time would not hold
    CHECK (locks.count() == 0);
    locks.set (sync, true); // but it can be alone
    CHECK (locks.count() == 1);
}

TEST_CASE ("plugin: the amp envelopes are locked together with Link, which decides what part B plays")
{
    for (int i = ampEnvParam (0, 0); i < ampEnvParam (kNumParts, 0); ++i)
    {
        ParamLocks locks;
        locks.set (i, true);
        CHECK (locks.count() == 2 && locks.isLocked (i) && locks.isLocked (kAmpLinkParam));
        locks.set (i, false);
        CHECK (locks.count() == 0);
    }
    ParamLocks locks;
    locks.set (ampEnvParam (0, AmpAttack), true);
    locks.set (ampEnvParam (1, AmpDecay), true);
    CHECK (locks.count() == 3);
    locks.set (ampEnvParam (0, AmpAttack), false);
    CHECK (locks.count() == 2 && locks.isLocked (kAmpLinkParam));
    locks.set (kAmpLinkParam, false);
    CHECK (locks.count() == 0);
}

TEST_CASE ("plugin: the host hears of what a song has to remember besides the parameters")
{
    struct Host final : juce::AudioProcessorListener
    {
        int notices = 0;
        void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override {}
        void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails& d) override { notices += d.nonParameterStateChanged ? 1 : 0; }
    } host;
    MigueloProcessor synth;
    synth.addListener (&host);
    synth.getPresets().setLocked ({ oscParam (0, OscVolume), oscParam (0, OscPan) }, true);
    CHECK (host.notices == 1);
    synth.setExportUltra (false);
    synth.setExportUltra (false);
    CHECK (host.notices == 2);
    juce::MemoryBlock state;
    synth.getStateInformation (state);
    synth.setStateInformation (state.getData(), (int) state.getSize());
    CHECK (host.notices == 2); // it knows
    synth.removeListener (&host);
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

TEST_CASE ("plugin: a session of version 1.0 sounds as it did")
{
    MigueloProcessor a, b;
    Rng rng;
    randomiseEverything (a, rng);
    randomiseEverything (b, rng);
    juce::MemoryBlock state;
    a.getStateInformation (state);
    const auto xml = juce::AudioProcessor::getXmlFromBinary (state.getData(), (int) state.getSize());
    xml->setAttribute ("version", 1);
    auto* values = xml->getChildByName ("MigueloSynth");
    REQUIRE (values != nullptr && values->getNumChildElements() == kNumParams);
    values->removeAttribute ("newValuesOf");
    for (int i = kOldParams; i < kNumParams; ++i)
        values->removeChildElement (values->getChildByAttribute ("id", paramInfo (i).id), true);
    CHECK (values->getNumChildElements() == kOldParams);
    juce::AudioProcessor::copyXmlToBinary (*xml, state);
    b.setStateInformation (state.getData(), (int) state.getSize());

    int different = 0;
    for (int i = 0; i < kNumParams; ++i)
    {
        const float expected = i < kOldParams ? a.getValue (i) : paramInfo (i).def;
        if (! juce::exactlyEqual (b.getValue (i), expected)) ++different;
    }
    CHECK (different == 0);
}

TEST_CASE ("plugin: a song that goes through version 1.0 comes back as it was, or without what is new if there is another sound in it by now")
{
    MigueloProcessor synth, other;
    const int width = lfoParam (0, LfoDest1), reverb = lfoParam (1, LfoDest2);
    synth.getPresets().loadFactoryPreset (5);
    synth.setValue (width, (float) ModDest::WidthAB);
    synth.setValue (reverb, (float) ModDest::ReverbMix);
    synth.setValue (oscWidthParam (1), -60.0f);
    synth.setValue (kArpSwingParam, 40.0f);
    synth.setValue (kAmpLinkParam, 1.0f);
    auto session = saved (synth);
    for (int round = 0; round < 2; ++round)
    {
        other.getPresets().loadFactoryPreset (9);
        open (other, throughVersion1 (session));
        CHECK (differences (synth, other) == 0);
        session = saved (other);
    }

    open (other, throughVersion1 (session, [] (juce::XmlElement& preset, juce::XmlElement&) { preset.setAttribute ("name", "Chosen there"); }));
    int different = 0;
    for (int i = 0; i < kNumParams; ++i)
        different += juce::exactlyEqual (other.getValue (i), i == width || i >= kOldParams ? paramInfo (i).def : synth.getValue (i)) ? 0 : 1;
    CHECK (different == 0);
    other.setValue (width, (float) ModDest::WidthB); // and from now on it is a sound like any other
    open (synth, saved (other));
    CHECK (differences (synth, other) == 0);

    // What nobody has touched does not look as if. The text of a preset is not exact enough for the first steps of this knob
    synth.setValue (compParam (CmpRatio), 1.00007f);
    open (synth, edited (saved (synth), 2, [] (juce::XmlElement& preset, juce::XmlElement&) { preset.removeAttribute ("original"); })); // so it is as it was loaded
    open (other, throughVersion1 (saved (synth)));
    CHECK (differences (synth, other) == 0);
    CHECK (! synth.getPresets().isModified() && ! other.getPresets().isModified());
}

TEST_CASE ("plugin: all random sounds have the same name, but after version 1.0 a song knows whether it is another one")
{
    MigueloProcessor synth, there, other;
    for (int round = 0; round < 10; ++round)
    {
        synth.getPresets().randomise (round >= 5);
        there.getPresets().randomise (round >= 5);
        CHECK (synth.getPresets().getCurrent().name == there.getPresets().getCurrent().name);
        for (int i = kOldParams; i < kNumParams; ++i) synth.setValue (i, paramInfo (i).max);
        if (round % 2 > 0) synth.setValue (filterParam (0, FltCutoff), 500.0f); // so that the song describes the original
        const auto session = saved (synth);
        open (other, throughVersion1 (session));
        CHECK (differences (synth, other) == 0);

        open (other, throughVersion1 (session, [&there] (juce::XmlElement& preset, juce::XmlElement& values)
        {
            preset.removeAttribute ("original");
            for (int i = 0; i < kOldParams; ++i)
                values.getChildByAttribute ("id", paramInfo (i).id)->setAttribute ("value", there.getValue (i) < (float) paramInfo (i).firstChoices || paramInfo (i).firstChoices == 0 ? there.getValue (i) : 0.0f);
        }));
        for (int i = kOldParams; i < kNumParams; ++i) CHECK (juce::exactlyEqual (other.getValue (i), paramInfo (i).def));
    }
}

TEST_CASE ("plugin: after version 1.0 a song tells an own preset from the factory's of the same name, and knows what was saved there")
{
    MigueloProcessor synth, other;
    const auto countNews = [&] (bool isFactory) // when somebody has chosen or saved a sound of this name there
    {
        open (other, throughVersion1 (saved (synth), [&] (juce::XmlElement& preset, juce::XmlElement& values)
        {
            preset.setAttribute ("factory", isFactory);
            preset.removeAttribute ("original");
            values.getChildByAttribute ("id", paramInfo (filterParam (0, FltCutoff)).id)->setAttribute ("value", 500.0);
        }));
        int count = 0;
        for (int i = kOldParams; i < kNumParams; ++i) count += juce::exactlyEqual (other.getValue (i), synth.getValue (i)) ? 1 : 0;
        return count;
    };
    for (const bool wasFactory : { false, true })
    {
        synth.getPresets().loadFactoryPreset (5);
        open (synth, edited (saved (synth), 2, [&] (juce::XmlElement& preset, juce::XmlElement&) { preset.setAttribute ("factory", wasFactory); }));
        for (int i = kOldParams; i < kNumParams; ++i) synth.setValue (i, paramInfo (i).max);
        if (! wasFactory) CHECK (countNews (true) == 0);
        synth.setValue (arpParam (ArpWrap), synth.getValue (arpParam (ArpWrap)) > 0.5f ? 0.0f : 1.0f); // a list or a switch, by which it knows the sound
        CHECK (countNews (false) == kNumParams - kOldParams);
    }
}

TEST_CASE ("plugin: after version 1.0, Revert still brings back all of a sound")
{
    const int width = oscWidthParam (0), dest = lfoParam (0, LfoDest1), otherDest = lfoParam (1, LfoDest2), cutoff = filterParam (0, FltCutoff);
    MigueloProcessor synth, other;
    synth.getPresets().loadFactoryPreset (5);
    synth.setValue (width, 40.0f);
    synth.setValue (dest, (float) ModDest::WidthA);
    synth.setValue (otherDest, (float) ModDest::None);
    synth.setValue (cutoff, 2000.0f);
    open (synth, edited (saved (synth), 2, [] (juce::XmlElement& preset, juce::XmlElement&) { preset.removeAttribute ("original"); })); // so it is as it was loaded
    CHECK (! synth.getPresets().isModified());

    const auto check = [&] (const Edit& edit)
    {
        open (other, throughVersion1 (saved (synth), edit));
        CHECK (other.getPresets().isModified());
        other.getPresets().revert();
        other.update();
        CHECK (! other.getPresets().isModified());
        CHECK_NEAR (other.getValue (width), 40.0f, 0.01f);
        CHECK (juce::exactlyEqual (other.getValue (dest), (float) ModDest::WidthA));
        CHECK (juce::exactlyEqual (other.getValue (otherDest), (float) ModDest::None));
        CHECK_NEAR (other.getValue (cutoff), 2000.0f, 1.0f);
    };
    check ([&] (juce::XmlElement& preset, juce::XmlElement& values) // touched there
    {
        PresetInfo original;
        for (int i = 0; i < kNumParams; ++i) original.values[(size_t) i] = synth.getValue (i);
        preset.setAttribute ("original", withoutNews (original));
        values.getChildByAttribute ("id", paramInfo (cutoff).id)->setAttribute ("value", 500.0);
        values.getChildByAttribute ("id", paramInfo (dest).id)->setAttribute ("value", (int) ModDest::VolumeA);
    });
    synth.setValue (width, 10.0f); // here, but only what version 1.0 does not see
    synth.setValue (otherDest, (float) ModDest::WidthB);
    synth.update();
    check ([] (juce::XmlElement& preset, juce::XmlElement&) { preset.removeAttribute ("original"); });
    synth.setValue (dest, (float) ModDest::VolumeA); // or more
    synth.setValue (cutoff, 500.0f);
    check ({});
}

TEST_CASE ("plugin: what a later version has added to a song stays in it as long as its sound, and is not heard here")
{
    MigueloProcessor synth, other;
    synth.getPresets().loadFactoryPreset (5);
    const int unknown = lfoParam (0, LfoDest1), known = lfoParam (1, LfoDest1);
    const auto id = juce::String (paramInfo (unknown).id);
    synth.setValue (unknown, (float) ModDest::None);
    synth.setValue (known, (float) ModDest::WidthAB);
    auto session = edited (saved (synth), 3, [&id] (juce::XmlElement&, juce::XmlElement& values)
    {
        for (const auto* attribute : { "newValue", "loaded" }) values.getChildByAttribute ("id", id)->setAttribute (attribute, (int) ModDest::Count);
        auto* added = values.createNewChildElement ("PARAM");
        added->setAttribute ("id", "of_a_later_version");
        added->setAttribute ("value", 50.0);
    });

    const auto read = [&] { return juce::AudioProcessor::getXmlFromBinary (session.getData(), (int) session.getSize()); };
    const auto isStillThere = [&]
    {
        const auto xml = read();
        const auto* all = xml->getChildByName ("MigueloSynth");
        const auto* param = all->getChildByAttribute ("id", "of_a_later_version");
        const auto* dest = all->getChildByAttribute ("id", id);
        const bool isThere = param != nullptr;
        for (const auto* attribute : { "newValue", "loaded" }) CHECK (dest->getIntAttribute (attribute) == (isThere ? (int) ModDest::Count : 0));
        CHECK (! isThere || juce::exactlyEqual (param->getDoubleAttribute ("value"), 50.0));
        return isThere;
    };
    for (int round = 0; round < 2; ++round)
    {
        other.getPresets().loadFactoryPreset (9);
        open (other, session);
        CHECK (differences (synth, other) == 0);
        session = saved (other);
        CHECK (isStillThere());
    }
    other.setValue (unknown, (float) ModDest::VolumeA); // somebody makes another choice
    session = saved (other);
    CHECK (! read()->getChildByName ("MigueloSynth")->getChildByAttribute ("id", id)->hasAttribute ("newValue"));
    other.setValue (unknown, (float) ModDest::None);
    other.getPresets().loadFactoryPreset (9);
    session = saved (other);
    CHECK (! isStillThere());
}

TEST_CASE ("plugin: whether exports are in Ultra quality belongs to the song, and version 1.0 did not do so")
{
    MigueloProcessor synth, other;
    CHECK (synth.isExportUltra());
    juce::MemoryBlock state;
    for (const bool on : { false, true })
    {
        synth.setExportUltra (on);
        synth.getStateInformation (state);
        other.setExportUltra (! on);
        other.setStateInformation (state.getData(), (int) state.getSize());
        CHECK (other.isExportUltra() == on);
    }
    const auto xml = juce::AudioProcessor::getXmlFromBinary (state.getData(), (int) state.getSize());
    xml->removeAttribute ("exportUltra");
    juce::AudioProcessor::copyXmlToBinary (*xml, state);
    other.setStateInformation (state.getData(), (int) state.getSize());
    CHECK (! other.isExportUltra());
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
