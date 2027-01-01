// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt
// What the plugin does with MIDI, host blocks and the song position.
#include "plugin/PluginProcessor.h"
#include "support/MiniTest.h"

#include <cstdlib>
#include <new>
#include <thread>

using namespace miguelo;

// Every test may see how often its thread asks for memory
static thread_local int allocations = 0;

void* operator new (std::size_t size)
{
    ++allocations;
    if (void* memory = std::malloc (std::max<std::size_t> (1, size))) return memory;
    throw std::bad_alloc();
}
void operator delete (void* memory) noexcept              { std::free (memory); }
void operator delete (void* memory, std::size_t) noexcept { std::free (memory); }

namespace
{
struct Rig
{
    MigueloProcessor synth;
    juce::AudioBuffer<float> audio { 2, 512 };

    Rig() { synth.prepareToPlay (48000.0, 512); }

    float play (const juce::MidiBuffer& events = {}, int samples = 512)
    {
        audio.setSize (2, samples, false, false, true);
        auto midi = events;
        synth.processBlock (audio, midi);
        return audio.getMagnitude (0, samples);
    }
    void cc (int number, int value)
    {
        play (controller (number, value, 0), 64);
        synth.update(); // there is no message loop here that would call it
    }
    static juce::MidiBuffer controller (int number, int value, int position)
    {
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::controllerEvent (1, number, value), position);
        return midi;
    }
    static juce::MidiBuffer program (int number)
    {
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::programChange (1, number), 0);
        return midi;
    }
    /** How loud a new note is. Afterwards all is quiet again. */
    float playNote()
    {
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::noteOn (1, 60, 1.0f), 0);
        play (midi);
        for (int i = 0; i < 9; ++i) play();
        const float level = play();
        midi.clear();
        midi.addEvent (juce::MidiMessage::noteOff (1, 60), 0);
        play (midi);
        for (int i = 0; i < 20; ++i) play();
        return level;
    }
};

/** What a host does while update() is moving parameters: it happens once, after the first move. */
struct DuringUpdate final : juce::AudioProcessorValueTreeState::Listener
{
    DuringUpdate (MigueloProcessor& s, std::function<void()> f) : synth (s), action (std::move (f))
    {
        for (const auto& info : paramTable()) synth.getState().addParameterListener (juce::String (info.id), this);
    }
    ~DuringUpdate() override
    {
        CHECK (action == nullptr);
        for (const auto& info : paramTable()) synth.getState().removeParameterListener (juce::String (info.id), this);
    }
    void parameterChanged (const juce::String&, float) override { if (const auto f = std::exchange (action, nullptr)) f(); }

    MigueloProcessor& synth;
    std::function<void()> action;
};

/** Two programs in a bank of their own. One is silent, for one reason or for two. */
struct LoudAndMute
{
    LoudAndMute (MigueloProcessor& synth, int reasons)
    {
        auto& m = synth.getPresets();
        const auto bank = "Silent for " + juce::String (reasons);
        m.initPatch();
        CHECK (m.saveUserPreset ("Loud", "Bass", {}, {}, bank, true).wasOk());
        loud = m.getCurrentProgram();
        synth.setValue (oscParam (0, OscVolume), 0.0f);
        if (reasons > 1) synth.setValue (mixerParam (MixMain), 0.0f);
        CHECK (m.saveUserPreset ("Mute", "Bass", {}, {}, bank, true).wasOk());
        mute = m.getCurrentProgram();
        CHECK (loud != mute);
    }
    int loud = 0, mute = 0;
};

struct FakeHost : juce::AudioPlayHead
{
    juce::Optional<PositionInfo> info;
    juce::Optional<PositionInfo> getPosition() const override { return info; }
};
} // namespace

TEST_CASE ("midi: the audio thread asks for no memory, not even when a parameter moves for the first time")
{
    MigueloProcessor synth; // nobody has moved anything yet
    synth.prepareToPlay (48000.0, 512);
    juce::AudioBuffer<float> audio (2, 512);
    juce::MidiBuffer midi;
    midi.addEvent (juce::MidiMessage::noteOn (1, 60, 0.8f), 0);
    for (int cc = 0; cc < 128; ++cc) midi.addEvent (juce::MidiMessage::controllerEvent (1, cc, 100), 1 + cc);
    midi.addEvent (juce::MidiMessage::pitchWheel (1, 9000), 200);

    const int before = allocations;
    for (int i = 0; i < kNumParams; ++i) synth.getParam (i).setValueNotifyingHost (synth.getParam (i).getValue() < 0.5f ? 1.0f : 0.0f); // as the wrappers do
    synth.processBlock (audio, midi);
    CHECK (allocations == before);
}

TEST_CASE ("midi: notes start and end at their sample")
{
    Rig rig;
    CHECK_LT (rig.play(), 1.0e-9f);
    juce::MidiBuffer midi;
    midi.addEvent (juce::MidiMessage::noteOn (1, 60, 1.0f), 300);
    CHECK_GT (rig.play (midi), 0.01f);
    CHECK_LT (rig.audio.getMagnitude (0, 0, 300), 1.0e-9f);
    CHECK_GT (rig.audio.getMagnitude (0, 300, 200), 0.01f);
    CHECK (rig.synth.getTelemetry().heldNotes.load() == 1);

    midi.clear();
    midi.addEvent (juce::MidiMessage::noteOff (1, 60), 0);
    rig.play (midi);
    CHECK (rig.synth.getTelemetry().heldNotes.load() == 0);
    float level = 1.0f;
    for (int i = 0; i < 60; ++i) level = rig.play();
    CHECK_LT (level, 1.0e-6f);
}

TEST_CASE ("midi: any block size works, also none at all")
{
    Rig rig;
    juce::MidiBuffer midi;
    midi.addEvent (juce::MidiMessage::noteOn (1, 48, 1.0f), 0);
    rig.synth.setModWheelFromGui (0.6f);
    CHECK_LT (rig.play (midi, 0), 1.0e-9f); // the note must not get lost
    CHECK_NEAR (rig.synth.getModWheel(), 0.6f, 1.0e-6f); // nor the wheel, if the session is saved now
    float peak = 0.0f;
    Rng rng;
    for (int i = 0; i < 300; ++i)
    {
        peak = std::max (peak, rig.play ({}, (int) (rng.nextU32() % 512)));
        for (int c = 0; c < 2; ++c)
            for (int s = 0; s < rig.audio.getNumSamples(); ++s)
                if (! std::isfinite (rig.audio.getSample (c, s))) peak = std::numeric_limits<float>::infinity();
    }
    CHECK_GT (peak, 0.05f);
    CHECK_LT (peak, 2.0f);
}

TEST_CASE ("midi: controllers move the parameters they are assigned to")
{
    Rig rig;
    const int cutoff = filterCtrlParam (FcCutoff);
    CHECK (rig.synth.getMidiMap().getCcFor (cutoff) == 74);
    rig.cc (74, 127);
    CHECK_NEAR (rig.synth.getValue (cutoff), 100.0f, 1.0e-3f);
    rig.cc (74, 0);
    CHECK_NEAR (rig.synth.getValue (cutoff), -100.0f, 1.0e-3f);

    // The wheels and the pedal are not parameters
    auto& telemetry = rig.synth.getTelemetry();
    rig.cc (1, 64);
    CHECK_NEAR (telemetry.modWheel.load(), 64.0f / 127.0f, 1.0e-4f);
    juce::MidiBuffer midi;
    midi.addEvent (juce::MidiMessage::pitchWheel (1, 16383), 0);
    midi.addEvent (juce::MidiMessage::channelPressureChange (1, 127), 0);
    rig.play (midi);
    CHECK_NEAR (telemetry.pitchBend.load(), 1.0f, 1.0e-6f);
    CHECK_NEAR (telemetry.aftertouch.load(), 1.0f, 1.0e-6f);
    rig.cc (121, 0); // reset all controllers
    CHECK_NEAR (telemetry.pitchBend.load(), 0.0f, 0.0f);
    CHECK_NEAR (telemetry.aftertouch.load(), 0.0f, 0.0f);
}

TEST_CASE ("midi: controllers reach the sound at once, the parameters follow")
{
    Rig rig;
    const int cutoff = filterCtrlParam (FcCutoff);
    rig.synth.setValue (filterParam (0, FltType), (float) FilterType::LowPass);
    rig.synth.setValue (filterParam (0, FltSlope), 1.0f);
    rig.synth.setValue (filterParam (0, FltCutoff), 1000.0f);
    juce::MidiBuffer note;
    note.addEvent (juce::MidiMessage::noteOn (1, 60, 1.0f), 0);
    rig.play (note);
    const float open = rig.play ({}, 2048);

    rig.play (rig.controller (74, 0, 512), 2048);
    CHECK_GT (rig.audio.getMagnitude (0, 0, 512), 0.7f * open);
    CHECK_LT (rig.audio.getMagnitude (0, 1700, 348), 0.2f * open); // what a filter holds when it closes dies away slowly
    CHECK_NEAR (rig.synth.getValue (cutoff), 0.0f, 1.0e-3f);
    CHECK_LT (rig.play ({}, 2048), 0.1f * open); // it stays, though nobody has told the parameter yet
    rig.synth.update();
    CHECK_NEAR (rig.synth.getValue (cutoff), -100.0f, 1.0e-3f);
    CHECK_LT (rig.play ({}, 2048), 0.1f * open);

    // Afterwards the parameter counts again, also right after another move
    rig.synth.setValue (cutoff, 0.0f);
    rig.play ({}, 2048);
    CHECK_GT (rig.play ({}, 2048), 0.7f * open);
    rig.play (rig.controller (74, 0, 0), 64);
    rig.synth.update();
    rig.synth.setValue (cutoff, 0.0f);
    rig.play ({}, 2048);
    CHECK_GT (rig.play ({}, 2048), 0.7f * open);
}

#if JUCE_LINUX || JUCE_BSD
TEST_CASE ("midi: controllers reach the parameters of a VST3 also in hosts where the timers stand still")
{
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_VST3);
    Rig rig;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    const int cutoff = filterCtrlParam (FcCutoff);
    rig.synth.update();
    rig.play (rig.controller (74, 0, 0));
    CHECK_NEAR (rig.synth.getValue (cutoff), 0.0f, 1.0e-3f); // the timer will do it
    juce::Thread::sleep (550);
    rig.play();
    CHECK_NEAR (rig.synth.getValue (cutoff), -100.0f, 1.0e-3f);
    rig.play (rig.controller (74, 127, 0));
    CHECK_NEAR (rig.synth.getValue (cutoff), 100.0f, 1.0e-3f);
    CHECK (rig.synth.getMidiMap().getPendingMoves()[74] < 0); // so automation counts again from the next block on
}
#endif

TEST_CASE ("midi: a controller moves what the Sync switch shows")
{
    Rig rig;
    auto& map = rig.synth.getMidiMap();
    const int rate = lfoParam (0, LfoRate), division = lfoParam (0, LfoDivision), sync = lfoParam (0, LfoSync);
    const int cc = map.getCcFor (rate);
    REQUIRE (cc >= 0);
    CHECK (map.getCcFor (division) == cc);
    for (const bool synced : { false, true })
    {
        rig.synth.setValue (sync, synced);
        const float otherBefore = rig.synth.getValue (synced ? rate : division);
        rig.cc (cc, 127);
        CHECK_NEAR (rig.synth.getValue (synced ? division : rate), paramInfo (synced ? division : rate).max, 1.0e-3f);
        rig.cc (cc, 0);
        CHECK_NEAR (rig.synth.getValue (synced ? division : rate), paramInfo (synced ? division : rate).min, 1.0e-3f);
        CHECK_NEAR (rig.synth.getValue (synced ? rate : division), otherBefore, 0.0f);
    }

    // While playing, the parameter follows a little later, and what the switch shows then is what counts
    rig.play (Rig::controller (cc, 127, 0));
    rig.synth.setValue (sync, 0.0f);
    rig.synth.update();
    CHECK_NEAR (rig.synth.getValue (rate), paramInfo (rate).max, 1.0e-3f);
    CHECK_NEAR (rig.synth.getValue (division), paramInfo (division).min, 1.0e-3f);

    // The arpeggiator goes from slow to fast, whatever the unit
    rig.synth.setValue (arpParam (ArpSync), 0.0f);
    map.assign (arpParam (ArpDivision), 30);
    rig.cc (30, 127);
    CHECK_NEAR (rig.synth.getValue (arpParam (ArpTimeMs)), paramInfo (arpParam (ArpTimeMs)).min, 1.0e-3f);
    map.resetToDefaults();
}

TEST_CASE ("midi: a fader that is down leaves resonance and bass as they are")
{
    Rig rig;
    for (const int param : { filterCtrlParam (FcReso), eqParam (EqBass) })
    {
        const int cc = rig.synth.getMidiMap().getCcFor (param);
        REQUIRE (cc >= 0);
        rig.cc (cc, 0);
        CHECK_NEAR (rig.synth.getValue (param), 0.0f, 1.0e-3f);
        rig.cc (cc, 127);
        CHECK_NEAR (rig.synth.getValue (param), paramInfo (param).max, 1.0e-3f);
    }
}

TEST_CASE ("midi: a program change loads a preset")
{
    Rig rig;
    auto& m = rig.synth.getPresets();
    for (const char* name : { "One", "Two" }) CHECK (m.saveUserPreset (name, "Bass", {}, {}, {}, true).wasOk());
    m.load (0);
    const bool more = m.getNumPresets() > 1 && ! m.getPreset (0).isFactory;
    juce::MidiBuffer midi;
    midi.addEvent (juce::MidiMessage::programChange (1, 1), 0);
    rig.play (midi);
    rig.synth.update();
    CHECK (m.getCurrentIndex() == 1);
    CHECK (! more || m.getCurrent().name == "Two");
    CHECK (rig.synth.getCurrentProgram() == 1);

    // What is moved before the program change is for the sound before, what is moved after it for the next
    rig.synth.setCurrentProgram (0);
    CHECK (m.getCurrentIndex() == 0);
    const int cutoff = filterCtrlParam (FcCutoff);
    const float own = rig.synth.getValue (cutoff);
    midi.addEvent (juce::MidiMessage::controllerEvent (1, 74, 0), 0); // comes after it
    rig.play (midi);
    rig.synth.update();
    CHECK (m.getCurrentIndex() == 1);
    CHECK_NEAR (rig.synth.getValue (cutoff), -100.0f, 1.0e-3f);
    midi.clear();
    midi.addEvent (juce::MidiMessage::controllerEvent (1, 74, 0), 0);
    midi.addEvent (juce::MidiMessage::programChange (1, 0), 0);
    rig.play (midi);
    rig.synth.update();
    CHECK (m.getCurrentIndex() == 0);
    CHECK_NEAR (rig.synth.getValue (cutoff), own, 1.0e-3f);
}

TEST_CASE ("midi: a wheel message after a program change is stronger than the position in the preset")
{
    Rig rig;
    auto& m = rig.synth.getPresets();
    m.initPatch();
    CHECK (m.saveUserPreset ("Plain", "Bass", {}, {}, "Wheels", true).wasOk());
    rig.synth.setValue (miscParam (0, MiscSource), (float) ModSource::ModWheel); // the next one counts on it
    const int plain = m.getCurrentProgram();
    rig.cc (1, 96);
    CHECK (m.saveUserPreset ("Up", "Bass", {}, {}, "Wheels", true).wasOk());
    const int up = m.getCurrentProgram();
    REQUIRE (plain != up);
    auto& wheel = rig.synth.getTelemetry().modWheel;
    const auto change = [&] (int program, int position)
    {
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::programChange (1, program), 0);
        if (position >= 0) midi.addEvent (juce::MidiMessage::controllerEvent (1, 1, position), 0);
        rig.play (midi);
        rig.synth.update();
        rig.play();
        return wheel.load() * 127.0f;
    };
    CHECK_NEAR (change (plain, 32), 32.0f, 1.0e-3f);
    CHECK_NEAR (change (up, -1), 96.0f, 1.0e-3f);
    CHECK_NEAR (change (plain, -1), 0.0f, 1.0e-3f);
    CHECK_NEAR (change (up, 5), 5.0f, 1.0e-3f);
}

TEST_CASE ("midi: a wheel message counts also if it comes while the program before it is being loaded")
{
    struct Loader final : juce::AudioPlayHead
    {
        explicit Loader (MigueloProcessor& s) : synth (s) {}
        juce::Optional<PositionInfo> getPosition() const override
        {
            synth.update(); // what the message thread does while this block is being played
            return {};
        }
        MigueloProcessor& synth;
    };
    for (const bool isExport : { false, true })
    {
        Rig rig;
        rig.synth.getPresets().loadFactoryPreset (5);
        rig.synth.setNonRealtime (isExport);
        rig.play (Rig::program (3));
        Loader loader (rig.synth);
        rig.synth.setPlayHead (&loader);
        rig.play (Rig::controller (1, 32, 100));
        rig.synth.setPlayHead (nullptr);
        CHECK (rig.synth.getPresets().getCurrentProgram() == 3);
        rig.play();
        CHECK_NEAR (rig.synth.getTelemetry().modWheel.load(), 32.0f / 127.0f, 1.0e-6f);
    }
}

TEST_CASE ("midi: an export plays a program at once, also while the one before is still being loaded")
{
    // With one difference the older program has moved everything when the newer one arrives. With two it goes on moving
    for (const int differences : { 1, 2 })
    {
        Rig rig;
        auto& m = rig.synth.getPresets();
        const LoudAndMute programs (rig.synth, differences);
        rig.synth.setCurrentProgram (programs.loud);
        rig.synth.setNonRealtime (true);
        rig.play (Rig::program (programs.mute));
        CHECK_LT (rig.playNote(), 1.0e-6f);
        {
            const DuringUpdate newer (rig.synth, [&] { rig.play (Rig::program (programs.loud)); });
            rig.synth.update();
        }
        CHECK (m.getCurrent().name == "Mute"); // the parameters are not there yet
        CHECK_GT (rig.playNote(), 0.05f);
        rig.synth.update();
        CHECK (m.getCurrent().name == "Loud");
        CHECK_GT (rig.playNote(), 0.05f);
    }
}

TEST_CASE ("midi: a controller after a program change is not lost while the one before is still being loaded")
{
    for (const bool isExport : { false, true })
    {
        Rig rig;
        const LoudAndMute programs (rig.synth, 1);
        rig.synth.setNonRealtime (isExport);
        rig.play (Rig::program (programs.loud));
        rig.synth.update();
        rig.play (Rig::program (programs.mute));
        {
            const DuringUpdate newer (rig.synth, [&] { rig.play (Rig::program (programs.loud)); rig.play (Rig::controller (7, 0, 0)); });
            rig.synth.update();
        }
        CHECK_LT (rig.playNote(), 1.0e-3f);
        rig.synth.update();
        CHECK (rig.synth.getPresets().getCurrent().name == "Loud");
        CHECK_NEAR (rig.synth.getValue (mixerParam (MixMain)), 0.0f, 1.0e-3f);
        CHECK_LT (rig.playNote(), 1.0e-3f);
    }
}

TEST_CASE ("midi: a controller that says the same again after a program change counts for the new sound")
{
    Rig rig;
    const LoudAndMute programs (rig.synth, 1);
    rig.play (Rig::controller (7, 0, 0));
    {
        const DuringUpdate newer (rig.synth, [&] { rig.play (Rig::program (programs.loud)); rig.play (Rig::controller (7, 0, 0)); });
        rig.synth.update(); // the first one is on its way to the parameter
    }
    rig.synth.update();
    CHECK (rig.synth.getPresets().getCurrent().name == "Loud");
    CHECK_NEAR (rig.synth.getValue (mixerParam (MixMain)), 0.0f, 1.0e-3f);
}

TEST_CASE ("midi: in an export the wheel of a preset does not stay for the next one")
{
    for (const bool isBeingLoaded : { false, true })
    {
        Rig rig;
        auto& m = rig.synth.getPresets();
        auto& wheel = rig.synth.getTelemetry().modWheel;
        m.initPatch();
        CHECK (m.saveUserPreset ("Plain", "Bass", {}, {}, "Wheels", true).wasOk());
        const int plain = m.getCurrentProgram();
        rig.synth.setValue (miscParam (0, MiscSource), (float) ModSource::ModWheel);
        rig.cc (1, 96);
        CHECK (m.saveUserPreset ("Up", "Bass", {}, {}, "Wheels", true).wasOk());
        const int up = m.getCurrentProgram();
        rig.synth.setCurrentProgram (plain);
        rig.cc (1, 0);

        rig.synth.setNonRealtime (true);
        rig.play (Rig::program (up));
        CHECK_NEAR (wheel.load() * 127.0f, 96.0f, 1.0e-3f);
        if (isBeingLoaded)
        {
            const DuringUpdate newer (rig.synth, [&] { rig.play (Rig::program (plain)); });
            rig.synth.update();
        }
        else rig.play (Rig::program (plain));
        for (int i = 0; i < 2; ++i)
        {
            rig.play();
            CHECK_NEAR (wheel.load(), 0.0f, 1.0e-6f);
            rig.synth.update();
        }
        CHECK (m.getCurrent().name == "Plain");
        rig.play();
        CHECK_NEAR (wheel.load(), 0.0f, 1.0e-6f);
    }
}

TEST_CASE ("midi: an export follows automation also while the program is being loaded")
{
    Rig rig;
    const LoudAndMute programs (rig.synth, 1);
    rig.synth.setNonRealtime (true);
    rig.play (Rig::program (programs.loud));
    CHECK_GT (rig.playNote(), 0.05f);
    float level = 1.0f;
    {
        const DuringUpdate host (rig.synth, [&]
        {
            std::thread ([&] // of its own, as in a host
            {
                rig.synth.getParam (oscParam (0, OscVoices)).setValueNotifyingHost (0.0f); // the load is past this one
                level = rig.playNote();
                rig.play (Rig::program (programs.loud)); // once more, and as it was saved
            }).join();
        });
        rig.synth.update();
    }
    CHECK_LT (level, 1.0e-3f);
    CHECK_GT (rig.playNote(), 0.05f);
    rig.synth.update();
    CHECK_GT (rig.playNote(), 0.05f);
}

TEST_CASE ("midi: what an export has automated after a program change stays when the program is loaded")
{
    struct Moves : juce::AudioProcessorParameter::Listener
    {
        void parameterValueChanged (int, float) override { ++count; }
        void parameterGestureChanged (int, bool) override {}
        int count = 0;
    };
    const int voices = oscParam (0, OscVoices), pan = oscParam (0, OscPan), phase = oscParam (0, OscPhase);
    for (const bool isExport : { false, true })
    {
        Rig rig;
        const LoudAndMute programs (rig.synth, 1);
        rig.synth.setNonRealtime (isExport);
        for (const int i : { pan, phase }) rig.synth.getParam (i).setValueNotifyingHost (1.0f); // this was for the sound before
        rig.play (Rig::program (programs.loud));
        rig.synth.getParam (voices).setValueNotifyingHost (0.0f);
        rig.synth.setValue (phase, paramInfo (phase).def);
        CHECK_LT (rig.playNote(), 1.0e-3f);
        Moves moves;
        rig.synth.getParam (phase).addListener (&moves);
        rig.synth.update();
        rig.synth.getParam (phase).removeListener (&moves);
        CHECK (moves.count == 0); // a host that is writing automation hears only of what moves
        CHECK (rig.synth.getPresets().getCurrent().name == "Loud" && juce::exactlyEqual (rig.synth.getValue (pan), paramInfo (pan).def));
        // While playing, that is only some milliseconds, and the program takes with it what has been moved meanwhile
        CHECK (rig.synth.getPresets().isModified() == isExport && juce::exactlyEqual (rig.synth.getValue (voices), 0.0f) == isExport);
        CHECK ((rig.playNote() < 1.0e-3f) == isExport);

        rig.play (Rig::program (programs.loud)); // and that for this one
        rig.synth.update();
        CHECK (! rig.synth.getPresets().isModified());
        CHECK_GT (rig.playNote(), 0.05f);
        rig.synth.getParam (voices).setValueNotifyingHost (0.0f);
        rig.synth.setCurrentProgram (programs.loud); // in the host's window
        CHECK_GT (rig.playNote(), 0.05f);
        std::thread ([&] { rig.synth.setCurrentProgram (programs.loud); }).join(); // not played before it is loaded, in no case
        rig.synth.getParam (voices).setValueNotifyingHost (0.0f);
        rig.synth.update();
        CHECK_GT (rig.playNote(), 0.05f);
    }
}

TEST_CASE ("midi: an export goes on with its program after one that does not exist")
{
    Rig rig;
    const LoudAndMute programs (rig.synth, 1);
    rig.synth.setNonRealtime (true);
    rig.play (Rig::program (programs.loud));
    rig.play (Rig::program (99));
    CHECK_GT (rig.playNote(), 0.05f);
    rig.synth.update();
    CHECK (rig.synth.getPresets().getCurrent().name == "Loud");
    CHECK_GT (rig.playNote(), 0.05f);

    // And what comes right after the export counts as well
    rig.play (Rig::program (programs.loud));
    rig.synth.setNonRealtime (false);
    rig.play (Rig::program (programs.mute));
    rig.synth.update();
    CHECK (rig.synth.getPresets().getCurrent().name == "Mute");
}

TEST_CASE ("midi: keys, pedal and controllers are followed while the host bypasses the synth")
{
    Rig rig;
    juce::MidiBuffer midi;
    midi.addEvent (juce::MidiMessage::noteOn (1, 60, 1.0f), 0);
    CHECK_GT (rig.play (midi), 0.01f);
    midi.clear();
    midi.addEvent (juce::MidiMessage::noteOff (1, 60), 0);
    midi.addEvent (juce::MidiMessage::controllerEvent (1, 1, 127), 0);
    rig.synth.processBlockBypassed (rig.audio, midi);
    CHECK (juce::exactlyEqual (rig.audio.getMagnitude (0, 512), 0.0f));
    for (int i = 0; i < 40; ++i) rig.play();
    CHECK (rig.synth.getTelemetry().heldNotes.load() == 0);
    CHECK_LT (rig.play(), 1.0e-6f);
    CHECK_NEAR (rig.synth.getTelemetry().modWheel.load(), 1.0f, 1.0e-6f);
}

TEST_CASE ("midi: a reset silences everything, also when it comes from another thread while the audio runs")
{
    Rig rig;
    juce::MidiBuffer chord;
    for (int note : { 48, 55, 60, 64 }) chord.addEvent (juce::MidiMessage::noteOn (1, note, 1.0f), 0);
    for (int fx : { distParam (DistOn), phaserParam (PhsOn), chorusParam (ChoOn), eqParam (EqOn), reverbParam (RevOn), delayParam (DlyOn), compParam (CmpOn), arpParam (ArpOn) })
        rig.synth.getParam (fx).setValueNotifyingHost (1.0f);
    CHECK_GT (rig.play (chord), 0.01f);
    rig.synth.reset();
    for (int i = 0; i < 20; ++i) CHECK (juce::exactlyEqual (rig.play(), 0.0f));

    std::atomic<bool> done { false };
    std::thread host ([&] { while (! done) rig.synth.reset(); });
    bool sane = true;
    for (int i = 0; i < 400; ++i)
    {
        const float level = rig.play (chord, 1 + (i * 37) % 512);
        sane = sane && std::isfinite (level) && level < 4.0f;
    }
    done = true;
    host.join();
    CHECK (sane);
    rig.play();
    CHECK_GT (rig.play (chord), 0.01f);
}

TEST_CASE ("midi: learn in either order, forget, and remember for other instances")
{
    const int drive = filterParam (0, FltDrive), pan = oscParam (3, OscPan);
    {
        Rig rig;
        auto& map = rig.synth.getMidiMap();
        map.startLearning();
        map.controlTouched (drive);
        rig.cc (20, 10);
        CHECK (! map.isLearning());
        CHECK (map.getCcFor (drive) == 20);
        map.startLearning();
        rig.cc (21, 10);
        CHECK (map.isLearning()); // waits for a control
        map.controlTouched (pan);
        rig.synth.update();
        CHECK (map.getCcFor (pan) == 21);

        rig.cc (20, 127);
        CHECK_NEAR (rig.synth.getValue (drive), 100.0f, 1.0e-3f);

        map.assign (pan, 20); // one controller, one parameter
        CHECK (map.getCcFor (drive) == -1);
        CHECK (map.getCcFor (pan) == 20);
        map.clear (pan);
        CHECK (map.getCcFor (pan) == -1);
        map.assign (drive, 22);
    }
    Rig another, third;
    CHECK (another.synth.getMidiMap().getCcFor (drive) == 22);
    another.synth.getMidiMap().assign (drive, 23);
    CHECK (third.synth.getMidiMap().getCcFor (drive) == 23); // also those that are open already
    another.synth.getMidiMap().resetToDefaults();
    CHECK (third.synth.getMidiMap().getCcFor (drive) == paramInfo (drive).defaultCC);
}

TEST_CASE ("midi: assignments that cannot be saved count until the host is closed")
{
    const int drive = filterParam (0, FltDrive), pan = oscParam (3, OscPan);
    const auto file = PresetLibrary::getUserFolder().getSiblingFile ("midi-map.json");
    file.deleteFile();
    REQUIRE (file.getChildFile ("in the way").createDirectory().wasOk()); // a folder stands where the file should go
    {
        Rig rig;
        rig.synth.getMidiMap().assign (drive, 20);
        rig.synth.getMidiMap().assign (pan, 21);
        Rig another;
        CHECK (another.synth.getMidiMap().getCcFor (drive) == 20);
        CHECK (another.synth.getMidiMap().getCcFor (pan) == 21);
        rig.synth.getMidiMap().resetToDefaults();
        CHECK (another.synth.getMidiMap().getCcFor (drive) == paramInfo (drive).defaultCC);
        CHECK (another.synth.getMidiMap().getCcFor (pan) == paramInfo (pan).defaultCC);
    }
    file.deleteRecursively();
}

TEST_CASE ("midi: what a later version has assigned stays in midi-map.json until somebody takes its controller")
{
    const int drive = filterParam (0, FltDrive), pan = oscParam (3, OscPan);
    const auto file = PresetLibrary::getUserFolder().getSiblingFile ("midi-map.json");
    file.replaceWithText (R"({ "format": "miguelo-midi-map", "news": 7, "cc": { "20": ")" + juce::String (paramInfo (drive).id) + R"(", "74": "of_a_later_version", "75": "another_one" } })");
    const auto assigned = [&file] (int cc) { return juce::JSON::parse (file)["cc"][juce::Identifier (juce::String (cc))].toString(); };
    Rig rig;
    auto& map = rig.synth.getMidiMap();
    CHECK (map.getCcFor (drive) == 20);
    map.assign (pan, 75);
    CHECK (assigned (20) == juce::String (paramInfo (drive).id) && assigned (75) == juce::String (paramInfo (pan).id));
    map.clear (pan);
    CHECK (assigned (75).isEmpty());
    CHECK (assigned (74) == "of_a_later_version" && (int) juce::JSON::parse (file)["news"] == 7);

    const auto elsewhere = file.getSiblingFile ("midi-map elsewhere.json");
    CHECK (file.moveFileTo (elsewhere) && file.getChildFile ("in the way").createDirectory().wasOk()); // even if the file cannot be deleted
    map.resetToDefaults();
    CHECK (file.deleteRecursively() && elsewhere.moveFileTo (file));
    map.assign (pan, 75);
    CHECK (assigned (74) == juce::String (paramInfo (filterCtrlParam (FcCutoff)).id));
    file.deleteFile();
}

TEST_CASE ("midi: no assignment gets lost when midi-map.json is damaged or out of reach")
{
    const int drive = filterParam (0, FltDrive), pan = oscParam (3, OscPan), driveB = filterParam (1, FltDrive);
    const auto file = PresetLibrary::getUserFolder().getSiblingFile ("midi-map.json");
    const auto elsewhere = file.getSiblingFile ("midi-map elsewhere.json"), damaged = file.getSiblingFile ("midi-map (damaged).json");
    // It is there but cannot be read, as when another program has it open
    const auto lock = [&] { CHECK (file.moveFileTo (elsewhere) && file.getChildFile ("in the way").createDirectory().wasOk()); };
    const auto unlock = [&] { CHECK (file.deleteRecursively() && elsewhere.moveFileTo (file)); };
    file.deleteFile();
    {
        Rig rig;
        rig.synth.getMidiMap().assign (drive, 20);
    }
    lock();
    {
        Rig rig;
        auto& map = rig.synth.getMidiMap();
        const int cutoff = filterCtrlParam (FcCutoff);
        CHECK (paramInfo (cutoff).defaultCC >= 0 && map.getCcFor (cutoff) == paramInfo (cutoff).defaultCC);
        map.assign (pan, 21);
        CHECK (map.getCcFor (pan) == 21); // for the time being
        unlock();
        map.assign (pan, 22);
        CHECK (map.getCcFor (pan) == 22 && map.getCcFor (drive) == 20);

        lock(); // now that we know what it holds, a change can wait until it is back
        map.assign (driveB, 23);
        unlock();
        map.assign (pan, 24);
        CHECK (map.getCcFor (driveB) == 23 && map.getCcFor (pan) == 24 && map.getCcFor (drive) == 20);
    }
    lock();
    {
        Rig rig;
        rig.synth.getMidiMap().resetToDefaults(); // whatever it holds
        unlock();
        rig.synth.getMidiMap().assign (pan, 25);
    }
    {
        Rig rig;
        CHECK (rig.synth.getMidiMap().getCcFor (pan) == 25 && rig.synth.getMidiMap().getCcFor (driveB) == paramInfo (driveB).defaultCC);
    }

    const auto text = file.loadFileAsString(), half = text.substring (0, text.length() / 2);
    file.replaceWithText (half, false, false, nullptr);
    {
        Rig rig;
        rig.synth.getMidiMap().assign (drive, 20);
    }
    CHECK (damaged.loadFileAsString() == half);
    {
        Rig rig;
        CHECK (rig.synth.getMidiMap().getCcFor (drive) == 20);
    }
    for (const auto& f : { file, damaged }) f.deleteFile();
}

TEST_CASE ("midi: hosts that give no song position do not freeze the arpeggiator")
{
    for (int kind = 0; kind < 4; ++kind)
    {
        Rig rig;
        FakeHost host;
        if (kind >= 1)
        {
            juce::AudioPlayHead::PositionInfo info;
            if (kind >= 2) info.setIsPlaying (true); // playing, but where?
            if (kind == 3) info.setBpm (240.0);
            host.info = info;
        }
        rig.synth.setPlayHead (&host);
        rig.synth.setValue (arpParam (ArpOn), 1.0f);
        juce::MidiBuffer midi;
        for (int n : { 60, 64, 67 }) midi.addEvent (juce::MidiMessage::noteOn (1, n, 1.0f), 0);
        rig.play (midi);
        for (int i = 0; i < 187; ++i) rig.play(); // two seconds
        const auto notes = (int) rig.synth.getTelemetry().noteOnCount.load();
        CHECK_NEAR (notes, kind == 3 ? 32 : 16, 1);
        rig.synth.setPlayHead (nullptr);
    }
}

TEST_CASE ("midi: the tail tells the host how long to listen")
{
    {
        MigueloProcessor synth;
        synth.setValue (delayParam (DlyOn), 1.0f);
        synth.setValue (delayParam (DlyFeedback), 80.0f);
        synth.prepareToPlay (48000.0, 512);
        CHECK_GT (synth.getTailLengthSeconds(), 5.0); // hosts ask before the first block
    }
    Rig rig;
    const double dry = rig.synth.getTailLengthSeconds();
    CHECK_GT (dry, 0.0);
    CHECK_LT (dry, 1.0);
    rig.synth.setValue (delayParam (DlyOn), 1.0f);
    rig.synth.setValue (delayParam (DlyFeedback), 90.0f);
    rig.play();
    for (int i = 0; i < 40; ++i) rig.play();
    CHECK_GT (rig.synth.getTailLengthSeconds(), dry + 5.0);
    CHECK (std::isfinite (rig.synth.getTailLengthSeconds()));
}
