// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt
// The preset library and what an instance does with it.
#include "plugin/PluginProcessor.h"
#include "plugin/RandomPatch.h"
#include "support/CleanFolder.h"
#include "support/MiniTest.h"
#include "support/SylenthFiles.h"

JUCE_BEGIN_IGNORE_WARNINGS_GCC_LIKE ("-Weverything", "-Wshadow")
#include <pluginterfaces/vst/ivstunits.h>
JUCE_END_IGNORE_WARNINGS_GCC_LIKE

#include <atomic>
#include <numeric>
#include <set>
#include <thread>

using namespace miguelo;
using namespace sylenthfiles;

namespace
{
juce::File tempFile (const juce::String& name, const Bytes& content)
{
    const auto file = PresetLibrary::getUserFolder().getSiblingFile (name);
    file.replaceWithData (content.data(), content.size());
    return file;
}

int indexOf (PresetManager& m, const juce::String& name)
{
    for (int i = 0; i < m.getNumPresets(); ++i)
        if (m.getPreset (i).name == name) return i;
    return -1;
}

Bytes bank (std::initializer_list<const char*> names)
{
    std::vector<sy::Patch> patches;
    for (const auto* n : names) patches.push_back (blank (n));
    return fxb (chunkOf (patches), (uint32_t) patches.size());
}
} // namespace

TEST_CASE ("presets: JSON keeps every value")
{
    Rng rng;
    float worst = 0.0f;
    int texts = 0; // values that would read differently
    for (int round = 0; round < 40; ++round)
    {
        PresetInfo a, b;
        a.name = juce::String::fromUTF8 ("Pi\xc3\xb1" "a \"Colada\" \xf0\x9f\x8d\x8c");
        a.category = "Pad";
        if (round % 2 == 0) a.modWheel = rng.next01();
        for (int i = 0; i < kNumParams; ++i)
            a.values[(size_t) i] = paramInfo (i).inPreset ? normalisedToValue (paramInfo (i), rng.next01()) : paramInfo (i).def;
        REQUIRE (PresetLibrary::fromJson (juce::JSON::parse (PresetLibrary::toText (PresetLibrary::toJson (a), round % 3 == 0)), b));
        CHECK (a.name == b.name && a.category == b.category && a.modWheel.has_value() == b.modWheel.has_value());
        for (int i = 0; i < kNumParams; ++i)
        {
            const auto& info = paramInfo (i);
            worst = std::max (worst, std::abs (valueToNormalised (info, a.values[(size_t) i]) - valueToNormalised (info, b.values[(size_t) i])));
            texts += std::abs (a.values[(size_t) i] - b.values[(size_t) i]) > 2.0e-4f * std::max (1.0f, std::abs (a.values[(size_t) i]));
        }
    }
    CHECK_LT (worst, 0.02f); // of the way of a control: only tiny times near 0 lose that much
    CHECK (texts == 0);
}

TEST_CASE ("presets: odd JSON gives legal values or nothing")
{
    PresetInfo p;
    for (const char* text : { "", "{", "[]", "42", "{\"params\": 3}", "{\"name\": \"x\"}" }) CHECK (! PresetLibrary::fromJson (juce::JSON::parse (juce::String (text)), p));
    REQUIRE (PresetLibrary::fromJson (juce::JSON::parse (juce::String (R"({ "params": { "a1_wave": "Accordion", "a1_volume": 1e30, "flt_a_cutoff": "nonsense",
        "from_the_future": 3, "arp_on": "maybe", "delay_ms_l": -5, "a1_pan": null, "a1_note": [1,2], "solo": "Part A" }, "modWheel": 9 })")), p));
    bool legal = true;
    for (int i = 0; i < kNumParams; ++i) legal = legal && p.values[(size_t) i] >= paramInfo (i).min && p.values[(size_t) i] <= paramInfo (i).max;
    CHECK (legal);
    CHECK_NEAR (p.values[(size_t) globalParam (GloSolo)], 0.0f, 0.0f); // not part of a preset
    CHECK_NEAR (*p.modWheel, 1.0f, 0.0f);
}

TEST_CASE ("presets: save, load, overwrite, delete")
{
    const CleanFolder clean;
    MigueloProcessor synth;
    auto& m = synth.getPresets();
    const int factory = m.getNumPresets(), volume = oscParam (0, OscVolume);

    synth.setValue (volume, 33.0f);
    CHECK (m.saveUserPreset ("  ", "Bass", {}, {}, {}, false).failed());
    CHECK (m.saveUserPreset ("Slip / Peel?", "Bass", "Tester", {}, {}, false).wasOk());
    CHECK (m.getNumPresets() == factory + 1);
    CHECK (m.getCurrent().name == "Slip / Peel?");
    CHECK (m.getCurrentIndex() == factory);
    CHECK (! m.getPreset (factory).isFactory);
    CHECK (m.saveUserPreset ("Slip / Peel?", "Bass", {}, {}, {}, false).failed()); // taken

    synth.setValue (volume, 66.0f);
    m.update();
    CHECK (m.isModified());
    CHECK (m.saveUserPreset ("Slip / Peel?", "Bass", {}, {}, {}, true).wasOk());
    CHECK (! m.isModified());
    CHECK (m.getNumPresets() == factory + 1);

    m.initPatch();
    CHECK_NEAR (synth.getValue (volume), 100.0f, 0.0f);
    CHECK (m.getCurrentIndex() == -1);
    m.load (factory);
    CHECK_NEAR (synth.getValue (volume), 66.0f, 1.0e-3f);

    CHECK (m.deletePreset (factory).wasOk());
    CHECK (m.getNumPresets() == factory);
    CHECK (m.getCurrentIndex() == -1);
    CHECK_NEAR (synth.getValue (volume), 66.0f, 1.0e-3f); // the sound stays
    if (factory > 0) CHECK (m.deletePreset (0).failed());
}

TEST_CASE ("presets: a new name, in the list and on the disk")
{
    const CleanFolder clean;
    MigueloProcessor synth;
    auto& m = synth.getPresets();
    for (const char* name : { "Alpha", "Beta" }) CHECK (m.saveUserPreset (name, "Bass", {}, {}, {}, false).wasOk());
    CHECK (m.renamePreset (indexOf (m, "Alpha"), "Beta").failed()); // taken
    CHECK (m.renamePreset (indexOf (m, "Alpha"), "  ").failed());
    CHECK (m.renamePreset (indexOf (m, "Beta"), "Zeta / 2").wasOk()); // the current one
    CHECK (m.getCurrent().name == "Zeta / 2" && m.getCurrentIndex() == indexOf (m, "Zeta / 2"));
    CHECK (indexOf (m, "Beta") < 0 && ! PresetLibrary::getUserFolder().getChildFile ("Beta.miguelo").exists());
    CHECK (PresetLibrary::getUserFolder().getNumberOfChildFiles (juce::File::findFiles) == 2);
    CHECK (m.renamePreset (indexOf (m, "Alpha"), "alpha").wasOk()); // on some systems the same file
    CHECK (indexOf (m, "alpha") >= 0 && m.getCurrent().name == "Zeta / 2");

    PresetLibrary::Imported imported;
    CHECK (m.importFile (tempFile ("Zoo.fxb", bank ({ "PD Zebra", "BS Ape", "LD Cat" })), imported).wasOk());
    const int ape = indexOf (m, "BS Ape");
    m.load (ape + 1);
    CHECK (m.renamePreset (ape, "LD Cat").wasOk()); // two of a name are fine in a bank
    CHECK (m.getPreset (ape).name == "LD Cat" && m.getPreset (ape).number == 2);
    CHECK (m.getCurrentIndex() == ape + 1);
    if (m.getPreset (0).isFactory) CHECK (m.renamePreset (0, "Mine now").failed());
}

TEST_CASE ("presets: sounds go into banks: at the end, before another one, or in its place")
{
    const CleanFolder clean;
    MigueloProcessor synth;
    auto& m = synth.getPresets();
    PresetLibrary::Imported imported;
    CHECK (m.importFile (tempFile ("Zoo.fxb", bank ({ "PD Zebra", "BS Ape" })), imported).wasOk());
    const int first = indexOf (m, "PD Zebra");
    auto names = [&m, first]
    {
        juce::StringArray all;
        for (int i = first; i < m.getNumPresets() && m.getPreset (i).bank == m.getPreset (first).bank; ++i) all.add (m.getPreset (i).name);
        return all.joinIntoString (",");
    };

    m.initPatch();
    synth.setValue (oscParam (0, OscVolume), 44.0f);
    CHECK (m.saveUserPreset ("Mine", "Lead", {}, {}, "Zoo", false).wasOk());
    CHECK (names() == "PD Zebra,BS Ape,Mine");
    CHECK (m.getCurrentIndex() == first + 2 && m.getCurrent().number == 3 && ! m.isModified());
    CHECK (m.saveUserPreset ("Mine", "Lead", {}, {}, "Zoo", false).failed());
    synth.setValue (oscParam (0, OscVolume), 55.0f);
    CHECK (m.saveUserPreset ("Mine", "Lead", {}, {}, "Zoo", true).wasOk());
    CHECK (names() == "PD Zebra,BS Ape,Mine");
    CHECK_NEAR (m.getPreset (first + 2).values[(size_t) oscParam (0, OscVolume)], 55.0f, 1.0e-3f);

    const auto copied = m.getPreset (first + 2);
    CHECK (m.paste (copied, first, false).wasOk());
    CHECK (names() == "Mine,PD Zebra,BS Ape,Mine");
    CHECK (m.getCurrentIndex() == first + 3); // still the one that was saved
    CHECK (m.paste (copied, first + 2, true).wasOk());
    CHECK (names() == "Mine,PD Zebra,Mine,Mine");
    if (m.getPreset (0).isFactory) CHECK (m.paste (copied, 0, true).failed());

    // Among the single ones it becomes another one
    CHECK (m.saveUserPreset ("Mine", "Lead", {}, {}, {}, false).wasOk());
    CHECK (m.paste (copied, m.getCurrentIndex(), false).wasOk());
    CHECK (indexOf (m, "Mine (2)") >= 0 && m.getPreset (indexOf (m, "Mine (2)")).bank.isEmpty());

    // A bank that is not there yet
    CHECK (m.saveUserPreset ("First", "Lead", {}, {}, "Live / 2027", false).wasOk());
    CHECK (m.getCurrent().bank == "Live  2027" || m.getCurrent().bank == "Live 2027");
    CHECK (m.saveUserPreset ("Second", "Lead", {}, {}, m.getCurrent().bank, false).wasOk());
    CHECK (m.getCurrent().number == 2);
    CHECK (PresetLibrary::getUserFolder().findChildFiles (juce::File::findFiles, false, "Live*.miguelobank").size() == 1);
}

TEST_CASE ("presets: programs are the bank of the current preset, 128 at a time")
{
    const CleanFolder clean;
    PresetList sounds (300);
    for (int i = 0; i < 300; ++i)
    {
        getDefaultValues (sounds[(size_t) i].values.data());
        sounds[(size_t) i].name = "Sound " + juce::String (i + 1);
        sounds[(size_t) i].values[(size_t) oscParam (0, OscVolume)] = 0.25f * (float) i;
    }
    CHECK (PresetLibrary::writeBank (PresetLibrary::getUserFolder().getChildFile ("Big.miguelobank"), sounds).wasOk());
    MigueloProcessor synth;
    auto& m = synth.getPresets();
    CHECK (synth.getNumPrograms() >= 1 && synth.getCurrentProgram() == 0);
    m.load (indexOf (m, "Sound 200"));
    CHECK (synth.getCurrentProgram() == 71);
    CHECK (synth.getNumPrograms() == 128);
    CHECK (synth.getProgramName (0) == "Sound 129" && synth.getProgramName (127) == "Sound 256");
    synth.setCurrentProgram (1);
    CHECK (m.getCurrent().name == "Sound 130");
    CHECK_NEAR (synth.getValue (oscParam (0, OscVolume)), 0.25f * 129.0f, 1.0e-3f);

    // What is not in the list keeps the place, and so does a session
    m.initPatch();
    CHECK (synth.getCurrentProgram() == 1);
    m.load (indexOf (m, "Sound 300"));
    CHECK (synth.getNumPrograms() == 44 && synth.getCurrentProgram() == 43);
    synth.setCurrentProgram (44); // there is none
    CHECK (m.getCurrent().name == "Sound 300");
    juce::MemoryBlock state;
    synth.getStateInformation (state);
    MigueloProcessor other;
    other.setStateInformation (state.getData(), (int) state.getSize());
    CHECK (other.getCurrentProgram() == 43);
}

TEST_CASE ("presets: nothing gets lost when the disk does not play along")
{
    const CleanFolder clean;
    MigueloProcessor synth;
    auto& m = synth.getPresets();
    const auto folder = PresetLibrary::getUserFolder();
    CHECK (m.saveUserPreset ("Dear to me", "Bass", {}, {}, {}, false).wasOk());
    const auto file = folder.getChildFile ("Dear to me.miguelo");
    const auto text = file.loadFileAsString();
    CHECK (text.contains ("Dear to me"));
    CHECK (folder.getNumberOfChildFiles (juce::File::findFiles) == 1); // and no temporary ones

    // Something that this version does not know stays in the file
    file.replaceWithText (text.replaceFirstOccurrenceOf ("{", "{ \"fromTheFuture\": [1, 2, 3],"));
    m.rescanUserFolder();
    CHECK (m.renamePreset (indexOf (m, "Dear to me"), "Dearer").wasOk());
    CHECK (folder.getChildFile ("Dearer.miguelo").loadFileAsString().contains ("fromTheFuture"));

    // Nowhere to write to
    const auto blocked = folder.getSiblingFile ("not a folder");
    blocked.replaceWithText ("x");
    CHECK (m.exportPreset (blocked.getChildFile ("Lost.miguelo")).failed());
    CHECK (blocked.loadFileAsString() == "x");
    blocked.deleteFile();
}

TEST_CASE ("presets: names that some system cannot have as a file")
{
    const CleanFolder clean;
    MigueloProcessor synth;
    auto& m = synth.getPresets();
    const int before = m.getNumPresets();
    const char* names[] { "~peel", "CON", "nul.txt", "Arp C", "Arp C#", "...", "a/b:c*d?", ".hidden", "\xf0\x9f\x8d\x8c" };
    for (const auto* name : names) CHECK (m.saveUserPreset (juce::String::fromUTF8 (name), "Bass", {}, {}, {}, false).wasOk());
    CHECK (m.getNumPresets() == before + (int) std::size (names));
    for (const auto* name : names) CHECK (indexOf (m, juce::String::fromUTF8 (name)) >= 0);
    for (const auto& f : PresetLibrary::getUserFolder().findChildFiles (juce::File::findFiles, false))
        CHECK (! f.getFileName().startsWithChar ('.') && ! f.getFileNameWithoutExtension().equalsIgnoreCase ("con"));
}

TEST_CASE ("presets: loading is one step to undo, and A/B keeps two sounds")
{
    const CleanFolder clean;
    MigueloProcessor synth;
    auto& m = synth.getPresets();
    const int volume = oscParam (0, OscVolume);
    synth.setValue (volume, 20.0f);
    CHECK (m.saveUserPreset ("One", "Bass", {}, {}, {}, false).wasOk());
    m.initPatch();
    synth.setValue (volume, 90.0f);
    m.load (indexOf (m, "One"));
    CHECK_NEAR (synth.getValue (volume), 20.0f, 1.0e-3f);
    CHECK (synth.getUndoManager().undo());
    m.update();
    CHECK_NEAR (synth.getValue (volume), 90.0f, 1.0e-3f);
    CHECK (m.getCurrent().name == "Init" && m.isModified());
    CHECK (synth.getUndoManager().redo());
    m.update();
    CHECK_NEAR (synth.getValue (volume), 20.0f, 1.0e-3f);
    CHECK (m.getCurrent().name == "One" && ! m.isModified());

    m.copyActiveToOther();
    m.toggleAB();
    CHECK (m.isShowingB());
    CHECK_NEAR (synth.getValue (volume), 20.0f, 1.0e-3f);
    synth.setValue (volume, 70.0f);
    m.toggleAB();
    CHECK_NEAR (synth.getValue (volume), 20.0f, 1.0e-3f);
    m.toggleAB();
    CHECK_NEAR (synth.getValue (volume), 70.0f, 1.0e-3f);

    // Each side knows its preset
    m.initPatch();
    CHECK (m.getCurrent().name == "Init");
    m.toggleAB();
    CHECK (m.getCurrent().name == "One" && ! m.isShowingB());
    CHECK (m.getCurrentIndex() == indexOf (m, "One"));
    m.toggleAB();
    CHECK (m.getCurrent().name == "Init" && m.getCurrentIndex() == -1);
}

TEST_CASE ("presets: locked parameters keep their value whatever sound comes")
{
    const CleanFolder clean;
    MigueloProcessor synth;
    auto& m = synth.getPresets();
    const int volume = oscParam (0, OscVolume), cutoff = filterParam (0, FltCutoff), main = mixerParam (MixMain), solo = globalParam (GloSolo);
    synth.setValue (volume, 20.0f);
    synth.setValue (cutoff, 500.0f);
    CHECK (m.saveUserPreset ("One", "Bass", {}, {}, "Set", false).wasOk());

    m.initPatch();
    synth.setValue (volume, 90.0f);
    synth.setValue (main, 33.0f);
    synth.setValue (solo, (float) Solo::PartA);
    m.setLocked ({ volume, main, solo }, true);
    m.update();
    CHECK (! m.isModified()); // another preset would not change it either
    const auto isKept = [&] { return std::fabs (synth.getValue (volume) - 90.0f) + std::fabs (synth.getValue (main) - 33.0f) + std::fabs (synth.getValue (solo) - 1.0f) < 1.0e-3f; };

    m.load (indexOf (m, "One"));
    m.update();
    CHECK (isKept() && ! m.isModified() && m.getCurrentIndex() == indexOf (m, "One"));
    CHECK_NEAR (synth.getValue (cutoff), 500.0f, 0.1f);
    m.initPatch();
    CHECK (isKept());
    m.loadProgram (0);
    CHECK (isKept() && m.getCurrent().name == "One");
    m.copyToClipboard (indexOf (m, "One"));
    if (PresetManager::readClipboard().has_value()) CHECK (m.pasteFromClipboard() && isKept()); // there is none without a screen, or while another program has it open
    for (const bool everything : { false, true })
    {
        const auto before = synth.getValue (cutoff);
        m.randomise (everything);
        CHECK (isKept() && ! juce::exactlyEqual (before, synth.getValue (cutoff)));
    }
    m.load (indexOf (m, "One"));
    synth.setValue (cutoff, 900.0f); // and it can still be turned, and undone
    synth.setValue (volume, 80.0f);
    m.update();
    CHECK (m.isModified());
    m.revert();
    CHECK_NEAR (synth.getValue (cutoff), 500.0f, 0.1f);
    CHECK_NEAR (synth.getValue (volume), 80.0f, 1.0e-3f);

    // Undo and A/B bring back exactly what was there
    m.copyActiveToOther();
    synth.setValue (volume, 70.0f);
    m.toggleAB();
    CHECK_NEAR (synth.getValue (volume), 80.0f, 1.0e-3f);
    m.toggleAB();
    CHECK_NEAR (synth.getValue (volume), 70.0f, 1.0e-3f);
    m.setLocked ({ volume, main, solo }, false);
    m.load (indexOf (m, "One"));
    CHECK_NEAR (synth.getValue (volume), 20.0f, 1.0e-3f);
    m.setLocked ({ volume }, true);
    CHECK (synth.getUndoManager().undo());
    CHECK_NEAR (synth.getValue (volume), 70.0f, 1.0e-3f);
    CHECK (synth.getUndoManager().redo());
    CHECK_NEAR (synth.getValue (volume), 20.0f, 1.0e-3f);

    // Whether it is still the preset is worked out anew
    synth.setValue (volume, 77.0f);
    m.load (indexOf (m, "One")); // 77 stays
    m.setLocked ({ volume }, false);
    CHECK (synth.getUndoManager().undo() && synth.getUndoManager().redo());
    m.update();
    CHECK_NEAR (synth.getValue (volume), 77.0f, 1.0e-3f);
    CHECK (m.isModified());
    m.setLocked ({ volume }, true);

    // The preset itself is as it was: without the lock it counts as changed, and Revert brings all of it
    synth.setValue (volume, 60.0f);
    m.load (indexOf (m, "One"));
    CHECK_NEAR (synth.getValue (volume), 60.0f, 1.0e-3f);
    m.setLocked ({ volume }, false);
    m.update();
    CHECK (m.isModified());
    m.revert();
    CHECK_NEAR (synth.getValue (volume), 20.0f, 1.0e-3f);

    // What is saved is the sound of now
    m.initPatch();
    synth.setValue (volume, 45.0f);
    m.setLocked ({ volume }, true);
    m.load (indexOf (m, "One"));
    CHECK (m.saveUserPreset ("Two", "Bass", {}, {}, "Set", false).wasOk());
    CHECK_NEAR (m.getPreset (indexOf (m, "Two")).values[(size_t) volume], 45.0f, 1.0e-3f);
}

TEST_CASE ("presets: a locked amp envelope is what one hears, whether the next sound links the two or not")
{
    const CleanFolder clean;
    MigueloProcessor synth;
    synth.prepareToPlay (48000.0, 512);
    auto& m = synth.getPresets();
    const int attackA = ampEnvParam (0, AmpAttack), releaseA = ampEnvParam (0, AmpRelease), attackB = ampEnvParam (1, AmpAttack), releaseB = ampEnvParam (1, AmpRelease);
    const auto are = [&] (std::initializer_list<std::pair<int, float>> values)
    {
        return std::all_of (values.begin(), values.end(), [&] (const auto& v) { return std::fabs (synth.getValue (v.first) - v.second) < 0.01f * v.second + 1.0e-3f; });
    };
    synth.setValue (oscParam (0, OscVoices), 0.0f); // only part B sounds
    synth.setValue (oscParam (2, OscVoices), 1.0f);
    CHECK (m.saveUserPreset ("Apart", "Pad", {}, {}, "Set", false).wasOk());
    synth.setValue (kAmpLinkParam, 1.0f);
    synth.setValue (attackA, 900.0f);
    synth.setValue (releaseA, 3000.0f);
    synth.setValue (attackB, 5.0f); // nobody hears it
    CHECK (m.saveUserPreset ("Linked", "Pad", {}, {}, "Set", false).wasOk());

    // Part B has one of its own, and keeps it
    m.initPatch();
    synth.setValue (attackB, 60.0f);
    m.setLocked (sectionOf (attackB, false).params, true);
    m.load (indexOf (m, "Linked"));
    m.update();
    CHECK (are ({ { kAmpLinkParam, 0.0f }, { attackA, 900.0f }, { attackB, 60.0f } }) && ! m.isModified());
    m.setLocked ({ kAmpLinkParam }, false);
    CHECK (m.getLocks().count() == 0);

    // Only part A has a locked one: part B plays what it plays in that sound
    m.initPatch();
    synth.setValue (releaseA, 70.0f);
    m.setLocked ({ releaseA }, true);
    m.load (indexOf (m, "Linked"));
    m.update();
    CHECK (are ({ { kAmpLinkParam, 0.0f }, { attackA, 900.0f }, { releaseA, 70.0f }, { attackB, 900.0f }, { releaseB, 3000.0f } }) && ! m.isModified());

    // An export does the same before the parameters have followed
    synth.setNonRealtime (true);
    const auto levelAfter = [&] (int program)
    {
        juce::AudioBuffer<float> audio (2, 512);
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::programChange (1, program), 0);
        midi.addEvent (juce::MidiMessage::noteOn (1, 60, 1.0f), 1);
        for (int i = 0; i < 4; ++i) { synth.processBlock (audio, midi); midi.clear(); }
        const float level = audio.getMagnitude (0, 512);
        synth.reset();
        return level;
    };
    const float fast = levelAfter (0), slow = levelAfter (1); // after 40 ms
    CHECK (fast > 0.05f && slow < 0.2f * fast);
    synth.update();
    CHECK (m.getCurrent().name == "Linked" && are ({ { attackB, 900.0f }, { releaseA, 70.0f } }));
    synth.setNonRealtime (false);

    // Without the lock it is not that preset any more, and Revert brings back all of it
    m.setLocked ({ releaseA }, false);
    m.update();
    CHECK (m.isModified());
    m.revert();
    CHECK (are ({ { kAmpLinkParam, 1.0f }, { attackA, 900.0f }, { releaseA, 3000.0f }, { attackB, 5.0f } }));

    // While they are linked, a lock counts for both parts
    synth.setValue (releaseA, 4000.0f);
    m.setLocked ({ releaseA }, true);
    m.load (indexOf (m, "Apart"));
    m.update();
    CHECK (are ({ { kAmpLinkParam, 1.0f }, { releaseA, 4000.0f } }) && ! m.isModified());
}

TEST_CASE ("presets: a locked parameter that keeps its value does not get into the automation of the host")
{
    struct Host final : juce::AudioProcessorListener
    {
        std::array<int, (size_t) kNumParams> moves {};
        void audioProcessorParameterChanged (juce::AudioProcessor*, int index, float) override { ++moves[(size_t) index]; }
        void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails&) override {}
    } host;
    MigueloProcessor synth;
    auto& m = synth.getPresets();
    std::vector<int> all;
    for (int i = 0; i < kNumParams; ++i)
        if (paramInfo (i).inPreset) all.push_back (i);
    Rng rng;
    for (int round = 0; round < 20; ++round)
    {
        for (const int i : all) synth.getParam (i).setValueNotifyingHost (rng.next01());
        m.setLocked (all, true);
        synth.addListener (&host);
        m.loadFactoryPreset (round);
        synth.removeListener (&host);
        m.setLocked (all, false);
    }
    CHECK (std::accumulate (host.moves.begin(), host.moves.end(), 0) == 0);
}

TEST_CASE ("presets: what the host moves while a sound is loaded stays there if it is locked")
{
    const CleanFolder clean;
    struct Host final : juce::AudioProcessorListener
    {
        explicit Host (MigueloProcessor& s) : synth (s) { synth.addListener (this); }
        ~Host() override { synth.removeListener (this); }
        void audioProcessorParameterChanged (juce::AudioProcessor*, int param, float) override
        {
            if (param != oscParam (0, OscVolume)) return;
            std::thread ([this]
            {
                auto& locked = synth.getParam (mixerParam (MixMain));
                if (synth.addAutomation (mixerParam (MixMain), 0, 0.9f, false)) locked.setValueNotifyingHost (0.9f);
            }).join();
        }
        void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails&) override {}
        MigueloProcessor& synth;
    };
    enum { byHand, fromList, byMidi };
    for (const bool isExport : { false, true })
        for (const int how : { byHand, fromList, byMidi })
        {
            MigueloProcessor synth;
            synth.setNonRealtime (isExport);
            synth.prepareToPlay (48000.0, 512);
            auto& m = synth.getPresets();
            m.initPatch();
            synth.setValue (oscParam (0, OscVolume), 20.0f);
            synth.setValue (mixerParam (MixMain), 50.0f);
            m.setLocked ({ mixerParam (MixMain) }, true);
            m.update();
            juce::AudioBuffer<float> audio (2, 512);
            juce::MidiBuffer midi;
            synth.processBlock (audio, midi);
            {
                const Host host (synth);
                if (how == byHand)   m.load (0);
                if (how == fromList) synth.setCurrentProgram (0);
                if (how == byMidi)
                {
                    midi.addEvent (juce::MidiMessage::programChange (1, 0), 0);
                    synth.processBlock (audio, midi);
                    synth.update();
                }
            }
            synth.processBlock (audio, midi);
            synth.update();
            CHECK (m.getCurrentProgram() == 0 && ! juce::exactlyEqual (synth.getValue (oscParam (0, OscVolume)), 20.0f));
            CHECK_NEAR (synth.getValue (mixerParam (MixMain)), 90.0f, 1.0e-3f);
        }
}

TEST_CASE ("presets: a controller moves what is locked, also right before a program change")
{
    const int main = mixerParam (MixMain); // controller 7
    for (const bool isExport : { false, true })
        for (const bool isLocked : { false, true })
        {
            MigueloProcessor synth;
            synth.prepareToPlay (48000.0, 512);
            synth.setNonRealtime (isExport);
            synth.setValue (main, 70.0f);
            synth.getPresets().setLocked ({ main }, isLocked);
            juce::AudioBuffer<float> audio (2, 512);
            juce::MidiBuffer midi;
            midi.addEvent (juce::MidiMessage::controllerEvent (1, 7, 10), 0);
            midi.addEvent (juce::MidiMessage::programChange (1, 3), 0);
            synth.processBlock (audio, midi);
            synth.update();
            const float moved = normalisedToValue (paramInfo (main), 10.0f / 127.0f), preset = PresetLibrary::getFactoryPresets()[3].values[(size_t) main];
            CHECK (synth.getPresets().getCurrent().name == PresetLibrary::getFactoryPresets()[3].name);
            CHECK_NEAR (synth.getValue (main), isLocked ? moved : preset, 1.0e-3f);
        }
}

TEST_CASE ("presets: a session remembers the locks, and what the preset was like without them")
{
    const CleanFolder clean;
    juce::MemoryBlock session, old;
    const int volume = oscParam (0, OscVolume);
    MigueloProcessor synth;
    synth.getPresets().loadFactoryPreset (5);
    const float original = synth.getValue (volume);
    synth.getStateInformation (old);
    synth.setValue (volume, original < 50.0f ? 77.0f : 22.0f);
    const float mine = synth.getValue (volume);
    synth.getPresets().setLocked ({ volume, mixerParam (MixMain) }, true);
    synth.getPresets().loadFactoryPreset (5);
    synth.getStateInformation (session);

    MigueloProcessor other;
    other.setStateInformation (session.getData(), (int) session.getSize());
    auto& m = other.getPresets();
    m.update();
    CHECK (m.getLocks().count() == 2 && m.getLocks().isLocked (volume));
    CHECK (! m.isModified());
    CHECK_NEAR (other.getValue (volume), mine, 1.0e-3f);
    m.loadFactoryPreset (6);
    CHECK_NEAR (other.getValue (volume), mine, 1.0e-3f);
    other.setStateInformation (session.getData(), (int) session.getSize());
    m.setLocked ({ volume }, false);
    m.revert();
    CHECK_NEAR (other.getValue (volume), original, 1.0e-3f);

    other.setStateInformation (old.getData(), (int) old.getSize()); // one without any
    CHECK (m.getLocks().count() == 0);
}

TEST_CASE ("presets: undo takes back one thing at a time, and only what the user did")
{
    const CleanFolder clean;
    MigueloProcessor synth;
    synth.prepareToPlay (48000.0, 64);
    auto& m = synth.getPresets();
    auto& history = synth.getUndoManager();
    const int volume = oscParam (0, OscVolume), cutoff = filterCtrlParam (FcCutoff), solo = globalParam (GloSolo);
    synth.setValue (volume, 20.0f);
    CHECK (m.saveUserPreset ("One", "Bass", {}, {}, {}, false).wasOk());
    m.initPatch();
    m.load (indexOf (m, "One"));

    // A fader of the MIDI keyboard, many moves long, is not part of loading the preset
    juce::AudioBuffer<float> audio (2, 64);
    const float before = synth.getValue (cutoff);
    for (int value : { 30, 60, 90 })
    {
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::controllerEvent (1, 74, value), 0);
        synth.processBlock (audio, midi);
        synth.update();
    }
    CHECK_GT (synth.getValue (cutoff), before + 10.0f);
    CHECK (history.undo());
    CHECK_NEAR (synth.getValue (cutoff), before, 1.0e-3f);
    CHECK (m.getCurrent().name == "One");
    CHECK_NEAR (synth.getValue (volume), 20.0f, 1.0e-3f);

    // Two faders that move together leave one entry each time, however long they do
    history.beginNewTransaction();
    const float resonance = synth.getValue (filterCtrlParam (FcReso));
    for (int value = 0; value < 100; ++value)
    {
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::controllerEvent (1, 74, value), 0);
        midi.addEvent (juce::MidiMessage::controllerEvent (1, 71, value), 0);
        synth.processBlock (audio, midi);
        synth.update();
    }
    CHECK_GT (synth.getValue (filterCtrlParam (FcReso)), resonance);
    CHECK (history.getNumActionsInCurrentTransaction() == 1);
    CHECK (history.undo());
    CHECK_NEAR (synth.getValue (cutoff), before, 1.0e-3f);
    CHECK_NEAR (synth.getValue (filterCtrlParam (FcReso)), resonance, 1.0e-3f);

    // Neither is a switch
    synth.setValue (solo, 1.0f);
    history.beginNewTransaction();
    CHECK (history.undo());
    CHECK_NEAR (synth.getValue (solo), 0.0f, 0.0f);
    CHECK (m.getCurrent().name == "One");

    // What the host automates is not the user's work. It does not cost them what they could redo either.
    CHECK (history.canRedo());
    for (int i = 0; i < 100; ++i)
    {
        synth.getParam (cutoff).setValueNotifyingHost (0.01f * (float) i);
        synth.update();
    }
    synth.getState().copyState();
    CHECK (history.canRedo());
    CHECK (history.redo());
    CHECK_NEAR (synth.getValue (solo), 1.0f, 0.0f);
}

TEST_CASE ("presets: an export follows a program change at once")
{
    const CleanFolder clean;
    MigueloProcessor synth;
    synth.prepareToPlay (48000.0, 512);
    auto& m = synth.getPresets();
    m.initPatch();
    CHECK (m.saveUserPreset ("Loud", "Bass", {}, {}, "Set", false).wasOk());
    synth.setValue (oscParam (0, OscVolume), 0.0f);
    CHECK (m.saveUserPreset ("Mute", "Bass", {}, {}, "Set", false).wasOk());

    // No update(): the audio is far ahead of the timer that would call it
    const auto levelAfter = [&] (int program)
    {
        juce::AudioBuffer<float> audio (2, 512);
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::programChange (1, program), 0);
        midi.addEvent (juce::MidiMessage::noteOn (1, 60, 1.0f), 1);
        synth.processBlock (audio, midi);
        for (int i = 0; i < 10; ++i) synth.processBlock (audio, midi = {});
        const float level = audio.getMagnitude (0, 512);
        midi.addEvent (juce::MidiMessage::noteOff (1, 60), 0);
        for (int i = 0; i < 20; ++i) { synth.processBlock (audio, midi); midi.clear(); }
        return level;
    };
    CHECK_LT (levelAfter (0), 1.0e-6f); // in real time only update() loads it
    synth.setNonRealtime (true);
    CHECK_GT (levelAfter (0), 0.05f);
    CHECK_LT (levelAfter (1), 1.0e-6f);
    CHECK_GT (levelAfter (0), 0.05f);
    synth.update(); // now the parameters follow
    CHECK (m.getCurrent().name == "Loud");
    CHECK_GT (levelAfter (0), 0.05f);

    // What the song automates after that counts, although the timer has not loaded anything yet
    synth.setValue (mixerParam (MixMain), 70.0f);
    CHECK_LT (levelAfter (1), 1.0e-6f);
    CHECK_GT (levelAfter (0), 0.05f);
    synth.getParam (mixerParam (MixMain)).setValueNotifyingHost (0.0f);
    juce::AudioBuffer<float> audio (2, 512);
    juce::MidiBuffer note;
    note.addEvent (juce::MidiMessage::noteOn (1, 60, 1.0f), 0);
    for (int i = 0; i < 10; ++i) { synth.processBlock (audio, note); note.clear(); }
    CHECK_LT (audio.getMagnitude (0, 512), 1.0e-3f);

    // Locks count as well, before and after the parameters have followed
    synth.update();
    synth.setValue (mixerParam (MixMain), 70.0f);
    synth.setValue (oscParam (0, OscVolume), 0.0f);
    m.setLocked ({ oscParam (0, OscVolume) }, true);
    CHECK_LT (levelAfter (0), 1.0e-6f);
    synth.update();
    CHECK (m.getCurrent().name == "Loud");
    CHECK_LT (levelAfter (0), 1.0e-6f);
    m.setLocked ({ oscParam (0, OscVolume) }, false);
    CHECK_GT (levelAfter (0), 0.05f);
}

TEST_CASE ("presets: an export is in Ultra quality without touching the parameter")
{
    const auto render = [] (bool isExport, Quality quality, bool always)
    {
        MigueloProcessor synth;
        synth.setValue (oscParam (0, OscRetrig), 1.0f);
        synth.setValue (filterParam (0, FltDrive), 80.0f);
        synth.setValue (globalParam (GloQuality), (float) quality);
        synth.setExportUltra (always);
        synth.setNonRealtime (isExport);
        synth.prepareToPlay (48000.0, 512);
        juce::AudioBuffer<float> audio (2, 512);
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::noteOn (1, 93, 1.0f), 0);
        std::vector<float> all;
        for (int i = 0; i < 10; ++i)
        {
            synth.processBlock (audio, midi);
            midi.clear();
            all.insert (all.end(), audio.getReadPointer (0), audio.getReadPointer (0) + 512);
        }
        CHECK (juce::roundToInt (synth.getValue (globalParam (GloQuality))) == (int) quality);
        return all;
    };
    const auto eco = render (false, Quality::Eco, true), ultra = render (false, Quality::Ultra, true);
    CHECK (eco != ultra);
    CHECK (render (true, Quality::Eco, true) == ultra);
    CHECK (render (true, Quality::Eco, false) == eco);
}

namespace
{
/** What a VST3 host offers a plugin that has a list of programs. */
struct ProgramListener final : Steinberg::Vst::IUnitHandler
{
    int notices = 0;

    Steinberg::tresult PLUGIN_API queryInterface (const Steinberg::TUID id, void** result) override
    {
        const bool known = std::memcmp (id, Steinberg::Vst::IUnitHandler_iid, sizeof (Steinberg::TUID)) == 0;
        *result = known ? this : nullptr;
        return known ? Steinberg::kResultOk : Steinberg::kNoInterface;
    }
    Steinberg::uint32 PLUGIN_API addRef() override  { return 1; }
    Steinberg::uint32 PLUGIN_API release() override { return 1; }
    Steinberg::tresult PLUGIN_API notifyUnitSelection (Steinberg::Vst::UnitID) override { return Steinberg::kResultOk; }
    Steinberg::tresult PLUGIN_API notifyProgramListChange (Steinberg::Vst::ProgramListID, Steinberg::int32) override
    {
        ++notices;
        return Steinberg::kResultOk;
    }
};
}

TEST_CASE ("presets: VST3 hosts hear when the programs have other names")
{
    const CleanFolder clean;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_VST3);
    MigueloProcessor synth;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    ProgramListener host;
    synth.getVST3ClientExtensions()->setIComponentHandler (&host);
    auto& m = synth.getPresets();
    for (const char* name : { "One", "Two" }) CHECK (m.saveUserPreset (name, "Bass", {}, {}, "Set", false).wasOk());
    synth.update();
    CHECK (host.notices == 1 && synth.getProgramName (1) == "Two" && synth.getNumPrograms() == 128);
    m.load (indexOf (m, "One"));
    synth.update();
    CHECK (host.notices == 1);
    CHECK (m.renamePreset (indexOf (m, "Two"), "Three").wasOk());
    synth.update();
    CHECK (host.notices == 2 && synth.getProgramName (1) == "Three");
    m.loadFactoryPreset (0);
    synth.update();
    CHECK (host.notices == (PresetLibrary::getFactoryPresets().empty() ? 2 : 3));
}

TEST_CASE ("presets: hosts that read the list of programs only once always see the factory's")
{
    if (PresetLibrary::getFactoryPresets().size() < 2) return;
    const CleanFolder clean;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_AudioUnit);
    MigueloProcessor synth;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    const auto& factory = PresetLibrary::getFactoryPresets();
    const auto second = factory[1].name;
    CHECK (synth.getPresets().saveUserPreset ("Mine", "Bass", {}, {}, "Set", false).wasOk());
    CHECK (synth.getProgramName (1) == second);
    CHECK (synth.getCurrentProgram() == synth.getNumPrograms() && synth.getProgramName (synth.getCurrentProgram()) == "Mine"); // Apple's code takes no number below zero
    synth.setCurrentProgram (1);
    CHECK (synth.getPresets().getCurrent().name == second && synth.getCurrentProgram() == 1);

    // All of them, also those after the 128 that a program change can choose from
    const int last = (int) factory.size() - 1;
    CHECK (synth.getNumPrograms() == last + 1);
    synth.setCurrentProgram (last);
    CHECK (synth.getPresets().getCurrent().name == factory[(size_t) last].name && synth.getCurrentProgram() == last);
    juce::MemoryBlock state;
    synth.getStateInformation (state);
    synth.setCurrentProgram (0);
    CHECK (synth.getCurrentProgram() == 0);
    synth.setStateInformation (state.getData(), (int) state.getSize());
    CHECK (synth.getCurrentProgram() == last && synth.getProgramName (last) == factory[(size_t) last].name);
}

TEST_CASE ("presets: an Audio Unit's host that chooses one on another thread has it at once, and Undo takes it back")
{
    if (PresetLibrary::getFactoryPresets().size() < 6) return;
    const CleanFolder clean;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_AudioUnit);
    MigueloProcessor synth;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    const auto before = synth.getPresets().getCurrent().name;
    juce::String found;
    std::atomic<bool> done { false };
    std::thread host ([&]
    {
        synth.setCurrentProgram (5);
        found = synth.getPresets().getCurrent().name;
        done = true;
    });
    while (! done) { juce::Thread::sleep (5); synth.update(); } // the timer does it otherwise
    host.join();
    CHECK (found == PresetLibrary::getFactoryPresets()[5].name && found != before);
    CHECK (synth.getUndoManager().undo() && synth.getPresets().getCurrent().name == before);
}

TEST_CASE ("presets: an Audio Unit's host that chooses one while an older one is being loaded does not get the older one")
{
    if (PresetLibrary::getFactoryPresets().size() < 7) return;
    const CleanFolder clean;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_AudioUnit);
    MigueloProcessor synth;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    synth.prepareToPlay (48000.0, 64);
    juce::AudioBuffer<float> audio (2, 64);
    juce::MidiBuffer midi;
    midi.addEvent (juce::MidiMessage::programChange (1, 5), 0); // the older one comes from a keyboard
    synth.processBlock (audio, midi);

    juce::String found;
    std::atomic<bool> done { false };
    std::thread host;
    struct Once final : juce::AudioProcessorValueTreeState::Listener
    {
        std::function<void()> action;
        void parameterChanged (const juce::String&, float) override { if (const auto f = std::exchange (action, nullptr)) f(); }
    } whileLoading;
    whileLoading.action = [&]
    {
        host = std::thread ([&]
        {
            synth.setCurrentProgram (6);
            found = synth.getPresets().getCurrent().name;
            done = true;
        });
        juce::Thread::sleep (30); // until it waits
    };
    for (const auto& info : paramTable()) synth.getState().addParameterListener (juce::String (info.id), &whileLoading);
    for (int i = 0; i < 100 && ! done; ++i) { synth.update(); juce::Thread::sleep (5); }
    for (const auto& info : paramTable()) synth.getState().removeParameterListener (juce::String (info.id), &whileLoading);
    REQUIRE (host.joinable());
    host.join();
    CHECK (found == PresetLibrary::getFactoryPresets()[6].name);
}

TEST_CASE ("presets: imports a Sylenth1 preset and loads it")
{
    const CleanFolder clean;
    MigueloProcessor synth;
    auto& m = synth.getPresets();
    auto patch = blank ("BS Test Tube");
    patch.raw[sy::OscA1 + sy::OscVoiceCounts] = 0.5f;
    patch.raw[sy::MiscSlots + 2] = 2.0f / 11.0f; // uses the wheel
    patch.raw[sy::ModWheel] = 0.75f;
    const auto file = tempFile ("whatever.fxp", fxp (chunkOf ({ patch })));

    PresetLibrary::Imported imported;
    CHECK (m.importFile (file, imported).wasOk());
    CHECK (imported.count == 1);
    CHECK (m.getCurrent().name == "BS Test Tube");
    CHECK (m.getCurrent().category == "Bass");
    CHECK_NEAR (synth.getValue (oscParam (0, OscVoices)), 4.0f, 0.0f);

    synth.prepareToPlay (48000.0, 64);
    juce::AudioBuffer<float> audio (2, 64);
    juce::MidiBuffer midi;
    synth.processBlock (audio, midi);
    CHECK_NEAR (synth.getTelemetry().modWheel.load(), 0.75f, 1.0e-6f);
    m.initPatch();

    // A second time: the same file, not a copy
    const int before = m.getNumPresets();
    CHECK (m.importFile (file, imported).wasOk());
    CHECK (m.getNumPresets() == before);
    CHECK (m.getPreset (m.getNumPresets() - 1).comment == "Imported from whatever.fxp");
    file.deleteFile();

    // Of a newer version, with values that nobody here knows
    const auto newer = tempFile ("newer.fxp", fxp (chunkOf ({ patch }, 9999, sy::kNumValues + 3)));
    CHECK (m.importFile (newer, imported).wasOk() && m.getCurrent().name == "BS Test Tube");
    CHECK (m.getCurrent().comment.startsWith ("Imported from newer.fxp, made with a newer version"));
    newer.deleteFile();
}

TEST_CASE ("presets: what was imported is found again, also with accents that are characters of their own, as Macs write them")
{
    const CleanFolder clean;
    MigueloProcessor synth;
    auto& m = synth.getPresets();
    PresetLibrary::Imported imported;
    const auto dropped = tempFile (juce::String (u8"An\u0303os 80.fxb"), bank ({ "PD Zebra", "BS Ape" }));
    CHECK (m.importFile (dropped, imported).wasOk());
    int found = 0;
    for (int i = 0; i < m.getNumPresets(); ++i) found += m.getPreset (i).file == imported.file;
    CHECK (found == 2);

   #if JUCE_MAC
    const auto first = imported.file; // the Finder drops the name as it is on the disk, but in a list of files it has whole letters
    CHECK (m.importFile (juce::File (dropped.getFullPathName().convertToPrecomposedUnicode()), imported).wasOk());
    CHECK (imported.file == first);
   #endif

    CHECK (m.importFile (tempFile (juce::String (u8"Cancio\u0301n.fxp"), fxp (chunkOf ({ blank ("Init") }))), imported).wasOk());
    CHECK (m.getCurrent().file == imported.file && m.getCurrent().name.startsWith ("Canci"));
}

TEST_CASE ("presets: imports a Sylenth1 bank in order, for all instances")
{
    const CleanFolder clean;
    MigueloProcessor one, two;
    auto& m = one.getPresets();
    const int before = m.getNumPresets(), other = two.getPresets().getNumPresets();
    const auto file = tempFile ("Zoo.fxb", bank ({ "PD Zebra", "BS Ape", "Init", "LD Cat", "BS Ape" }));
    PresetLibrary::Imported imported;
    CHECK (m.importFile (file, imported).wasOk());
    CHECK (imported.count == 4);
    REQUIRE (m.getNumPresets() == before + 4);
    const char* names[] { "PD Zebra", "BS Ape", "LD Cat", "BS Ape" };
    for (int i = 0; i < 4; ++i)
    {
        CHECK (m.getPreset (before + i).name == names[i]);
        CHECK (m.getPreset (before + i).bank == "Zoo");
    }
    CHECK (m.getPreset (before).category == "Pad");

    CHECK (two.getPresets().getNumPresets() == other); // still its old view, safe to use
    two.getPresets().rescanUserFolder();
    CHECK (two.getPresets().getNumPresets() == before + 4);

    // Program changes count within the bank; two sounds of the same name are told apart
    m.load (before + 1);
    m.loadProgram (3);
    CHECK (m.getCurrentIndex() == before + 3);
    m.rescanUserFolder();
    CHECK (m.getCurrentIndex() == before + 3);
    m.loadProgram (4);
    CHECK (m.getCurrentIndex() == before + 3); // there is none
    m.loadPrevious();
    CHECK (m.getCurrentIndex() == before + 2);

    // Taking a sound out of a bank, and the last ones
    CHECK (m.deletePreset (before + 1).wasOk());
    CHECK (m.getNumPresets() == before + 3);
    CHECK (m.getPreset (before + 1).name == "LD Cat");
    CHECK (m.getCurrentIndex() == before + 1); // it moved up
    for (int i = 0; i < 3; ++i) CHECK (m.deletePreset (before).wasOk());
    CHECK (m.getNumPresets() == before);
    file.deleteFile();
}

TEST_CASE ("presets: imports a whole folder")
{
    const CleanFolder clean;
    MigueloProcessor synth;
    auto& m = synth.getPresets();
    const int before = m.getNumPresets();
    const auto pack = PresetLibrary::getUserFolder().getSiblingFile ("Tropical Pack");
    auto put = [&pack] (const char* path, const Bytes& content)
    {
        const auto file = pack.getChildFile (path);
        file.getParentDirectory().createDirectory();
        file.replaceWithData (content.data(), content.size());
    };
    put ("Basses/BS 10.fxp", fxp (chunkOf ({ blank ("BS Ten") })));
    put ("Basses/BS 2.FXP", fxp (chunkOf ({ blank ("BS Two") })));
    put ("Basses/readme.txt", Bytes (20, 'x'));
    put ("Leads/broken.fxp", Bytes (200, 7));
    put ("Loose.fxp", fxp (chunkOf ({ blank ("LD Loose") })));
    put ("Banks/Zoo.fxb", bank ({ "PD Zebra", "BS Ape" }));

    PresetLibrary::Imported imported;
    CHECK (m.importFile (pack, imported).wasOk());
    CHECK (imported.count == 5 && imported.skipped == 1);
    REQUIRE (m.getNumPresets() == before + 5);
    const std::pair<const char*, const char*> expected[] { { "Tropical Pack", "LD Loose" }, { "Tropical Pack - Basses", "BS Two" }, { "Tropical Pack - Basses", "BS Ten" },
                                                           { "Zoo", "PD Zebra" }, { "Zoo", "BS Ape" } };
    for (int i = 0; i < 5; ++i)
    {
        CHECK (m.getPreset (before + i).bank == expected[i].first);
        CHECK (m.getPreset (before + i).name == expected[i].second);
    }

    // Again: nothing new. And what is already ours is not imported into itself.
    CHECK (m.importFile (pack, imported).wasOk());
    CHECK (m.importFile (PresetLibrary::getUserFolder(), imported).failed());
    CHECK (m.getNumPresets() == before + 5);

    pack.getChildFile ("Leads").copyDirectoryTo (pack.getSiblingFile ("Nothing useful"));
    CHECK (m.importFile (pack.getSiblingFile ("Nothing useful"), imported).failed());
    pack.getSiblingFile ("Nothing useful").deleteRecursively();
    pack.deleteRecursively();
}

TEST_CASE ("presets: deletes a whole bank and nothing else")
{
    const CleanFolder clean;
    MigueloProcessor synth;
    auto& m = synth.getPresets();
    const int before = m.getNumPresets();
    CHECK (m.saveUserPreset ("Mine", "Bass", {}, {}, {}, false).wasOk());
    PresetLibrary::Imported imported;
    for (const char* name : { "Zoo.fxb", "Farm.fxb" })
    {
        const auto file = tempFile (name, bank ({ "PD Zebra", "BS Ape" }));
        CHECK (m.importFile (file, imported).wasOk());
        file.deleteFile();
    }
    const auto folder = PresetLibrary::getUserFolder();
    folder.getChildFile ("Live set").createDirectory();
    folder.getChildFile ("Mine.miguelo").copyFileTo (folder.getChildFile ("Live set/Stage.miguelo"));
   #if ! JUCE_WINDOWS
    folder.getChildFile ("Live set/.DS_Store").create(); // the Finder has shown it
   #endif
    m.rescanUserFolder();
    REQUIRE (m.getNumPresets() == before + 6);

    CHECK (m.deleteBank ("Zoo").wasOk());
    CHECK (m.getNumPresets() == before + 4);
    CHECK (folder.getChildFile ("Farm.miguelobank").existsAsFile() && ! folder.getChildFile ("Zoo.miguelobank").exists());
    CHECK (m.deleteBank ("Live set").wasOk());
    CHECK (! folder.getChildFile ("Live set").exists());
    CHECK (m.deleteBank ({}).wasOk()); // the user's single presets are not a bank
    CHECK (m.getNumPresets() == before + 3 && indexOf (m, "Mine") >= 0);
}

TEST_CASE ("presets: two banks of the same name live side by side, and neither is imported twice")
{
    const CleanFolder clean;
    MigueloProcessor synth;
    auto& m = synth.getPresets();
    const int before = m.getNumPresets();
    PresetLibrary::Imported imported;
    for (int round = 0; round < 2; ++round)
        for (const char* name : { "BS One", "BS Other" })
        {
            const auto file = tempFile ("Twin.fxb", bank ({ name, "PD Same" }));
            CHECK (m.importFile (file, imported).wasOk());
            file.deleteFile();
        }
    CHECK (m.getNumPresets() == before + 4);
    CHECK (indexOf (m, "BS One") >= 0 && indexOf (m, "BS Other") >= 0);
}

TEST_CASE ("presets: a full Sylenth1 bank is there in no time")
{
    const CleanFolder clean;
    MigueloProcessor synth;
    auto& m = synth.getPresets();
    std::vector<sy::Patch> patches;
    Rng rng;
    for (int i = 0; i < 512; ++i)
    {
        patches.push_back (blank (juce::String (i).toRawUTF8()));
        for (int k = sy::EnvLfoAmounts; k < sy::MiscSlots; ++k) patches.back().raw[(size_t) k] = rng.next01();
    }
    const auto file = tempFile ("Full.fxb", fxb (chunkOf (patches), 512));
    const int before = m.getNumPresets();
    PresetLibrary::Imported imported;
    const auto start = juce::Time::getMillisecondCounterHiRes();
    CHECK (m.importFile (file, imported).wasOk());
    CHECK (m.deletePreset (before + 200).wasOk());
    const auto seconds = 0.001 * (juce::Time::getMillisecondCounterHiRes() - start);
    INFO ("512 sounds imported, one deleted: %.2f s", seconds);
    CHECK_LT (seconds, 5.0);
    CHECK (m.getNumPresets() == before + 511);
    file.deleteFile();
}

TEST_CASE ("presets: a folder that takes the name of a bank does not get mixed up with it")
{
    const CleanFolder clean;
    MigueloProcessor synth;
    auto& m = synth.getPresets();
    const auto folder = PresetLibrary::getUserFolder();
    const int before = m.getNumPresets();
    CHECK (m.saveUserPreset ("In the bank", "Bass", {}, {}, "Live set", false).wasOk());
    CHECK (m.saveUserPreset ("Mine", "Bass", {}, {}, {}, false).wasOk());
    folder.getChildFile ("Live set").createDirectory(); // while the bank is known already
    folder.getChildFile ("Mine.miguelo").copyFileTo (folder.getChildFile ("Live set/In the folder.miguelo"));
    m.rescanUserFolder();
    REQUIRE (m.getNumPresets() == before + 3);
    CHECK (m.deleteBank ("Live set").wasOk());
    CHECK (m.getNumPresets() == before + 2 && indexOf (m, "In the bank") >= 0);
}

TEST_CASE ("presets: of several with one name, only the one that is loaded gets replaced")
{
    const CleanFolder clean;
    MigueloProcessor synth, other;
    auto& m = synth.getPresets();
    const int volume = oscParam (0, OscVolume);
    PresetLibrary::Imported imported;
    CHECK (m.importFile (tempFile ("Zoo.fxb", bank ({ "BS Ape", "PD Zebra", "BS Ape" })), imported).wasOk());
    const int first = indexOf (m, "BS Ape");
    m.load (first + 2);
    synth.setValue (volume, 12.0f);
    CHECK (m.saveUserPreset ("BS Ape", "Bass", {}, {}, "Zoo", true).wasOk());
    CHECK (m.getCurrentIndex() == first + 2);
    CHECK_NEAR (m.getPreset (first + 2).values[(size_t) volume], 12.0f, 1.0e-3f);
    CHECK (std::abs (m.getPreset (first).values[(size_t) volume] - 12.0f) > 1.0f);

    // Somebody else deletes it: its namesake does not become the current one
    auto& theirs = other.getPresets();
    theirs.rescanUserFolder();
    CHECK (theirs.deletePreset (first + 2).wasOk());
    m.rescanUserFolder();
    CHECK (m.getPreset (first).name == "BS Ape" && m.getCurrentIndex() == -1);

    // Long names stay apart, too
    PresetInfo sound = m.getPreset (first);
    sound.name = juce::String::repeatedString ("x", 64);
    CHECK (m.saveUserPreset ("Mine", "Bass", {}, {}, {}, false).wasOk());
    for (int i = 0; i < 3; ++i) CHECK (m.paste (sound, indexOf (m, "Mine"), false).wasOk());
    std::set<juce::String> names;
    for (int i = 0; i < m.getNumPresets(); ++i)
        if (const auto& p = m.getPreset (i); p.name.startsWith ("xxx")) names.insert (p.name);
    CHECK (names.size() == 3);
}

TEST_CASE ("presets: refuses files it cannot read without leaving anything behind")
{
    const CleanFolder clean;
    MigueloProcessor synth;
    auto& m = synth.getPresets();
    const int before = m.getNumPresets();
    PresetLibrary::Imported imported;
    const std::pair<const char*, Bytes> files[] { { "a.fxp", fxp (chunkOf ({ blank ("X") }), "X", "Mass") }, { "b.fxb", Bytes (3000, 7) }, { "c.fxp", {} },
                                                  { "d.miguelo", Bytes (50, '{') }, { "e.miguelobank", {} } };
    for (const auto& [name, content] : files)
    {
        const auto file = tempFile (name, content);
        const auto result = m.importFile (file, imported);
        CHECK (result.failed());
        CHECK (result.getErrorMessage().contains (name));
        file.deleteFile();
    }
    CHECK (m.importFile (juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("does not exist.fxp"), imported).failed());
    CHECK (m.getNumPresets() == before);
    CHECK (PresetLibrary::getUserFolder().getNumberOfChildFiles (juce::File::findFiles) == 0);
}

TEST_CASE ("presets: reads zlib-packed Sylenth1 files")
{
    const CleanFolder clean;
    const auto plain = chunkOf ({ blank ("LD Packed") });
    juce::MemoryOutputStream packed;
    {
        juce::GZIPCompressorOutputStream zlib (packed, 9);
        zlib.write (plain.data(), plain.size());
    }
    const auto* data = static_cast<const uint8_t*> (packed.getData());
    const auto file = tempFile ("packed.fxp", fxp (Bytes (data, data + packed.getDataSize())));
    PresetList presets;
    bool isBank = true;
    CHECK (PresetLibrary::readFile (file, presets, isBank).wasOk());
    CHECK (! isBank);
    REQUIRE (presets.size() == 1);
    CHECK (presets[0].name == "LD Packed");
    file.deleteFile();
}

TEST_CASE ("presets: a subfolder is a bank too, and banks survive a round trip")
{
    const CleanFolder clean;
    PresetList sounds (3);
    for (int i = 0; i < 3; ++i)
    {
        getDefaultValues (sounds[(size_t) i].values.data());
        sounds[(size_t) i].name = "Sound " + juce::String (3 - i);
        sounds[(size_t) i].category = "Keys";
    }
    const auto folder = PresetLibrary::getUserFolder();
    CHECK (PresetLibrary::writeBank (folder.getChildFile ("Mine.miguelobank"), sounds).wasOk());
    folder.getChildFile ("Live set").createDirectory();
    folder.getChildFile ("Live set/one.miguelo").replaceWithText (PresetLibrary::toText (PresetLibrary::toJson (sounds[0])));

    MigueloProcessor synth;
    auto& m = synth.getPresets();
    const int first = m.getNumPresets() - 4;
    REQUIRE (first >= 0);
    CHECK (m.getPreset (first).bank == "Live set");
    CHECK (m.getPreset (first + 1).bank == "Mine" && m.getPreset (first + 1).name == "Sound 3");
    CHECK (m.getPreset (first + 3).name == "Sound 1");
}

//==============================================================================
namespace
{
juce::File favouritesFile() { return PresetLibrary::getUserFolder().getSiblingFile ("favourites.json"); }

int countFavouritesInFile()
{
    const auto json = juce::JSON::parse (favouritesFile());
    return json["presets"].size();
}

/** A sound with a comment by which the tests know it, whatever its name becomes. */
PresetInfo sound (const juce::String& name, const juce::String& comment)
{
    PresetInfo p;
    getDefaultValues (p.values.data());
    p.values[(size_t) oscParam (0, OscVolume)] = 10.0f + (float) (comment.hash() % 80); // editing a bank compares the values as well
    p.name = name;
    p.category = "Bass";
    p.comment = comment;
    return p;
}

void write (const juce::String& path, const PresetInfo& p)
{
    const auto file = juce::File::createFileWithoutCheckingPath (PresetLibrary::getUserFolder().getFullPathName() + juce::File::getSeparatorString()
                                                                 + path.replaceCharacter ('/', juce::File::getSeparatorChar())); // "~" is a name here, too
    file.getParentDirectory().createDirectory();
    file.replaceWithText (PresetLibrary::toText (PresetLibrary::toJson (p)));
}

void move (const juce::String& from, const juce::String& to)
{
    const auto folder = PresetLibrary::getUserFolder();
    folder.getChildFile (to).getParentDirectory().createDirectory();
    CHECK (folder.getChildFile (from).moveFileTo (folder.getChildFile (to)));
}

int withComment (PresetManager& m, const juce::String& comment)
{
    for (int i = 0; i < m.getNumPresets(); ++i)
        if (m.getPreset (i).comment == comment) return i;
    return -1;
}

/** The comments of the user's sounds with a star, and the names of the factory's. */
juce::String stars (PresetManager& m)
{
    juce::StringArray found;
    for (int i = 0; i < m.getNumPresets(); ++i)
        if (const auto& p = m.getPreset (i); p.isFavourite) found.add (p.isFactory ? p.name : p.comment);
    return found.isEmpty() ? "none" : found.joinIntoString (", ");
}

/** One sound has a star, and something happens. */
struct Story
{
    const char* what;
    std::function<void()> begin;
    const char* starred;
    std::function<void (PresetManager&)> happens;
    const char* end; // who has the star then
};

void tell (const Story& story, bool isInPlugin)
{
    const CleanFolder clean;
    story.begin();
    MigueloProcessor synth;
    auto& m = synth.getPresets();
    m.rescanUserFolder();
    CHECK (m.setFavourite (withComment (m, story.starred), true).wasOk());
    CHECK (stars (m) == story.starred);
    story.happens (m);
    const auto atOnce = stars (m);
    m.rescanUserFolder();
    const auto later = stars (m);
    if (later != story.end || (isInPlugin && atOnce != later)) INFO ("%s: %s, then %s, not %s", story.what, atOnce.toRawUTF8(), later.toRawUTF8(), story.end);
    CHECK (later == story.end);
    CHECK (atOnce == later || ! isInPlugin);
    CHECK (countFavouritesInFile() == (later == "none" ? 0 : 1));
}

const auto single = [] { write ("Foo.miguelo", sound ("Foo", "star")); };
const auto zoo = [] { CHECK (PresetLibrary::writeBank (PresetLibrary::getUserFolder().getChildFile ("Zoo.miguelobank"), { sound ("BS Ape", "first ape"), sound ("PD Zebra", "zebra"), sound ("BS Ape", "star"), sound ("LD Cat", "cat") }).wasOk()); };
const auto pair = [] { CHECK (PresetLibrary::writeBank (PresetLibrary::getUserFolder().getChildFile ("Zoo.miguelobank"), { sound ("BS Ape", "ape"), sound ("PD Zebra", "star") }).wasOk()); };
} // namespace

TEST_CASE ("presets: a star goes with its sound, whatever the plug-in does to it and to its neighbours")
{
    const Story stories[] {
        { "importing a namesake", single, "star", [] (PresetManager& m)
            {
                const auto file = favouritesFile().getSiblingFile ("Foo.miguelo");
                file.replaceWithText (PresetLibrary::toText (PresetLibrary::toJson (sound ("Foo", "imported"))));
                PresetLibrary::Imported imported;
                CHECK (m.importFile (file, imported).wasOk() && withComment (m, "imported") >= 0);
                file.deleteFile();
            }, "star" },
        { "renaming it", single, "star", [] (PresetManager& m) { CHECK (m.renamePreset (withComment (m, "star"), "Bar").wasOk()); }, "star" },
        { "replacing it", single, "star", [] (PresetManager& m) { m.load (withComment (m, "star")); CHECK (m.saveUserPreset ("Foo", "Bass", {}, "star", {}, true).wasOk()); }, "star" },
        { "deleting it while a namesake is elsewhere", [] { single(); write ("Old/Foo.miguelo", sound ("Foo", "other")); }, "star", [] (PresetManager& m) { CHECK (m.deletePreset (withComment (m, "star")).wasOk()); }, "none" },

        { "bank: replacing it", zoo, "star", [] (PresetManager& m) { m.load (withComment (m, "star")); CHECK (m.saveUserPreset ("BS Ape", "Bass", {}, "star", "Zoo", true).wasOk()); }, "star" },
        { "bank: saving another one at the end", zoo, "star", [] (PresetManager& m) { CHECK (m.saveUserPreset ("BS New", "Bass", {}, "new", "Zoo", false).wasOk()); }, "star" },
        { "bank: deleting the namesake before it", zoo, "star", [] (PresetManager& m) { CHECK (m.deletePreset (withComment (m, "first ape")).wasOk()); }, "star" },
        { "bank: renaming the namesake before it", zoo, "star", [] (PresetManager& m) { CHECK (m.renamePreset (withComment (m, "first ape"), "X").wasOk()); }, "star" },
        { "bank: renaming it", zoo, "star", [] (PresetManager& m) { CHECK (m.renamePreset (withComment (m, "star"), "X").wasOk()); }, "star" },
        { "bank: renaming it like the first one", zoo, "zebra", [] (PresetManager& m) { CHECK (m.renamePreset (withComment (m, "zebra"), "BS Ape").wasOk()); }, "zebra" },
        { "bank: renaming one before it like it", zoo, "star", [] (PresetManager& m) { CHECK (m.renamePreset (withComment (m, "zebra"), "BS Ape").wasOk()); }, "star" },
        { "bank: pasting a namesake before the first one", zoo, "star", [] (PresetManager& m) { CHECK (m.paste (sound ("BS Ape", "pasted"), withComment (m, "first ape"), false).wasOk()); }, "star" },
        { "bank: pasting something before it", zoo, "star", [] (PresetManager& m) { CHECK (m.paste (sound ("New", "pasted"), withComment (m, "zebra"), false).wasOk()); }, "star" },
        { "bank: pasting over it", zoo, "star", [] (PresetManager& m) { CHECK (m.paste (sound ("New", "pasted"), withComment (m, "star"), true).wasOk()); }, "none" },
        { "bank: pasting over the namesake before it", zoo, "star", [] (PresetManager& m) { CHECK (m.paste (sound ("New", "pasted"), withComment (m, "first ape"), true).wasOk()); }, "star" },
        { "bank: deleting it", zoo, "star", [] (PresetManager& m) { CHECK (m.deletePreset (withComment (m, "star")).wasOk()); }, "none" },
        { "bank: deleting all of it while a namesake is elsewhere", [] { pair(); write ("PD Zebra.miguelo", sound ("PD Zebra", "other")); }, "star", [] (PresetManager& m) { CHECK (m.deleteBank ("Zoo").wasOk()); }, "none" },
        { "bank: deleting the only one while a namesake is elsewhere", [] { write ("Old/Foo.miguelo", sound ("Foo", "other")); CHECK (PresetLibrary::writeBank (PresetLibrary::getUserFolder().getChildFile ("Zoo.miguelobank"), { sound ("Foo", "star") }).wasOk()); },
          "star", [] (PresetManager& m) { CHECK (m.deletePreset (withComment (m, "star")).wasOk()); }, "none" },
        { "deleting a folder with it while a namesake is elsewhere", [] { write ("Live/Foo.miguelo", sound ("Foo", "star")); write ("Foo.miguelo", sound ("Foo", "other")); }, "star", [] (PresetManager& m) { CHECK (m.deleteBank ("Live").wasOk()); }, "none" },
        { "a name that looks like a home folder", [] { write ("~Foo.miguelo", sound ("Foo", "star")); write ("Old/Foo.miguelo", sound ("Foo", "other")); }, "star", [] (PresetManager&) {}, "star" },
    };
    for (const auto& story : stories) tell (story, true);
}

TEST_CASE ("presets: a sound that could not get another name keeps its star")
{
    for (const bool isBank : { false, true })
    {
        const CleanFolder clean;
        if (isBank) zoo();
        else        single();
        // It can be read, but its long name leaves no room for that of a temporary file
        const auto folder = PresetLibrary::getUserFolder();
        const juce::String extension (isBank ? ".miguelobank" : ".miguelo");
        if (! folder.getChildFile ((isBank ? "Zoo" : "Foo") + extension).moveFileTo (folder.getChildFile (juce::String::repeatedString ("x", 240) + extension))) return; // Windows may not let us
        MigueloProcessor synth;
        auto& m = synth.getPresets();
        m.rescanUserFolder();
        CHECK (m.setFavourite (withComment (m, "star"), true).wasOk());
        CHECK (m.renamePreset (withComment (m, "star"), "Bar").failed());
        CHECK (stars (m) == "star" && countFavouritesInFile() == 1);
    }
}

TEST_CASE ("presets: a star finds its sound when people sort and rename the files")
{
    const Story stories[] {
        { "a copy next to it", single, "star", [] (PresetManager&) { write ("Foo copy.miguelo", sound ("Foo", "copy")); }, "star" },
        { "another name for the file", single, "star", [] (PresetManager&) { move ("Foo.miguelo", "Best.miguelo"); }, "star" },
        { "into a folder", single, "star", [] (PresetManager&) { move ("Foo.miguelo", "Basses/Foo.miguelo"); }, "star" },
        { "into a folder, and then another name in the plug-in", single, "star", [] (PresetManager& m)
            {
                move ("Foo.miguelo", "Basses/Foo.miguelo");
                m.rescanUserFolder();
                CHECK (m.renamePreset (withComment (m, "star"), "Bar").wasOk());
            }, "star" },
        { "into a folder, and then a namesake where it was", single, "star", [] (PresetManager& m)
            {
                move ("Foo.miguelo", "Basses/Foo.miguelo");
                m.rescanUserFolder();
                write ("Foo.miguelo", sound ("Foo", "new"));
            }, "star" },
        { "another name for the bank", pair, "star", [] (PresetManager&) { move ("Zoo.miguelobank", "Animals.miguelobank"); }, "star" },
        { "a folder with the name of the bank", pair, "star", [] (PresetManager&) { write ("Zoo/PD Zebra.miguelo", sound ("PD Zebra", "other")); }, "star" },
        { "another order in the bank", pair, "star", [] (PresetManager&)
            {
                CHECK (PresetLibrary::writeBank (PresetLibrary::getUserFolder().getChildFile ("Zoo.miguelobank"), { sound ("PD Zebra", "star"), sound ("X", "x"), sound ("BS Ape", "ape") }).wasOk());
            }, "star" },
    };
    for (const auto& story : stories) tell (story, false);

    // Where two could be it, none is, until there is only one
    const CleanFolder clean;
    single();
    MigueloProcessor synth;
    auto& m = synth.getPresets();
    m.rescanUserFolder();
    CHECK (m.setFavourite (withComment (m, "star"), true).wasOk());
    move ("Foo.miguelo", "Basses/Foo.miguelo");
    write ("Old/Foo.miguelo", sound ("Foo", "other"));
    m.rescanUserFolder();
    CHECK (stars (m) == "none" && countFavouritesInFile() == 1);
    PresetLibrary::getUserFolder().getChildFile ("Old/Foo.miguelo").deleteFile();
    m.rescanUserFolder();
    CHECK (stars (m) == "star" && countFavouritesInFile() == 1);

    // Nor is a namesake while the file is there: perhaps only half of it has arrived from another computer
    const auto preset = PresetLibrary::getUserFolder().getChildFile ("Basses/Foo.miguelo");
    const auto text = preset.loadFileAsString();
    preset.replaceWithText (text.substring (0, text.length() / 2));
    write ("Old/Foo.miguelo", sound ("Foo", "other"));
    m.rescanUserFolder();
    CHECK (stars (m) == "none" && countFavouritesInFile() == 1);
    preset.replaceWithText (text);
    m.rescanUserFolder();
    CHECK (stars (m) == "star");

    // A star that has moved is not saved over a favourites.json that could not be read. This folder in its place would give way
    PresetLibrary::getUserFolder().getChildFile ("Old/Foo.miguelo").deleteFile();
    CHECK (favouritesFile().deleteFile() && favouritesFile().createDirectory().wasOk());
    move ("Basses/Foo.miguelo", "Foo.miguelo");
    m.rescanUserFolder();
    CHECK (stars (m) == "star" && favouritesFile().isDirectory());
}

TEST_CASE ("presets: of equal sounds in a bank, the star stays on the one that got it")
{
    const auto ape = sound ("BS Ape", "ape");
    const auto isStarred = [&] (PresetManager& m, std::initializer_list<int> slots)
    {
        std::vector<int> found;
        for (int i = 0; i < m.getNumPresets(); ++i)
            if (m.getPreset (i).isFavourite) found.push_back (m.getPreset (i).slot);
        return found == std::vector<int> (slots);
    };
    // Slots count the sounds. Something else may stand between them.
    for (const bool withGuest : { false, true })
    {
        const CleanFolder clean;
        const auto file = PresetLibrary::getUserFolder().getChildFile ("Zoo.miguelobank");
        CHECK (PresetLibrary::writeBank (file, { ape, ape, sound ("PD Zebra", "zebra"), ape }).wasOk());
        if (withGuest) file.replaceWithText (file.loadFileAsString().replaceFirstOccurrenceOf ("[", "[ { \"name\": \"BS Ape\", \"kind\": \"from the future\" },"));
        MigueloProcessor synth;
        auto& m = synth.getPresets();
        m.rescanUserFolder();
        const int first = indexOf (m, "BS Ape");
        REQUIRE (first >= 0 && m.getNumPresets() == first + 4);

        CHECK (m.setFavourite (first + 1, true).wasOk());
        CHECK (isStarred (m, { 1 }));
        CHECK (m.paste (ape, first, false).wasOk());
        CHECK (isStarred (m, { 2 }));
        CHECK (m.deletePreset (first).wasOk());
        CHECK (isStarred (m, { 1 }));
        CHECK (m.setFavourite (first + 3, true).wasOk());
        CHECK (m.deletePreset (first + 1).wasOk());
        CHECK (isStarred (m, { 2 }));
        CHECK (m.setFavourite (first + 2, false).wasOk());
        CHECK (isStarred (m, {}) && countFavouritesInFile() == 0);
        CHECK (file.loadFileAsString().contains ("from the future") == withGuest);
    }
}

TEST_CASE ("presets: factory sounds can have a star, and names that only look alike are others")
{
    const CleanFolder clean;
    const auto& factory = PresetLibrary::getFactoryPresets();
    REQUIRE (factory.size() > 5);
    write ("Mine.miguelo", sound (factory[5].name, "mine"));
    write ("ape.miguelo", sound ("bs ape", "small"));
    write ("Ape 2.miguelo", sound ("BS Ape", "large"));
    MigueloProcessor synth;
    auto& m = synth.getPresets();
    m.rescanUserFolder();
    CHECK (m.setFavourite (5, true).wasOk());
    CHECK (m.setFavourite (withComment (m, "large"), true).wasOk());
    CHECK (stars (m) == factory[5].name + ", large");
    CHECK (m.setFavourite (withComment (m, "mine"), true).wasOk());
    CHECK (m.setFavourite (5, false).wasOk());
    CHECK (stars (m) == "large, mine" || stars (m) == "mine, large");
    CHECK (m.setFavourite (-1, true).failed() && m.setFavourite (m.getNumPresets(), true).failed());

    // It belongs to the computer, not to the sound
    CHECK (! PresetLibrary::toText (PresetLibrary::toJson (m.getPreset (withComment (m, "large")))).containsIgnoreCase ("favourite"));
}

TEST_CASE ("presets: a star is there for all instances at once, and other processes give some, too")
{
    const CleanFolder clean;
    single();
    zoo();
    write ("Mine.miguelo", sound ("From the future", "mine"));
    MigueloProcessor one, two;
    auto& a = one.getPresets();
    auto& b = two.getPresets();
    a.rescanUserFolder();
    b.rescanUserFolder();
    CHECK (a.setFavourite (withComment (a, "first ape"), true).wasOk());
    const juce::SharedResourcePointer<PresetLibrary> library;
    library->dispatchPendingMessages();
    CHECK (stars (b) == "first ape");

    // The other process has a later version, which knows more
    auto json = juce::JSON::parse (favouritesFile());
    REQUIRE (json["presets"].isArray());
    CHECK (json["format"].toString() == "miguelo-favourites" && (int) json["version"] == 1);
    for (const char* entry : { R"({ "name": "PD Zebra", "colour": "green", "file": "Zoo.miguelobank" })", R"({ "name": "BS Ape", "file": "Zoo.miguelobank", "which": 1 })",
                               R"({ "name": "Gone", "file": "Zoo.miguelobank" })", R"({ "name": "From the future" })", R"({ "folder": "Pads" })", R"("a word")", "[ 7 ]" })
        json["presets"].getArray()->add (juce::JSON::parse (juce::String (R"({ "x": )") + entry + " }")["x"]);
    json.getDynamicObject()->setProperty ("sorting", "by hand");
    favouritesFile().replaceWithText (juce::JSON::toString (json));

    // A change starts from there
    CHECK (b.setFavourite (0, true).wasOk());
    CHECK (b.renamePreset (withComment (b, "zebra"), "PD Quagga").wasOk());
    CHECK (b.setFavourite (0, false).wasOk());
    CHECK (stars (b) == "first ape, zebra, star");
    const auto text = favouritesFile().loadFileAsString();
    for (const char* kept : { "green", "by hand", "Gone", "From the future", "Pads", "a word", "7" }) CHECK (text.contains (kept));
    CHECK (text.contains ("PD Quagga") && ! text.contains ("PD Zebra"));

    // And who only looks at the list can ask for them
    favouritesFile().deleteFile();
    a.rescanFavourites();
    CHECK (stars (a) == "none");
}

TEST_CASE ("presets: no star gets lost when favourites.json is damaged or out of reach")
{
    const CleanFolder clean;
    single();
    MigueloProcessor synth;
    auto& m = synth.getPresets();
    m.rescanUserFolder();
    const auto file = favouritesFile(), elsewhere = file.getSiblingFile ("favourites elsewhere.json"), damaged = file.getSiblingFile ("favourites (damaged).json");
    for (const int i : { 0, 1, 2 }) CHECK (m.setFavourite (i, true).wasOk());
    const auto three = stars (m), text = file.loadFileAsString();

    // It is there but cannot be read, as when another program has it open
    CHECK (file.moveFileTo (elsewhere) && file.getChildFile ("in the way").createDirectory().wasOk());
    const auto refused = m.setFavourite (3, true);
    CHECK (refused.failed() && refused.getErrorMessage().contains ("favourites.json"));
    CHECK (m.setFavourite (0, false).failed());
    CHECK (m.renamePreset (withComment (m, "star"), "Bar").wasOk()); // this goes on
    CHECK (stars (m) == three);
    CHECK (file.deleteRecursively() && elsewhere.moveFileTo (file));
    m.rescanUserFolder();
    CHECK (stars (m) == three && file.loadFileAsString() == text);

    // A sound with a star keeps its name as well, or they would lose each other
    CHECK (m.setFavourite (withComment (m, "star"), true).wasOk());
    CHECK (file.moveFileTo (elsewhere) && file.getChildFile ("in the way").createDirectory().wasOk());
    const auto kept = m.renamePreset (withComment (m, "star"), "Foo");
    CHECK (kept.failed() && kept.getErrorMessage() == refused.getErrorMessage());
    CHECK (m.getPreset (withComment (m, "star")).name == "Bar");
    CHECK (file.deleteRecursively() && elsewhere.moveFileTo (file));
    m.rescanUserFolder();
    CHECK (stars (m) == three + ", star" && m.setFavourite (withComment (m, "star"), false).wasOk());
    CHECK (stars (m) == three && file.loadFileAsString() == text);

    // It cannot be written: a link leads to where no file can be
    CHECK (file.moveFileTo (elsewhere));
    const auto blocked = file.getSiblingFile ("not a folder");
    blocked.replaceWithText ("x");
    if (blocked.getChildFile ("favourites.json").createSymbolicLink (file, true)) // Windows may not let us
    {
        CHECK (m.setFavourite (3, true).failed());
       #if JUCE_WINDOWS
        CHECK (stars (m) == three); // there, such a link is a file out of reach
       #else
        CHECK (stars (m) == "none");
       #endif
        CHECK (file.deleteFile());
    }
    blocked.deleteFile();
    CHECK (elsewhere.moveFileTo (file));

    // It can be read but not written: there is no room for the longer name of the file that would replace it
    CHECK (m.setFavourite (withComment (m, "star"), true).wasOk());
    const auto longName = file.getSiblingFile (juce::String::repeatedString ("x", 245) + ".json");
    if (file.moveFileTo (longName))
    {
        if (longName.createSymbolicLink (file, true))
        {
            CHECK (m.setFavourite (3, true).failed());
            CHECK (m.renamePreset (withComment (m, "star"), "Foo").failed());
            CHECK (file.deleteFile());
        }
        CHECK (longName.moveFileTo (file));
    }
    m.rescanUserFolder();
    CHECK (stars (m) == three + ", star" && m.getPreset (withComment (m, "star")).name == "Bar");
    CHECK (m.setFavourite (withComment (m, "star"), false).wasOk());
    CHECK (stars (m) == three && file.loadFileAsString() == text);

    // It is damaged: nobody knows what it said, but the user may still find out
    const auto half = text.substring (0, text.length() / 2);
    file.replaceWithText (half, false, false, nullptr);
    CHECK (m.setFavourite (3, true).wasOk());
    CHECK (stars (m) == m.getPreset (3).name && countFavouritesInFile() == 1);
    CHECK (damaged.loadFileAsString() == half);
    file.replaceWithText ("[]");
    m.rescanUserFolder();
    CHECK (stars (m) == "none" && damaged.loadFileAsString() == half);
    CHECK (file.getParentDirectory().getNumberOfChildFiles (juce::File::findFiles, "favourites (damaged)*") == 2);

    // Not all that looks odd is damaged
    file.replaceWithText (juce::String::charToString (0xfeff) + text); // some editors begin every file like this
    m.rescanUserFolder();
    CHECK (stars (m) == three);
    file.replaceWithText ({});
    CHECK (m.setFavourite (3, true).wasOk());
    CHECK (file.getParentDirectory().getNumberOfChildFiles (juce::File::findFiles, "favourites*") == 3);
}

TEST_CASE ("presets: the list is copied and announced only when a star has come or gone")
{
    struct Counter : juce::ChangeListener
    {
        void changeListenerCallback (juce::ChangeBroadcaster*) override { ++messages; }
        int messages = 0;
    };
    const CleanFolder clean;
    zoo();
    write ("Mine.miguelo", sound ("Mine", "mine"));
    MigueloProcessor synth;
    auto& m = synth.getPresets();
    const juce::SharedResourcePointer<PresetLibrary> library;
    m.rescanUserFolder();
    library->dispatchPendingMessages();
    m.dispatchPendingMessages();
    Counter fromLibrary, fromManager;
    library->addChangeListener (&fromLibrary);
    m.addChangeListener (&fromManager);
    /** Whether there is another list, and whether everybody hears of it. */
    const auto isNews = [&] (const std::function<void()>& change)
    {
        const auto before = library->getPresets();
        fromLibrary.messages = fromManager.messages = 0;
        change();
        library->dispatchPendingMessages();
        m.dispatchPendingMessages();
        const bool isAnother = library->getPresets() != before;
        CHECK (fromLibrary.messages == (isAnother ? 1 : 0) && fromManager.messages == (isAnother ? 1 : 0));
        return isAnother;
    };
    CHECK (isNews ([&] { CHECK (m.deletePreset (withComment (m, "mine")).wasOk()); }));
    const int ape = withComment (m, "star");
    CHECK (! isNews ([&] { CHECK (m.setFavourite (ape, false).wasOk()); }));
    CHECK (! favouritesFile().exists());
    CHECK (isNews ([&] { CHECK (m.setFavourite (ape, true).wasOk()); }));
    favouritesFile().setLastModificationTime (juce::Time (2020, 0, 1, 0, 0));
    const auto written = favouritesFile().getLastModificationTime();
    CHECK (! isNews ([&] { CHECK (m.setFavourite (ape, true).wasOk()); }));
    CHECK (! isNews ([&] { m.rescanUserFolder(); }));
    CHECK (! isNews ([&] { m.rescanFavourites(); }));
    CHECK (isNews ([&] { CHECK (m.renamePreset (withComment (m, "cat"), "LD Lynx").wasOk()); })); // the list, but no star
    CHECK (favouritesFile().getLastModificationTime() == written);
    CHECK (isNews ([&] { CHECK (m.setFavourite (ape, false).wasOk()); }));
    library->removeChangeListener (&fromLibrary);
    m.removeChangeListener (&fromManager);
}

namespace
{
/** A chord of three, for more than a second. */
float peakOf (MigueloProcessor& synth, const PatchValues& values)
{
    for (int i = 0; i < kNumParams; ++i)
        if (paramInfo (i).inPreset) synth.getParam (i).setValueNotifyingHost (synth.getParam (i).convertTo0to1 (values[(size_t) i]));
    synth.reset();
    juce::AudioBuffer<float> audio (2, 512);
    float peak = 0.0f;
    for (int block = 0; block < 100; ++block)
    {
        juce::MidiBuffer midi;
        if (block == 0)
            for (int note : { 48, 55, 60 }) midi.addEvent (juce::MidiMessage::noteOn (1, note, 0.8f), 0);
        synth.processBlock (audio, midi);
        peak = std::max (peak, audio.getMagnitude (0, 512));
    }
    return peak;
}
} // namespace

TEST_CASE ("presets: Randomise makes sound, at a sensible level")
{
    MigueloProcessor synth;
    synth.prepareToPlay (44100.0, 512);
    Rng rng;
    float quietest = 100.0f, loudest = 0.0f;
    double thinking = 0.0;
    for (int round = 0; round < 60; ++round)
    {
        const double start = juce::Time::getMillisecondCounterHiRes();
        const auto values = randomPatch (rng);
        thinking += juce::Time::getMillisecondCounterHiRes() - start;
        const float peak = peakOf (synth, values);
        quietest = std::min (quietest, peak);
        loudest = std::max (loudest, peak);
    }
    INFO ("60 random patches, a chord of three: peaks from %.1f to %.1f dBFS, %.0f ms to make one", gainToDb (quietest), gainToDb (loudest), thinking / 60.0);
    CHECK_GT (gainToDb (quietest), -16.0f);
    CHECK_LT (gainToDb (loudest), -1.0f);
}

TEST_CASE ("presets: Randomise does so around what is locked, too")
{
    MigueloProcessor synth;
    synth.prepareToPlay (44100.0, 512);
    const int main = mixerParam (MixMain), mixA = mixerParam (MixPartA), mixB = mixerParam (MixPartB);
    struct Case { const char* what; FixedValues fixed; bool everything; };
    const Case cases[] { { "Main at 70 %", { { main, 70.0f } }, false },
                         { "Main at 100 %", { { main, 100.0f } }, false },
                         { "Main at 0 %, for now", { { main, 0.0f } }, false },
                         { "the whole mixer", { { mixA, 50.0f }, { mixB, 50.0f }, { main, 70.0f } }, false },
                         { "Osc A1 switched off", { { oscParam (0, OscVoices), 0.0f } }, false },
                         { "Main at 70 %, really everything else", { { main, 70.0f } }, true } };
    Rng rng;
    for (const auto& c : cases)
    {
        float quietest = 100.0f, loudest = 0.0f;
        double thinking = 0.0;
        for (int round = 0; round < 15; ++round)
        {
            const double start = juce::Time::getMillisecondCounterHiRes();
            PatchValues now {};
            getDefaultValues (now.data());
            auto values = c.everything ? wildPatch (rng, now, c.fixed) : randomPatch (rng, c.fixed);
            thinking += juce::Time::getMillisecondCounterHiRes() - start;
            CHECK (std::all_of (c.fixed.begin(), c.fixed.end(), [&] (const auto& f) { return juce::exactlyEqual (values[(size_t) f.first], f.second); }));
            if (values[(size_t) main] <= 0.0f) values[(size_t) main] = paramInfo (main).def;
            const float peak = peakOf (synth, values);
            quietest = std::min (quietest, peak);
            loudest = std::max (loudest, peak);
        }
        INFO ("%s: peaks from %.1f to %.1f dBFS, %.0f ms to make one", c.what, gainToDb (quietest), gainToDb (loudest), thinking / 15.0);
        if (! c.everything) CHECK_GT (gainToDb (quietest), -20.0f);
        CHECK_LT (gainToDb (loudest), c.everything ? 3.0f : -1.0f);
    }
}
