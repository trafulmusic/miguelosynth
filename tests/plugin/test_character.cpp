// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt
// Miguelo himself: what he hears, how he feels about it, and that nothing can break his drawing.
#include "gui/character/MigueloPainter.h"
#include "gui/character/MigueloStage.h"
#include "support/MiniTest.h"

#include <cmath>
#include <limits>
#include <set>

using namespace miguelo;

namespace
{
constexpr float kFrame = 1.0f / 60.0f;

/** Somebody playing in front of a mood engine. */
struct Player
{
    MoodEngine engine;
    SoundFeatures sound;            // while playing
    float time = 0.0f, silentFor = 0.0f, untilNote = 0.0f;
    int moodChanges = 0;

    void step (bool isPlaying, float dt = kFrame)
    {
        SoundFeatures f;
        if (isPlaying)
        {
            f = sound;
            untilNote -= dt;
            if (untilNote <= 0.0f)
            {
                f.newNotes = std::max (1, sound.heldNotes);
                untilNote += 1.0f / std::max (0.1f, sound.notesPerSecond);
            }
        }
        silentFor = isPlaying ? 0.0f : silentFor + dt;
        f.silentFor = silentFor;
        const auto before = engine.mood();
        engine.advance (f, dt);
        moodChanges += engine.mood() != before ? 1 : 0;
        time += dt;
    }
    Mood play (float seconds, float dt = kFrame)   { return run (seconds, true, dt); }
    Mood wait (float seconds, float dt = kFrame)   { return run (seconds, false, dt); }
    Mood run (float seconds, bool isPlaying, float dt)
    {
        for (int i = 0; i < juce::roundToInt (seconds / dt); ++i) step (isPlaying, dt);
        return engine.mood();
    }
};

SoundFeatures melody()
{
    SoundFeatures f;
    f.level = 0.6f;
    f.mids = 0.8f;
    f.brightness = 0.45f;
    f.activeNotes = f.heldNotes = 1;
    f.lastVelocity = 0.6f;
    f.notesPerSecond = 2.0f;
    return f;
}

template <typename Change>
SoundFeatures melodyWith (Change&& change)
{
    auto f = melody();
    change (f);
    return f;
}

bool isFinite (const MigueloPose& pose)
{
    const auto values = toValues (pose);
    return std::all_of (values.begin(), values.end(), [] (float x) { return std::isfinite (x) && std::fabs (x) < 5000.0f; });
}

const juce::Rectangle<float> kSheet (0.0f, 0.0f, kSheetSize, kSheetSize);
} // namespace

//==============================================================================
TEST_CASE ("character: every kind of playing has its mood")
{
    const struct { Mood mood; SoundFeatures sound; } situations[] =
    {
        { Mood::Singing,  melody() },
        { Mood::BassFace, melodyWith ([] (auto& f) { f.bass = 0.85f; f.lastNote = 33; }) },
        { Mood::HighNote, melodyWith ([] (auto& f) { f.lastNote = 96; f.brightness = 0.8f; }) },
        { Mood::Euphoric, melodyWith ([] (auto& f) { f.heldNotes = f.activeNotes = 6; f.level = 0.8f; }) },
        { Mood::Angry,    melodyWith ([] (auto& f) { f.distortion = 0.9f; }) },
        { Mood::Dizzy,    melodyWith ([] (auto& f) { f.notesPerSecond = 16.0f; }) },
        { Mood::Dreamy,   melodyWith ([] (auto& f) { f.level = 0.35f; f.space = 0.7f; f.brightness = 0.3f; f.notesPerSecond = 0.3f; }) },
        { Mood::Cool,     melodyWith ([] (auto& f) { f.modWheel = 0.8f; }) },
        { Mood::Sweating, melodyWith ([] (auto& f) { f.activeNotes = 16; f.voiceLoad = 1.0f; }) },
        { Mood::Scared,   melodyWith ([] (auto& f) { f.level = 1.0f; f.clipping = 0.8f; }) }
    };
    for (const auto& s : situations)
    {
        Player p;
        p.sound = s.sound;
        const auto mood = p.play (3.0f);
        INFO ("%-10s -> %s", moodName (s.mood), moodName (mood));
        CHECK (mood == s.mood);
        CHECK (p.wait (4.0f) == Mood::Happy);
    }
}

TEST_CASE ("character: silence bores him to sleep")
{
    Player p;
    CHECK (p.wait (7.0f) == Mood::Happy);
    CHECK (p.wait (4.0f) == Mood::Bored);
    CHECK (p.wait (8.0f) == Mood::Sleepy);
    CHECK (p.wait (10.0f) == Mood::Asleep);
    CHECK_GT (p.engine.pose().leftEye.lid, 0.95f);
    CHECK_GT (p.engine.pose().nightcap, 0.9f);
    CHECK (p.wait (600.0f) == Mood::Asleep);
}

TEST_CASE ("character: a note wakes him up startled, then he sings")
{
    Player p;
    p.sound = melodyWith ([] (auto& f) { f.lastVelocity = 0.2f; });
    p.wait (40.0f);
    p.step (true);
    CHECK (p.engine.mood() == Mood::Surprised);
    p.play (0.4f);
    CHECK_LT (p.engine.pose().leftEye.lid, 0.1f);
    CHECK_GT (p.engine.pose().leftEye.size, 1.15f);
    CHECK (p.play (2.0f) == Mood::Singing);
}

TEST_CASE ("character: only a loud note after silence surprises him, at any frame rate")
{
    for (const float dt : { 1.0f / 30.0f, 1.0f / 60.0f, 1.0f / 144.0f })
        for (const float velocityOfNote : { 0.3f, 0.65f, 0.9f, 1.0f })
        {
            Player p;
            p.sound = melodyWith ([=] (auto& f) { f.lastVelocity = velocityOfNote; });
            p.wait (5.0f, dt);
            p.step (true, dt);
            CHECK ((p.engine.mood() == Mood::Surprised) == (velocityOfNote > 0.8f));
        }
}

TEST_CASE ("character: he gets used to single loud notes")
{
    Player p;
    p.sound = melodyWith ([] (auto& f) { f.lastVelocity = 1.0f; f.notesPerSecond = 0.2f; });
    int frights = 0;
    for (int note = 0; note < 10; ++note)
    {
        p.wait (5.0f);
        p.untilNote = 0.0f;
        p.step (true);
        frights += p.engine.mood() == Mood::Surprised ? 1 : 0;
        p.play (0.5f);
    }
    INFO ("jumped %d times", frights);
    CHECK_GT (frights, 0);
    CHECK_LT (frights, 4);
}

TEST_CASE ("character: clipping scares him now and then, not all the time")
{
    Player p;
    p.sound = melodyWith ([] (auto& f) { f.level = 1.0f; f.clipping = 1.0f; });
    int frights = 0, scaredFrames = 0;
    constexpr int frames = 60 * 60;
    for (int i = 0; i < frames; ++i)
    {
        const auto before = p.engine.mood();
        p.step (true);
        const bool isScared = p.engine.mood() == Mood::Scared;
        frights += isScared && before != Mood::Scared ? 1 : 0;
        scaredFrames += isScared ? 1 : 0;
    }
    INFO ("scared %d times in a minute, %.0f %% of the time", frights, 100.0f * (float) scaredFrames / (float) frames);
    CHECK_GT (frights, 1);
    CHECK_LT (frights, 6);
    CHECK_LT (scaredFrames, frames * 3 / 10);
}

TEST_CASE ("character: short stabs are as exciting as long chords")
{
    const auto chord = melodyWith ([] (auto& f) { f.heldNotes = f.activeNotes = 5; f.level = 0.75f; });
    const auto gap = melodyWith ([] (auto& f) { f.heldNotes = f.activeNotes = 0; f.level = 0.15f; });
    Player p;
    for (int stab = 0; stab < 12; ++stab)
    {
        if (stab == 2) p.moodChanges = 0;
        p.sound = chord;
        p.play (0.25f);
        p.sound = gap;
        p.play (0.25f);
    }
    CHECK (p.engine.mood() == Mood::Euphoric);
    CHECK (p.moodChanges == 0);
}

TEST_CASE ("character: tickling escalates until he has had enough")
{
    Player p;
    p.wait (3.0f);
    p.engine.tickle();
    CHECK (p.engine.mood() == Mood::Tickled);
    CHECK (p.wait (3.0f) == Mood::Happy);
    int clicks = 0;
    while (p.engine.mood() != Mood::Annoyed && clicks < 50)
    {
        p.engine.tickle();
        ++clicks;
        p.wait (0.15f);
    }
    INFO ("annoyed after %d clicks", clicks);
    CHECK_GT (clicks, 3);
    CHECK_LT (clicks, 12);
    CHECK (p.wait (6.0f) == Mood::Happy);

    // Poking wakes him, and it takes a while until he falls asleep again
    CHECK (p.wait (40.0f) == Mood::Asleep);
    p.engine.tickle();
    CHECK (p.wait (4.0f) == Mood::Happy);
}

TEST_CASE ("character: moods do not flicker")
{
    // Every feature wanders slowly across its threshold and jumps around it from frame to frame
    Rng random;
    Player p;
    float shortest = 100.0f, since = 0.0f;
    p.sound = melody();
    p.play (2.0f);
    p.moodChanges = 0;
    for (int i = 0; i < 60 * 120; ++i)
    {
        auto around = [&, i] (float centre, float seconds, float jitter)
        {
            return centre * (1.0f + 0.4f * std::sin (kFrame * (float) i * 6.28f / seconds) + jitter * random.nextBipolar());
        };
        p.sound = melodyWith ([&] (auto& f)
        {
            f.level = around (0.45f, 3.0f, 0.4f);
            f.bass = around (0.55f, 4.1f, 0.4f);
            f.distortion = around (0.4f, 5.3f, 0.3f);
            f.heldNotes = f.activeNotes = juce::roundToInt (around (4.5f, 6.7f, 0.3f));
            f.notesPerSecond = around (11.0f, 7.9f, 0.4f);
            f.lastNote = juce::roundToInt (around (84.0f, 9.1f, 0.05f));
            f.modWheel = around (0.25f, 11.3f, 0.8f);
        });
        const auto before = p.engine.mood();
        p.step (true);
        since += kFrame;
        if (p.engine.mood() == before) continue;
        shortest = std::min (shortest, since);
        since = 0.0f;
    }
    INFO ("%d changes in two minutes, the shortest mood lasted %.2f s", p.moodChanges, shortest);
    CHECK_GT (shortest, 0.3f);
    CHECK_GT (p.moodChanges, 10);
    CHECK_LT (p.moodChanges, 90);
}

TEST_CASE ("character: the same music gives the same performance")
{
    Player a, b;
    Rng random;
    for (int i = 0; i < 60 * 60; ++i)
    {
        const bool isPlaying = i % 900 < 500;
        if (i % 60 == 0)
            a.sound = melodyWith ([&] (auto& f) { f.level = random.next01(); f.bass = random.next01(); f.lastVelocity = random.next01(); f.notesPerSecond = 12.0f * random.next01(); });
        b.sound = a.sound;
        if (i % 700 == 0) { a.engine.tickle(); b.engine.tickle(); }
        a.step (isPlaying);
        b.step (isPlaying);
        if (toValues (a.engine.pose()) != toValues (b.engine.pose()) || a.engine.takeWords() != b.engine.takeWords()) { CHECK (false); return; }
    }
    CHECK (true);
}

TEST_CASE ("character: each window has a performance of its own, also when it opens in the middle of a song")
{
    std::set<juce::String> first;
    for (uint32_t seed = 1; seed <= 40; ++seed)
    {
        Player p;
        p.engine = MoodEngine (seed * 0x9E3779B9u);
        p.sound = melody();
        const char8_t* words = nullptr;
        for (int i = 0; i < 60 * 40 && words == nullptr; ++i) { p.step (true); words = p.engine.takeWords(); }
        if (words != nullptr) first.insert (words);
    }
    CHECK_GT ((int) first.size(), 2);
}

TEST_CASE ("character: the frame rate does not change the performance")
{
    for (const auto& sound : { melody(), melodyWith ([] (auto& f) { f.distortion = 0.9f; f.level = 0.8f; }) })
    {
        Player slow, fast;
        slow.sound = fast.sound = sound;
        CHECK (slow.play (3.0f, 1.0f / 30.0f) == fast.play (3.0f, 1.0f / 144.0f));
        CHECK_NEAR (slow.engine.pose().sunglasses, fast.engine.pose().sunglasses, 0.05f);
        CHECK_NEAR (slow.engine.pose().rightArm.handX, fast.engine.pose().rightArm.handX, 12.0f);
        CHECK_NEAR (slow.engine.pose().leftArm.handY, fast.engine.pose().leftArm.handY, 20.0f);
    }
}

TEST_CASE ("character: no input can break his drawing")
{
    constexpr float nan = std::numeric_limits<float>::quiet_NaN(), infinity = std::numeric_limits<float>::infinity();
    constexpr float nasty[] = { nan, infinity, -infinity, 1.0e30f, -1.0e30f, 0.0f, -1.0f, 1.0f, 1.0e-30f, 1000.0f };
    Rng random;
    MoodEngine engine;
    juce::Image canvas (juce::Image::ARGB, 120, 90, true, juce::SoftwareImageType());
    juce::Graphics g (canvas);
    auto any = [&] { return nasty[random.nextU32() % std::size (nasty)]; };

    bool ok = true;
    for (int i = 0; i < 20000 && ok; ++i)
    {
        SoundFeatures f;
        for (auto* x : { &f.level, &f.bass, &f.mids, &f.treble, &f.brightness, &f.clipping, &f.silentFor, &f.lastVelocity, &f.notesPerSecond,
                         &f.voiceLoad, &f.pitchBend, &f.modWheel, &f.bpm, &f.distortion, &f.space })
            *x = random.next01() < 0.4f ? any() : random.next01();
        f.newNotes = (int) (random.nextU32() % 3) - 1;
        f.heldNotes = (int) random.nextU32();
        f.activeNotes = (int) random.nextU32();
        f.lastNote = (int) random.nextU32();
        if (random.next01() < 0.05f) engine.tickle();
        if (random.next01() < 0.05f) engine.lookAt ({ any(), any() });
        engine.advance (f, random.next01() < 0.1f ? any() : 0.05f * random.next01());

        const auto at = locateMiguelo (kSheet, engine.pose());
        ok = isFinite (engine.pose()) && at.eyes.isFinite() && at.stem.isFinite() && at.leftHand.isFinite() && at.rightHand.isFinite();
        if (i % 50 == 0) drawMiguelo (g, canvas.getBounds().toFloat(), engine.pose());
    }
    CHECK (ok);
}

TEST_CASE ("character: he settles instead of oscillating")
{
    // Shaken by a hail of notes at full force, he has to be calm again after two seconds
    Player p;
    p.sound = melodyWith ([] (auto& f) { f.lastVelocity = 1.0f; f.notesPerSecond = 9.0f; f.level = 1.0f; });
    float most = 0.0f;
    for (int i = 0; i < 60 * 20; ++i)
    {
        p.step (true);
        most = std::max (most, std::fabs (p.engine.pose().squash));
    }
    CHECK_LT (most, 0.61f);
    p.wait (3.5f);
    const auto before = p.engine.pose();
    p.wait (kFrame);
    CHECK_LT (std::fabs (p.engine.pose().squash - before.squash), 0.02f);
    CHECK_LT (std::fabs (p.engine.pose().bend - before.bend), 0.02f);
}

TEST_CASE ("character: the pitch wheel bends all of him")
{
    float stem[3] {};
    for (int i = 0; i < 3; ++i)
    {
        Player p;
        p.sound = melodyWith ([=] (auto& f) { f.pitchBend = (float) (i - 1); });
        p.play (3.0f);
        stem[i] = locateMiguelo (kSheet, p.engine.pose()).stem.x;
    }
    INFO ("stem at %.0f, %.0f, %.0f", stem[0], stem[1], stem[2]);
    CHECK_LT (stem[0], stem[1] - 80.0f);
    CHECK_GT (stem[2], stem[1] + 80.0f);
}

TEST_CASE ("character: his eyes follow what happens around him")
{
    for (const float side : { -1.0f, 1.0f })
    {
        Player p;
        p.wait (4.0f);
        for (int i = 0; i < 30; ++i)
        {
            p.engine.lookAt ({ side, 0.5f });
            p.step (false);
        }
        CHECK_GT (p.engine.pose().gazeX * side, 0.8f);
        CHECK_GT (p.engine.pose().turn * side, 0.3f);
        CHECK_GT (p.engine.pose().gazeY, 0.3f);
    }
}

TEST_CASE ("character: he does not talk all the time")
{
    Player p;
    p.sound = melody();
    std::vector<float> moments;
    for (int i = 0; i < 60 * 180; ++i)
    {
        if (i % 600 == 0) p.sound = melodyWith ([i] (auto& f) { f.bass = i % 1200 == 0 ? 0.9f : 0.1f; });
        p.step (i % 3000 < 2400);
        if (p.engine.takeWords() != nullptr) moments.push_back (p.time);
    }
    float closest = 100.0f;
    for (size_t i = 1; i < moments.size(); ++i) closest = std::min (closest, moments[i] - moments[i - 1]);
    INFO ("%d bubbles in three minutes, at least %.1f s apart", (int) moments.size(), closest);
    CHECK_GT ((int) moments.size(), 5);
    CHECK_LT ((int) moments.size(), 26);
    CHECK_GT (closest, 2.0f);
}

//==============================================================================
namespace
{
/** A plugin that plays a waveform into the telemetry. */
struct Source
{
    double rate = 48000.0;
    Telemetry telemetry;
    SoundAnalyser analyser;
    std::array<float, kNumParams> values;
    double phase = 0.0;

    explicit Source (double sampleRate) : rate (sampleRate) { getDefaultValues (values.data()); }

    template <typename Wave>
    SoundFeatures run (float seconds, double hz, float gain, Wave&& wave)
    {
        SoundFeatures f;
        std::vector<float> block ((size_t) juce::roundToInt (rate / 60.0));
        for (int frame = 0; frame < juce::roundToInt (seconds * 60.0f); ++frame)
        {
            for (auto& x : block)
            {
                x = gain * wave ((float) phase);
                phase += hz / rate;
                phase -= std::floor (phase);
            }
            telemetry.pushAudio (block.data(), block.data(), (int) block.size());
            f = analyser.analyse (telemetry, values.data(), rate, kFrame);
        }
        return f;
    }
};
float sine (float phase)   { return std::sin (juce::MathConstants<float>::twoPi * phase); }
float saw (float phase)    { return 2.0f * phase - 1.0f; }
constexpr double kRates[] = { 44100.0, 48000.0, 88200.0, 96000.0, 176400.0, 192000.0 };
} // namespace

TEST_CASE ("character: hears the same at every sample rate")
{
    for (const double rate : kRates)
    {
        Source low (rate), middle (rate), high (rate);
        const auto a = low.run (0.5f, 55.0, 0.3f, sine), b = middle.run (0.5f, 440.0, 0.3f, sine), c = high.run (0.5f, 5000.0, 0.3f, sine);
        INFO ("%6.0f Hz: level %.2f %.2f %.2f  bass %.2f %.2f %.2f  brightness %.2f %.2f %.2f", rate, a.level, b.level, c.level,
              a.bass, b.bass, c.bass, a.brightness, b.brightness, c.brightness);
        for (const auto& f : { a, b, c }) CHECK_NEAR (f.level, b.level, 0.03f);
        CHECK_GT (a.bass, 0.95f);
        CHECK_GT (b.mids, 0.95f);
        CHECK_GT (c.treble, 0.95f);
        CHECK_LT (a.brightness, 0.1f);
        CHECK_NEAR (b.brightness, 0.32f, 0.08f);
        CHECK_GT (c.brightness, 0.85f);
        CHECK_NEAR (a.bass + a.mids + a.treble, 1.0f, 0.01f);
    }
}

TEST_CASE ("character: loudness, clipping and silence")
{
    for (const double rate : kRates)
    {
        Source s (rate);
        const auto soft = s.run (0.4f, 220.0, 0.02f, sine), loud = s.run (0.4f, 220.0, 0.6f, sine);
        CHECK_GT (soft.level, 0.05f);
        CHECK_GT (loud.level, soft.level + 0.4f);
        CHECK_NEAR (loud.clipping, 0.0f, 0.001f);
        CHECK_GT (s.run (0.2f, 220.0, 1.4f, sine).clipping, 0.6f);
        const auto after = s.run (3.0f, 220.0, 0.0f, sine);
        CHECK_NEAR (after.level, 0.0f, 0.001f);
        CHECK_LT (after.clipping, 0.02f);
        CHECK_NEAR (after.silentFor, 3.0f, 0.12f);
    }
}

TEST_CASE ("character: silence when the host stops calling the plugin")
{
    Source s (48000.0);
    CHECK_GT (s.run (0.5f, 220.0, 0.5f, sine).level, 0.5f);
    SoundFeatures f;
    for (int i = 0; i < 120; ++i) f = s.analyser.analyse (s.telemetry, s.values.data(), s.rate, kFrame);
    CHECK_NEAR (f.level, 0.0f, 0.001f);
    CHECK_GT (f.silentFor, 1.5f);
}

TEST_CASE ("character: the waveform stands still")
{
    for (const double rate : kRates)
        for (const int note : { 28, 45, 60, 81, 100 })
        {
            Source s (rate);
            s.telemetry.lastNote = note;
            const double hz = 440.0 * std::exp2 ((note - 69) / 12.0);
            const auto before = s.run (1.0f, hz, 0.5f, saw).scope;
            float apart = 0.0f;
            const auto after = s.run (0.05f, hz, 0.5f, saw).scope;
            for (size_t i = 0; i < before.size(); ++i) apart += std::fabs (before[i] - after[i]) / (float) before.size();
            if (apart > 0.12f) INFO ("%.0f Hz, note %d: %.3f", rate, note, apart);
            CHECK_LT (apart, 0.12f);
        }
}

TEST_CASE ("character: counts notes and strokes")
{
    for (const float notesPerSecond : { 2.0f, 8.0f, 16.0f })
    {
        Source s (48000.0);
        s.telemetry.noteOnCount = 1234; // played before the window was opened
        float untilNote = 0.0f;
        int heard = 0, played = 0;
        SoundFeatures f = s.run (kFrame, 220.0, 0.3f, sine);
        CHECK (f.newNotes == 0);
        for (int i = 0; i < 60 * 5; ++i)
        {
            untilNote -= kFrame;
            if (untilNote <= 0.0f)
            {
                s.telemetry.noteOnCount += 3; // a chord is one stroke
                played += 3;
                untilNote += 1.0f / notesPerSecond;
            }
            f = s.run (kFrame, 220.0, 0.3f, sine);
            heard += f.newNotes;
        }
        INFO ("%.0f strokes per second, measured %.1f", notesPerSecond, f.notesPerSecond);
        CHECK (heard == played);
        CHECK_NEAR (f.notesPerSecond, notesPerSecond, 0.15f * notesPerSecond);
    }
}

TEST_CASE ("character: knows distortion and space from the patch")
{
    Source s (48000.0);
    CHECK_LT (s.run (0.1f, 220.0, 0.3f, sine).distortion, 0.01f);
    CHECK_LT (s.run (0.1f, 220.0, 0.3f, sine).space, 0.01f);
    s.values[distParam (DistOn)] = 1.0f;
    s.values[distParam (DistAmount)] = 70.0f;
    s.values[distParam (DistMix)] = 100.0f;
    s.values[reverbParam (RevOn)] = 1.0f;
    s.values[reverbParam (RevSize)] = 80.0f;
    s.values[reverbParam (RevMix)] = 40.0f;
    const auto f = s.run (0.1f, 220.0, 0.3f, sine);
    CHECK_GT (f.distortion, 0.6f);
    CHECK_GT (f.space, 0.4f);
    s.values[distParam (DistAmount)] = 15.0f; // only rounds the peaks: no reason to get angry
    CHECK_LT (s.run (0.1f, 220.0, 0.3f, sine).distortion, 0.2f);
}

//==============================================================================
TEST_CASE ("character: the stage paints at every size")
{
    for (const auto size : { juce::Point<int> (250, 200), juce::Point<int> (390, 293), juce::Point<int> (392, 418), juce::Point<int> (1200, 900), juce::Point<int> (1, 1) })
    {
        MigueloStage stage;
        stage.setSize (size.x, size.y);
        auto f = melodyWith ([] (auto& x) { x.heldNotes = 6; x.level = 0.9f; x.newNotes = 1; });
        for (int i = 0; i < 90; ++i) stage.advance (f, kFrame);
        stage.say (juce::String (u8"\u00a1Hola!"));
        for (const float dt : { std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(), -1.0f, 1000.0f }) stage.advance (f, dt);
        for (int i = 0; i < 20; ++i) stage.advance (f, kFrame);
        const auto image = stage.createComponentSnapshot (stage.getLocalBounds(), true, 1.0f);
        if (size.x < 100) continue;

        int yellow = 0;
        for (int y = 0; y < image.getHeight(); ++y)
            for (int x = 0; x < image.getWidth(); ++x)
            {
                const auto c = image.getPixelAt (x, y);
                yellow += c.getRed() > 240 && c.getGreen() > 190 && c.getBlue() < 90 ? 1 : 0;
            }
        CHECK_GT ((float) yellow / (float) (size.x * size.y), 0.03f);
        CHECK (image.getPixelAt (0, 0).getAlpha() == 0);
        CHECK (image.getPixelAt (size.x - 1, size.y - 1).getAlpha() == 0);
        CHECK (image.getPixelAt (size.x / 2, 2).getAlpha() == 255);
    }
}
