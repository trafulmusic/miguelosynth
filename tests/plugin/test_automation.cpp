// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt
// The automation of VST3 and CLAP hosts, which comes with its times: all that happens after the wrappers. With them it is in tests/host.
#include "plugin/PluginProcessor.h"
#include "support/Analysis.h"
#include "support/MiniTest.h"

#include <thread>

using namespace miguelo;
using namespace analysis;

namespace
{
const int volume = oscParam (0, OscVolume);

struct Point { int time; float position; };
using Points = std::vector<Point>;

juce::MidiBuffer at (int time, const juce::MidiMessage& message)
{
    juce::MidiBuffer midi;
    midi.addEvent (message, time);
    return midi;
}
const auto note = juce::MidiMessage::noteOn (1, 57, 1.0f);

struct Rig
{
    MigueloProcessor synth;
    std::vector<float> sound;

    explicit Rig (bool isExport = false)
    {
        synth.setNonRealtime (isExport);
        synth.setExportUltra (false);
        synth.prepareToPlay (48000.0, 4096);
    }

    /** As the wrappers do it: first the points with their times, then the parameter takes the last one that counts, if it is not there
        already. A step is what CLAP hosts send. */
    void send (int param, const Points& points, bool isStep = false)
    {
        auto& target = synth.getParam (param);
        float last = target.getValue();
        for (const auto& p : points)
            if (synth.addAutomation (param, p.time, p.position, isStep)) last = p.position;
        if (! juce::exactlyEqual (target.getValue(), last)) target.setValueNotifyingHost (last);
    }

    void play (int samples, const juce::MidiBuffer& events = {})
    {
        juce::AudioBuffer<float> audio (2, samples);
        auto midi = events;
        synth.processBlock (audio, midi);
        sound.insert (sound.end(), audio.getReadPointer (0), audio.getReadPointer (0) + samples);
    }
};

/** Two programs in a bank of their own: the volume is at half and at full, where it stays. */
struct HalfAndFull
{
    explicit HalfAndFull (MigueloProcessor& synth)
    {
        for (int* program : { &half, &full })
        {
            synth.setValue (volume, program == &half ? 50.0f : 100.0f);
            CHECK (synth.getPresets().saveUserPreset (program == &half ? "Half" : "Full", "Bass", {}, {}, "Automation", true).wasOk());
            *program = synth.getPresets().getCurrentProgram();
        }
    }
    int half = 0, full = 0;
};

/** The message thread, in the middle of a block: after the synth has read its parameters. */
struct Loader final : juce::AudioPlayHead
{
    explicit Loader (MigueloProcessor& s) : synth (s) {}
    juce::Optional<PositionInfo> getPosition() const override
    {
        synth.update();
        return {};
    }
    MigueloProcessor& synth;
};

/** A VST3 host gives the processor what it hears from the plugin. */
struct Echo final : juce::AudioProcessorListener
{
    explicit Echo (Rig& r) : rig (r) { rig.synth.addListener (this); }
    ~Echo() override { rig.synth.removeListener (this); }
    void audioProcessorParameterChanged (juce::AudioProcessor*, int param, float position) override
    {
        if (isHost) return;
        heard.emplace_back (param, position);
        if (onHearing != nullptr) onHearing (param);
    }
    void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails&) override {}
    void giveBack (int time = 0)
    {
        for (const auto& [param, position] : std::exchange (heard, {})) move (param, { { time, position } });
    }
    void move (int param, const Points& points)
    {
        const juce::ScopedValueSetter<bool> itIsMe (isHost, true);
        rig.send (param, points);
    }

    Rig& rig;
    std::vector<std::pair<int, float>> heard;
    std::function<void (int)> onHearing;
    bool isHost = false;
};
} // namespace

TEST_CASE ("automation: without any, the engine gets what it got in version 1.0")
{
    // All the values at the start of a block, together with its length, and then the sound in one piece from event to event
    Rig rig;
    const auto engine = std::make_unique<Engine>();
    std::array<float, (size_t) kNumParams> values {};
    auto read = [&]
    {
        for (int i = 0; i < kNumParams; ++i) values[(size_t) i] = rig.synth.getValue (i);
        return values.data();
    };
    engine->prepare (48000.0, 4096);
    engine->setParams (read());
    std::vector<float> expected, left (4096), right (4096);
    Rng rng;
    for (int block = 0; block < 300; ++block)
    {
        const int sizes[] { 1, 16, 37, 64, 441, 512, 1024 }, n = sizes[rng.nextU32() % 7], time = (int) (rng.nextU32() % (uint32_t) n);
        const bool isOn = rng.nextU32() % 3 > 0;
        if (block % 3 == 0) rig.synth.setValue (volume, 100.0f * rng.next01()); // somebody turns the knob
        rig.play (n, at (time, isOn ? note : juce::MidiMessage::noteOff (1, 57)));

        engine->setParams (read(), n);
        engine->process (left.data(), right.data(), time);
        if (isOn) engine->noteOn (57, 1.0f);
        else      engine->noteOff (57);
        engine->process (left.data() + time, right.data() + time, n - time);
        expected.insert (expected.end(), left.begin(), left.begin() + n);
    }
    CHECK_GT (rms (expected), 0.01);
    CHECK (rig.sound == expected);
}

TEST_CASE ("automation: a host that sends one value per block, at its first sample, sounds as in version 1.0")
{
    const int moving[] { volume, mixerParam (MixMain), filterParam (0, FltCutoff), ampEnvParam (0, AmpSustain), oscParam (0, OscWave), kAmpLinkParam, delayParam (DlyOn) };
    for (const bool isExport : { false, true })
        for (const bool isStep : { false, true })
        {
            Rig rig (isExport), old (isExport); // in 1.0 only the parameter had it
            HalfAndFull programs (rig.synth);
            programs = HalfAndFull (old.synth);
            for (auto* r : { &rig, &old }) r->synth.setValue (filterParam (0, FltType), (float) FilterType::LowPass);
            Rng rng;
            for (int block = 0; block < 400; ++block)
            {
                for (const int param : moving)
                    if (rng.nextU32() % 8 < (uint32_t) (block / 100) * 2 + 1) // now and then, and later in every block
                    {
                        const float position = rng.next01();
                        rig.send (param, { { 0, position } }, isStep);
                        old.synth.getParam (param).setValueNotifyingHost (position);
                    }
                const int sizes[] { 1, 1, 16, 37, 64, 441, 512, 1024 }, n = sizes[rng.nextU32() % 8], time = (int) (rng.nextU32() % (uint32_t) n);
                const auto what = rng.nextU32() % 16;
                const auto midi = at (time, what == 0 ? juce::MidiMessage::programChange (1, rng.nextU32() % 2 == 0 ? programs.half : programs.full)
                                          : what == 1 ? juce::MidiMessage::controllerEvent (1, rig.synth.getMidiMap().getCcFor (volume), (int) (rng.nextU32() % 128))
                                          : what < 5  ? juce::MidiMessage::noteOff (1, 57) : note);
                const bool isTimer = rng.nextU32() % 8 == 0;
                for (auto* r : { &rig, &old })
                {
                    r->play (n, midi);
                    if (isTimer) r->synth.update();
                }
            }
            CHECK_GT (rms (rig.sound), 0.001);
            CHECK (rig.sound == old.sound);
        }
}

TEST_CASE ("automation: the curve of the host is followed at every block size")
{
    // Up in a line, down, flat, and a jump
    auto curve = [] (int t)
    {
        if (t >= 40000) return 0.9;
        if (t >= 28800) return std::max (0.4, 0.8 - 0.4 * (t - 28800) / 4800.0);
        return std::clamp (0.2 + 0.6 * (t - 4800) / 24000.0, 0.2, 0.8);
    };
    const int corners[] { 4800, 28800, 33600, 39999, 40000 };
    // A VST3 host sends the corners and where the curve is at the end of the block, some also at its start. Others send samples of the curve
    struct Host { const char* name; bool isStep, sendsStart; int every; };
    const Host hosts[] { { "VST3, last sample", false, false, 0 }, { "VST3, first and last", false, true, 0 }, { "VST3, every 64 samples", false, false, 64 },
                         { "VST3, every sample", false, false, 1 }, { "CLAP, every 64 samples", true, false, 64 }, { "CLAP, every sample", true, false, 1 } };
    const std::vector<std::vector<int>> patterns { { 64 }, { 441 }, { 1024 }, { 2048 }, { 1, 1, 1, 37, 200, 16, 333 } };
    auto play = [&] (const Host* host, const std::vector<int>& blocks)
    {
        Rig rig;
        rig.synth.setValue (oscParam (0, OscWave), (float) Wave::Sine);
        rig.synth.setValue (volume, host != nullptr ? 20.0f : 100.0f);
        for (size_t k = 0; rig.sound.size() < 48000; ++k)
        {
            const int start = (int) rig.sound.size(), n = std::min (blocks[k % blocks.size()], 48000 - start);
            Points points;
            for (int t = 0; host != nullptr && start > 0 && t < n; ++t)
                if (host->every > 0 ? (start + t) % host->every == 0
                                    : t == n - 1 || (t == 0 && host->sendsStart) || std::find (std::begin (corners), std::end (corners), start + t) != std::end (corners))
                    points.push_back ({ t, (float) curve (start + t) });
            if (! points.empty()) rig.send (volume, points, host->isStep);
            rig.play (n, start == 0 ? at (0, juce::MidiMessage::noteOn (1, 83, 1.0f)) : juce::MidiBuffer());
        }
        return rig.sound;
    };
    const auto full = play (nullptr, { 1024 });
    for (const auto& host : hosts)
        for (const auto& blocks : patterns)
        {
            if (host.every == blocks[0]) continue; // one value per block, at its start: that is as in 1.0
            const auto x = play (&host, blocks);
            double worst = 0.0;
            for (int t = 1024; t < 47000; t += 256)
                if (t < 40000 || t > 40640) worst = std::max (worst, std::abs (gainAt (x, full, (size_t) t) - curve (t)));
            const double noise = besideTone (x, 4800 + 2048, 48000.0, 987.8, 40.0);
            INFO ("%s, blocks of %d%s: %.2f %% away at most, %.0f dB beside the tone", host.name, blocks[0], blocks.size() > 1 ? " and others" : "", 100.0 * worst, noise);
            CHECK_LT (worst, 0.01); // 12 ms late would be 0.05
            CHECK_LT (noise, -80.0);
        }
}

TEST_CASE ("automation: a jump is heard at its sample")
{
    enum { Neighbours, SameSample, Step }; // two points of a VST3 host, or one of a CLAP host
    for (const int kind : { Neighbours, SameSample, Step })
        for (const int time : { 1, 15, 16, 17, 700, 1023, 0 })
        {
            auto play = [&] (const Points& points, float start)
            {
                Rig rig;
                rig.synth.setValue (volume, 100.0f * start);
                rig.play (1024, at (0, note));
                rig.send (volume, { { 1000, start } }, kind == Step);
                rig.play (1024);
                rig.send (delayParam (DlyFeedback), { { 1022, 0.9f }, { 1023, 0.1f } }, kind == Step); // the first in the list, though the last in time
                if (! points.empty()) rig.send (volume, points, kind == Step);
                rig.play (1024);
                rig.play (1024);
                return rig.sound;
            };
            const auto full = play ({}, 1.0f), before = play ({}, 0.8f);
            const auto x = play (kind == Neighbours ? Points { { time - 1, 0.8f }, { time, 0.2f } }
                                 : kind == SameSample ? Points { { time, 0.8f }, { time, 0.2f } } : Points { { time, 0.2f } }, 0.8f);
            const int first = firstDifference (x, before, 2048);
            CHECK (first >= time && first < time + 8); // some of it is the filter of the oversampling
            CHECK_NEAR (gainAt (x, full, (size_t) (2048 + time + 288)), 0.5, 0.04); // it glides for 12 ms
            CHECK_NEAR (gainAt (x, full, (size_t) (2048 + time + 704)), 0.2, 0.001);
        }
}

TEST_CASE ("automation: a jump does not wait for the lines of other parameters, nor they for a jump")
{
    auto play = [] (int other, const Points& others, const Points& points)
    {
        Rig rig;
        rig.play (1024, at (0, note));
        rig.send (other, others);
        rig.send (volume, points);
        rig.play (1024);
        return rig.sound;
    };
    const int inaudible = delayParam (DlyFeedback); // the delay is off
    const Points bend { { 690, 0.5f }, { 1023, 0.1f } };
    const int first = firstDifference (play (inaudible, bend, { { 689, 1.0f }, { 690, 0.2f } }), play (inaudible, bend, { { 690, 1.0f } }), 1024);
    CHECK (first >= 690 && first < 698);
    const Points line { { 687, 1.0f }, { 1023, 0.5f } };
    CHECK_LT (largestDifference (play (inaudible, { { 686, 0.1f }, { 687, 0.9f } }, line), play (inaudible, { { 1023, 0.1f } }, line)), 1.0e-3);
}

TEST_CASE ("automation: the first step of all is heard at its sample, also one to the bottom")
{
    auto play = [] (bool hasStep)
    {
        Rig rig;
        if (hasStep) rig.send (volume, { { 700, 0.0f } }, true);
        rig.play (1024, at (0, note));
        return rig.sound;
    };
    const int first = firstDifference (play (true), play (false));
    CHECK (first >= 700 && first < 708);
}

TEST_CASE ("automation: a line goes from corner to corner, also after a while and right after a jump")
{
    auto play = [] (float start, const Points& before, const Points& points)
    {
        Rig rig;
        rig.synth.setValue (volume, 100.0f * start);
        rig.play (1024, at (0, note));
        if (! before.empty()) rig.send (volume, before);
        rig.play (1024);
        if (! points.empty()) rig.send (volume, points);
        rig.play (1024);
        rig.play (1024);
        return rig.sound;
    };
    const auto full = play (1.0f, {}, {});
    // The curve has always been flat, or only since that sample. The host says nothing more until it moves
    for (const auto& before : { Points {}, Points { { 900, 0.2f } } })
    {
        const auto x = play (0.2f, before, { { 300, 0.2f }, { 700, 0.8f }, { 701, 0.3f }, { 1001, 0.6f }, { 1023, 0.6f } });
        for (const int t : { 250, 400, 500, 600, 801, 901, 1500 })
        {
            const double line = t < 701 ? std::max (0.2, 0.2 + 0.6 * (t - 300) / 400.0) : std::min (0.6, 0.3 + 0.3 * (t - 701) / 300.0);
            const double glide = t < 701 ? 0.0 : 0.5 * std::max (0.0, 1.0 - (t - 701) / 576.0);
            CHECK_NEAR (gainAt (x, full, (size_t) (2048 + t)), line + glide, 0.03);
        }
    }
}

TEST_CASE ("automation: a line that comes back right after a jump does not take the value further than it was")
{
    auto play = [] (float start, const Points& points)
    {
        Rig rig;
        rig.synth.setValue (volume, 100.0f * start);
        rig.play (1024, at (0, note));
        if (! points.empty()) rig.send (volume, points);
        rig.play (1024);
        rig.play (1024);
        return rig.sound;
    };
    const auto full = play (1.0f, {});
    for (const auto& [other, isUp] : { std::pair (0.2f, false), std::pair (0.9f, true) })
        for (const int back : { 100, 250, 400 })
        {
            const auto x = play (0.6f, { { 199, 0.6f }, { 200, other }, { 200 + back, 0.6f }, { 1023, 0.6f } });
            double least = 1.0, most = 0.0;
            for (size_t t = 1024 + 200; t < 2048 + 512; t += 32)
            {
                least = std::min (least, gainAt (x, full, t));
                most = std::max (most, gainAt (x, full, t));
            }
            CHECK (isUp ? least > 0.595 : most < 0.605);
        }
}

TEST_CASE ("automation: a flat part of a curve tells whether the points are its samples or the corners of its lines")
{
    auto areSamples = [] (int time, float position)
    {
        HostAutomation automation;
        automation.prepare (576);
        for (const int t : { time, 448 }) automation.add (volume, t, 0.5f, false);
        automation.makeMoves (512);
        automation.add (volume, 0, position, false);
        automation.add (volume, 64, 0.55f, false);
        automation.makeMoves (512);
        const auto& last = automation.getMoves().back();
        CHECK (last.start == 64 ? last.end == 128 : last.start == 0 && last.end == 65);
        return last.start == 64;
    };
    CHECK (areSamples (384, 0.5f)); // at equal distances
    CHECK (! areSamples (400, 0.5f));
    CHECK (areSamples (400, 0.51f)); // a line that is not flat would have had a point at the end of the block
}

TEST_CASE ("automation: a song starts where its automation is, not where that was at the end")
{
    for (const bool isReset : { true, false })
        for (const int param : { volume, filterParam (0, FltCutoff), mixerParam (MixMain) })
            for (const auto& points : { Points { { 511, 0.5f } }, Points { { 0, 0.5f }, { 511, 0.9f } } }) // some hosts give the first sample as well
            {
                if (! isReset && param != volume) continue; // these take their time, as in version 1.0
                auto play = [&] (float end)
                {
                    Rig rig;
                    rig.synth.setValue (filterParam (0, FltType), (float) FilterType::LowPass);
                    rig.send (param, { { 400, end } });
                    rig.play (512, at (0, note));
                    if (isReset) rig.synth.reset();
                    else         rig.synth.prepareToPlay (48000.0, 512);
                    if (param == volume) rig.play (0); // there are hosts that begin with such a block
                    rig.send (param, points);
                    rig.play (512, at (0, note));
                    rig.play (512);
                    return rig.sound;
                };
                const auto same = play (0.5f);
                CHECK_GT (rms (same, 512), 0.001);
                CHECK_LT (largestDifference (play (1.0f), same, 512), 1.0e-6);
            }
    auto start = [] (float end)
    {
        Rig rig;
        rig.synth.reset();
        rig.send (mixerParam (MixMain), { { 0, 0.5f }, { 511, end } });
        rig.play (512, at (0, note));
        return rig.sound;
    };
    CHECK_NEAR (gainAt (start (0.9f), start (0.5f), 40), 1.0, 0.05); // where its line starts, not where that ends
}

TEST_CASE ("automation: what jumps in silence is there when the note comes, also in the first block")
{
    for (const int blocks : { 0, 1 }) // before that one
    {
        auto play = [&] (const Points& points)
        {
            Rig rig;
            for (int k = 0; k < blocks; ++k) rig.play (1024);
            rig.send (volume, points);
            rig.play (1024, at (400, note));
            return rig.sound;
        };
        const auto same = play ({ { 0, 0.8f }, { 299, 0.8f }, { 300, 0.8f } });
        CHECK_GT (rms (same), 0.001);
        CHECK_LT (largestDifference (play ({ { 0, 0.2f }, { 299, 0.2f }, { 300, 0.8f } }), same), 1.0e-6);
        CHECK_LT (largestDifference (play ({ { 0, 0.2f }, { 300, 0.4f }, { 300, 0.8f } }), same), 1.0e-6); // the line before is not quite at its end
    }
}

TEST_CASE ("automation: points for every sample do not cut the sound into single ones")
{
    // A curve goes on from one control block to the next, whatever the others do
    HostAutomation automation;
    automation.prepare (576);
    for (int block = 0; block < 3; ++block)
    {
        for (int t = 0; t < 1000; ++t) automation.add (volume, t, (float) (1000 * block + t) / 3000.0f, block % 2 == 0);
        for (int t = 5; t < 1000; t += 7) automation.add (filterParam (0, FltCutoff), t, (float) (1000 * block + t) / 3000.0f, block % 2 == 0);
        automation.makeMoves (1000);
        const auto& moves = automation.getMoves();
        CHECK (moves.size() > 1000);
        if (block > 0) CHECK (std::all_of (moves.begin(), moves.end(), [] (const auto& m) { return m.start % kControlBlock == 0 && m.end > m.start; }));
    }

    // What changes at every sample changes once in a control block: sixteen samples after the first one it is the same wave again
    Rig rig, once;
    const int wave = oscParam (0, OscWave);
    for (auto* r : { &rig, &once }) r->play (1024, at (0, note));
    Points points;
    for (int t = 0; t < 1024; ++t) points.push_back ({ t, t % 2 == 0 ? 1.0f : 0.0f });
    rig.send (wave, points);
    once.send (wave, { points[0], points[1] });
    for (auto* r : { &rig, &once }) r->play (1024);
    CHECK (rig.sound == once.sound);
}

TEST_CASE ("automation: a controller has the last word until the parameter follows")
{
    Rig rig;
    const int cc = rig.synth.getMidiMap().getCcFor (volume);
    REQUIRE (cc >= 0);
    rig.play (1024, at (0, note));
    rig.send (volume, { { 255, 0.9f }, { 511, 0.8f }, { 1023, 0.6f } });
    rig.play (1024, at (300, juce::MidiMessage::controllerEvent (1, cc, 0)));
    CHECK_GT (peak (rig.sound, 1024, 300), 0.05);
    CHECK_LT (peak (rig.sound, 1324 + 640, 84), 1.0e-6);
    rig.send (volume, { { 400, 0.7f }, { 1023, 0.8f } });
    rig.play (1024);
    CHECK_LT (peak (rig.sound, 2048, 1024), 1.0e-6);
    rig.synth.update(); // now it does, and the automation counts again
    rig.send (volume, { { 1023, 0.9f } });
    rig.play (1024);
    CHECK_GT (peak (rig.sound, 3072 + 512, 512), 0.05);
}

TEST_CASE ("automation: in an export, a controller has it until the host moves the parameter")
{
    // An export is faster than the message thread, which here does not run at all until the end. For the parameter it is all the same
    // then whether the host moves it to where it was
    const float before = Rig().synth.getParam (volume).getValue();
    for (const auto& point : { Point { 0, 0.9f }, Point { 500, 0.9f }, Point { 0, before }, Point { 500, before } })
    {
        Rig rig (true);
        const int cc = rig.synth.getMidiMap().getCcFor (volume);
        REQUIRE (cc >= 0);
        rig.play (1024, at (0, note));
        rig.play (1024, at (300, juce::MidiMessage::controllerEvent (1, cc, 0)));
        rig.send (delayParam (DlyFeedback), { { 500, 0.1f } }, true); // this is another one
        rig.play (1024);
        CHECK_LT (peak (rig.sound, 2048, 1024), 1.0e-6);
        const auto moves = rig.synth.getMidiMap().getPendingMoves();
        rig.send (volume, { point }, true);
        for (int i = 0; i < 2; ++i) rig.play (1024);
        CHECK (point.time == 0 || peak (rig.sound, 3072, (size_t) point.time) < 1.0e-6);
        CHECK_GT (peak (rig.sound, 4096, 1024), 0.05);

        std::array<juce::RangedAudioParameter*, (size_t) kNumParams> params {};
        for (int i = 0; i < kNumParams; ++i) params[(size_t) i] = &rig.synth.getParam (i);
        rig.synth.getMidiMap().flushToParameters (moves, params); // as if it had read them just before
        CHECK_NEAR (rig.synth.getValue (volume), 100.0f * point.position, 1.0e-3f);
    }
}

TEST_CASE ("automation: a controller does not disturb the curve of another parameter")
{
    Rig rig, still;
    const int cc = rig.synth.getMidiMap().getCcFor (delayParam (DlyFeedback)); // the delay is off
    REQUIRE (cc >= 0);
    for (auto* r : { &rig, &still })
    {
        r->play (1024, at (0, note));
        r->send (volume, { { 99, 1.0f }, { 100, 0.6f }, { 1023, 0.1f } });
        juce::MidiBuffer midi;
        for (int k = 0; k < 6; ++k) // either is an event at this sample
            midi.addEvent (r == &rig ? juce::MidiMessage::controllerEvent (1, cc, 10 + k) : juce::MidiMessage::pitchWheel (1, 8192), 50 + 170 * k);
        r->play (1024, midi);
        r->play (1024);
    }
    CHECK_LT (rms (rig.sound, 2048, 1024), 0.3 * rms (rig.sound, 0, 1024));
    CHECK (rig.sound == still.sound);
}

TEST_CASE ("automation: a controller moves what the Sync switch shows at that moment")
{
    const int rate = lfoParam (0, LfoRate), division = lfoParam (0, LfoDivision), sync = lfoParam (0, LfoSync);
    struct Tremolo : Rig
    {
        Tremolo()
        {
            for (const auto& [param, value] : { std::pair { lfoParam (0, LfoSync), 0.0f }, { lfoParam (0, LfoGain), 100.0f },
                                                { lfoParam (0, LfoDest1), (float) ModDest::VolumeA }, { lfoParam (0, LfoAmount1), 100.0f } })
                synth.setValue (param, value);
            play (1024, at (0, note));
        }
    };
    const Points switchOn { { 799, 0.0f }, { 800, 1.0f } };
    const auto controller = [&] (int time) { return at (time, juce::MidiMessage::controllerEvent (1, Rig().synth.getMidiMap().getCcFor (rate), 127)); };

    // At the same sample the automation comes first: this one moves the division
    Tremolo rig, expected;
    const float before = rig.synth.getValue (rate);
    for (auto* r : { &rig, &expected }) r->send (sync, switchOn);
    expected.send (division, { { 800, 1.0f } });
    rig.play (1024, controller (800));
    expected.play (1024);
    for (auto* r : { &rig, &expected }) r->play (1024);
    CHECK (rig.sound == expected.sound);
    rig.synth.update();
    CHECK_NEAR (rig.synth.getValue (rate), before, 0.0f);
    CHECK_NEAR (rig.synth.getValue (division), paramInfo (division).max, 1.0e-3f);

    // One from the block before, which has not reached the parameter yet, moves the rate until the switch is on
    Tremolo switched, free;
    for (auto* r : { &switched, &free }) r->play (1024, controller (1000));
    switched.send (sync, switchOn);
    for (auto* r : { &switched, &free }) r->play (1024);
    const int first = firstDifference (switched.sound, free.sound, 2048);
    CHECK (first >= 800 && first < 816);
}

TEST_CASE ("automation: in an export, a controller has moved one half of a pair, and the other one is free")
{
    const int rate = lfoParam (0, LfoRate), division = lfoParam (0, LfoDivision), sync = lfoParam (0, LfoSync);
    for (const int blocksSinceProgram : { -1, 0, 1 }) // -1 = there is none
        for (const int moved : { rate, division })
        {
            Rig rig (true);
            rig.synth.setValue (sync, moved == rate ? 0.0f : 1.0f);
            auto midi = at (100, juce::MidiMessage::controllerEvent (1, rig.synth.getMidiMap().getCcFor (rate), 127));
            if (blocksSinceProgram >= 0)
            {
                CHECK (rig.synth.getPresets().saveUserPreset ("This", "Bass", {}, {}, "Automation", true).wasOk());
                const auto change = juce::MidiMessage::programChange (1, rig.synth.getPresets().getCurrentProgram());
                if (blocksSinceProgram > 0) rig.play (1024, at (0, change));
                else                        midi.addEvent (change, 0);
            }
            rig.play (1024, midi);
            rig.send (moved == rate ? division : rate, { { 500, 0.25f } });
            rig.play (1024);
            rig.send (sync, { { 500, moved == rate ? 1.0f : 0.0f } }); // now the other one sounds
            rig.play (1024);
            rig.synth.update();
            CHECK_NEAR (rig.synth.getParam (moved).getValue(), 1.0f, 1.0e-3f);
            CHECK_NEAR (rig.synth.getParam (moved == rate ? division : rate).getValue(), 0.25f, 0.05f); // a division is a step
        }

    // Some programs cannot be played at once and sound when they are loaded: those of a bank that nobody has read yet, and those from the
    // host's list. Which half is meant, such a program tells, also if it is loaded in the middle of the block. And some hosts send the value
    // of their automation with every block: here it is that of the other half
    enum { notRead, fromList, loadedMeanwhile, afterAnother };
    for (const int how : { notRead, fromList, loadedMeanwhile, afterAnother })
        for (const int moved : { rate, division })
            for (const bool isOtherAutomated : { false, true })
            {
                Rig saved;
                int program = 0, another = 0;
                for (const bool isIt : { true, false })
                {
                    saved.synth.setValue (sync, isIt == (moved == division) ? 1.0f : 0.0f);
                    CHECK (saved.synth.getPresets().saveUserPreset (isIt ? "This" : "Other", "Bass", {}, {}, "Automation", true).wasOk());
                    (isIt ? program : another) = saved.synth.getPresets().getCurrentProgram();
                }
                juce::MemoryBlock session;
                saved.synth.getStateInformation (session);

                Rig rig (true);
                rig.synth.setStateInformation (session.getData(), (int) session.getSize());
                const int other = moved == rate ? division : rate;
                const auto play = [&] (const juce::MidiBuffer& events = {})
                {
                    if (isOtherAutomated) rig.send (other, { { 1023, 0.25f } });
                    rig.play (1024, events);
                };
                auto midi = at (300, juce::MidiMessage::controllerEvent (1, rig.synth.getMidiMap().getCcFor (rate), 127));
                Loader loader (rig.synth);
                if (how == notRead) midi.addEvent (juce::MidiMessage::programChange (1, program), 0);
                else
                {
                    rig.synth.update();
                    if (how == afterAnother) play (at (0, juce::MidiMessage::programChange (1, another))); // this one is played at once
                    else                     play();
                    std::thread ([&] { rig.synth.setCurrentProgram (program); }).join();
                    if (how == loadedMeanwhile) rig.synth.setPlayHead (&loader);
                }
                play (midi);
                CHECK (rig.synth.getPresets().getCurrent().name == (how == loadedMeanwhile ? "This" : "Other"));
                rig.synth.setPlayHead (nullptr);
                for (int i = 0; i < 2; ++i)
                {
                    play();
                    rig.synth.update();
                    CHECK (rig.synth.getPresets().getCurrent().name == "This");
                    CHECK_NEAR (rig.synth.getParam (moved).getValue(), 1.0f, 1.0e-3f);
                }
                if (isOtherAutomated) CHECK_NEAR (rig.synth.getParam (other).getValue(), 0.25f, 0.05f);
                else                  CHECK_NEAR (rig.synth.getValue (other), saved.synth.getValue (other), 1.0e-3f);
            }
}

TEST_CASE ("automation: in an export, what a program to come will replace does not make a controller be forgotten")
{
    // The controller moves the volume right after the program change, and the host goes on with its automation until the program is loaded
    enum { notRead, fromList, afterAnother };
    for (const int how : { notRead, fromList, afterAnother })
        for (const bool isLocked : { false, true })
        {
            Rig saved;
            const HalfAndFull programs (saved.synth);
            juce::MemoryBlock session;
            saved.synth.getStateInformation (session);

            Rig rig (true);
            rig.synth.setStateInformation (session.getData(), (int) session.getSize());
            rig.synth.getPresets().setLocked ({ volume }, isLocked);
            auto midi = at (300, juce::MidiMessage::controllerEvent (1, rig.synth.getMidiMap().getCcFor (volume), 0));
            if (how == afterAnother) // that one is played at once
            {
                rig.synth.update();
                rig.play (1024, at (0, juce::MidiMessage::programChange (1, programs.full)));
            }
            if (how == notRead) midi.addEvent (juce::MidiMessage::programChange (1, programs.half), 0);
            else                std::thread ([&] { rig.synth.setCurrentProgram (programs.half); }).join();
            rig.play (1024, midi);
            rig.send (volume, { { 100, 0.8f }, { 900, 0.7f } });
            rig.play (1024);
            rig.synth.update();
            CHECK (rig.synth.getPresets().getCurrent().name == "Half");
            CHECK_NEAR (rig.synth.getValue (volume), isLocked ? 70.0f : 0.0f, 1.0e-3f); // no program replaces what is locked

            rig.play (1024, at (300, juce::MidiMessage::controllerEvent (1, rig.synth.getMidiMap().getCcFor (volume), 127)));
            rig.send (volume, { { 100, 0.6f } }); // no program is to come any more
            rig.play (1024);
            rig.synth.update();
            CHECK_NEAR (rig.synth.getValue (volume), 60.0f, 1.0e-3f);
        }

    // One that does not exist replaces nothing, neither that nor the program before it
    Rig rig (true);
    const HalfAndFull programs (rig.synth);
    rig.play (1024);
    std::thread ([&] { rig.synth.setCurrentProgram (programs.half); }).join();
    auto midi = at (100, juce::MidiMessage::controllerEvent (1, rig.synth.getMidiMap().getCcFor (volume), 0));
    midi.addEvent (juce::MidiMessage::programChange (1, 100), 200);
    rig.play (1024, midi);
    rig.synth.update();
    CHECK (rig.synth.getPresets().getCurrent().name == "Half");
    CHECK_NEAR (rig.synth.getValue (volume), 0.0f, 0.0f);
}

TEST_CASE ("automation: an export plays on until a program from the host's list is loaded")
{
    // The program change is played at once, and so is what the host and the controller move after it. Here the next program is from the
    // list. That takes the place of it all, except for what the controller moves meanwhile, which has the last word until then
    Rig full;
    full.synth.setValue (volume, 100.0f);
    full.play (1024, at (0, note));
    for (int i = 0; i < 5; ++i) full.play (1024);
    enum { withoutController, before, after };
    for (const int time : { 0, 100 })
        for (const int controller : { withoutController, before, after })
        {
            Rig rig (true);
            const HalfAndFull programs (rig.synth);
            const auto toBottom = at (200, juce::MidiMessage::controllerEvent (1, rig.synth.getMidiMap().getCcFor (volume), 0));
            const auto play = [&] (double expected, const juce::MidiBuffer& events = {})
            {
                rig.play (1024, events);
                CHECK_NEAR (gainAt (rig.sound, full.sound, rig.sound.size() - 64), expected, 0.01);
            };
            play (1.0, at (0, note));
            play (0.5, at (0, juce::MidiMessage::programChange (1, programs.half)));
            rig.send (volume, { { time, 0.6f } });
            play (controller == before ? 0.0 : 0.6, controller == before ? toBottom : juce::MidiBuffer());
            std::thread ([&] { rig.synth.setCurrentProgram (programs.full); }).join();
            play (controller == withoutController ? 0.6 : 0.0, controller == after ? toBottom : juce::MidiBuffer());
            rig.send (volume, { { time, 0.8f } });
            for (int i = 0; i < 2; ++i) play (controller == after ? 0.0 : 0.8);
            rig.synth.update();
            CHECK (rig.synth.getPresets().getCurrent().name == "Full");
            CHECK_NEAR (rig.synth.getValue (volume), controller == after ? 0.0f : 100.0f, 1.0e-3f);
        }
}

TEST_CASE ("automation: a program change in an export ends what is moving, unless that goes on for longer")
{
    // The program change comes at sample 400 of the third block, which the host can send in two, and the level is that of the sixth one
    struct Sound { std::vector<float> samples; double level; };
    auto play = [] (const Points& before, const Points& points, const Points& after = {}, bool isSplit = false, bool isLocked = false)
    {
        Rig rig (true);
        const HalfAndFull programs (rig.synth);
        rig.synth.getPresets().setLocked ({ volume }, isLocked);
        rig.play (1024, at (0, note));
        if (! before.empty()) rig.send (volume, before);
        rig.play (1024);
        const auto change = juce::MidiMessage::programChange (1, programs.half);
        if (isSplit)
        {
            rig.send (volume, { points[0] });
            rig.play (400);
            rig.send (volume, { { points[1].time - 400, points[1].position } });
            rig.play (624, at (0, change));
        }
        else
        {
            if (! points.empty()) rig.send (volume, points);
            rig.play (1024, at (400, change));
        }
        if (! after.empty()) rig.send (volume, after);
        for (int i = 0; i < 3; ++i) rig.play (1024);
        return Sound { rig.sound, rms (rig.sound, 5120, 1024) };
    };
    const double half = play ({}, {}).level;
    CHECK_GT (half, 0.01);

    // It is on its way down, and that lasts for a 60th of a second after the program change: until sample 176 of the next block
    const Points line { { 1023, 0.0f } }, pieces { { 399, 1.0f - 400.0f / 1024.0f }, { 1023, 0.0f } };
    const auto whole = play ({}, line), split = play ({}, pieces, {}, true);
    CHECK_NEAR (whole.level, half, 0.01 * half);
    CHECK_LT (largestDifference (whole.samples, split.samples), 1.0e-5);
    CHECK_NEAR (play ({}, { { 1023, 0.2f } }, { { 175, 0.0f } }).level, half, 0.01 * half);
    CHECK_LT (play ({}, { { 1023, 0.2f } }, { { 176, 0.0f } }).level, 1.0e-6);
    CHECK_LT (play ({}, { { 1023, 0.2f } }, { { 1023, -1.0e-7f } }).level, 1.0e-6); // hosts are not always exact
    CHECK_LT (play ({}, { { 599, 1.0f }, { 600, 0.0f } }).level, 1.0e-6); // nothing was moving
    CHECK_LT (play ({ { 99, 1.0f }, { 100, 0.9f } }, { { 599, 0.9f }, { 600, 0.0f } }).level, 1.0e-6); // for a long time
    CHECK_NEAR (play ({}, { { 199, 0.0f } }).level, half, 0.01 * half);   // and this is over, so the volume is that of the program
    CHECK_NEAR (play ({ { 524, 1.0f } }, { { 0, 0.0f }, { 10, 1.0f } }).level, half, 0.01 * half); // the same, though the first one was to take 500 samples
    for (const auto& points : { Points { { 99, 1.0f }, { 100, 0.0f } }, Points { { 499, 0.5f }, { 1023, 0.0f } } }) // what is locked follows it all
        CHECK_LT (play ({}, points, {}, false, true).level, 1.0e-6);
}

TEST_CASE ("automation: what was moving when the song started somewhere else does not end with a program change there")
{
    const std::function<void (MigueloProcessor&)> starts[] { [] (auto& s) { s.reset(); }, [] (auto& s) { s.prepareToPlay (48000.0, 4096); } };
    for (const auto& start : starts)
    {
        Rig rig (true);
        const HalfAndFull programs (rig.synth);
        rig.play (1024);
        rig.send (volume, { { 1023, 0.5f } });
        rig.play (1024);
        start (rig.synth);
        rig.send (volume, { { 99, 0.5f }, { 100, 0.0f } });
        rig.play (1024, at (0, juce::MidiMessage::programChange (1, programs.half)));
        rig.play (1024, at (0, note));
        rig.play (1024);
        CHECK_LT (rms (rig.sound, 3072, 2048), 1.0e-6);
    }
}

TEST_CASE ("automation: what comes together with a program change belongs to the sound before, and what comes later to the new one")
{
    // The program change comes at sample 400 of the second block, and in an export it plays at once, whenever it is loaded
    for (const auto& mode : { std::pair (true, false), std::pair (true, true), std::pair (false, true) })
        for (const bool isStep : { false, true })
        {
            const bool isExport = mode.first, isLoaded = mode.second;
            const auto play = [isExport, isLoaded, isStep] (int param, const Points& points, const Points& next = {})
            {
                Rig rig (isExport);
                const HalfAndFull programs (rig.synth);
                rig.play (1024, at (0, note));
                if (! points.empty()) rig.send (param, points, isStep);
                rig.play (1024, at (400, juce::MidiMessage::programChange (1, programs.half)));
                if (isLoaded) rig.synth.update();
                if (! next.empty()) rig.send (param, next, isStep);
                for (int i = 0; i < 3; ++i)
                {
                    rig.play (1024);
                    if (isLoaded) rig.synth.update();
                }
                return rms (rig.sound, 4096, 1024);
            };
            const double half = play (volume, {});
            CHECK_GT (half, 0.01);
            const auto jump = [isStep] (int time) { return isStep ? Points { { time, 0.0f } } : Points { { time - 1, 1.0f }, { time, 0.0f } }; };
            CHECK_NEAR (play (volume, jump (400)), half, 0.01 * half);
            CHECK_LT (play (volume, {}, jump (100)), 1.0e-6);
            for (const int time : { 0, 100 }) CHECK_GT (play (volume, {}, { { time, 1.0f } }), 1.9 * half); // as it was before the program change

            // A list, where the first one is no sound
            const int voices = oscParam (0, OscVoices);
            CHECK_LT (play (voices, {}, jump (100)), 1.0e-6);

            // The volume goes down to 0 at the new bar, where the program changes. Many hosts say so only with their next step or block
            for (const int first : { 16, 48 })
            {
                Points curve;
                for (int time = first; time < 400 + 64; time += 64) curve.push_back ({ time, juce::jmax (0.0f, 1.0f - (float) (time - 16) / 384.0f) });
                CHECK_NEAR (play (volume, curve), half, 0.01 * half);
            }
            if (! isExport) continue; // while playing, the sound before goes on until the program is loaded, and takes with it what comes until then
            CHECK_NEAR (play (volume, { { 0, 0.4f } }, { { 0, 0.0f } }), half, 0.01 * half);
            CHECK_NEAR (play (voices, jump (400)), half, 0.01 * half);
            for (const int param : { volume, voices }) CHECK_LT (play (param, jump (401)), 1.0e-6);
            CHECK_LT (play (voices, { { 100, 0.0f }, { 500, 0.0f } }), 1.0e-6); // also where the sound before was
            CHECK_GT (play (volume, { { 380, 1.0f }, { 405, 1.0f } }), 1.9 * half);
        }
}

TEST_CASE ("automation: what an export has already goes on when its program is loaded in the middle of a block, or just before it")
{
    for (const auto& point : { Point { 500, 0.0f }, Point { 500, 1.0f }, Point { 0, 1.0f } }) // it is at 1 already
        for (const bool isInBlock : { true, false })
        {
            Rig rig (true);
            const HalfAndFull programs (rig.synth);
            rig.play (1024, at (0, note));
            rig.play (1024, at (0, juce::MidiMessage::programChange (1, programs.half)));
            CHECK (rig.synth.getPresets().getCurrent().name == "Full");
            Loader loader (rig.synth);
            rig.synth.setPlayHead (&loader);
            rig.send (volume, { point });
            if (! isInBlock) rig.synth.update();
            rig.play (1024);
            rig.synth.setPlayHead (nullptr);
            CHECK (rig.synth.getPresets().getCurrent().name == "Half");
            CHECK_NEAR (rig.synth.getValue (volume), 100.0f * point.position, 1.0e-3f);
        }
}

TEST_CASE ("automation: in an export, a controller right after a program change stays, though the host still ends its curve")
{
    // The volume is moving when the program changes at sample 400 of the second block, and what comes until sample 176 of the third one
    // is the end of that
    Rig full;
    full.synth.setValue (volume, 100.0f);
    full.play (1024, at (0, note));
    for (int i = 0; i < 4; ++i) full.play (1024);
    enum { asLines, asSteps, withoutTimes };
    const auto play = [&full] (int kind, const Points& next, int nextProgramAt = -1, bool isThere = true)
    {
        Rig rig (true);
        const HalfAndFull programs (rig.synth);
        const int cc = rig.synth.getMidiMap().getCcFor (volume);
        const auto send = [&] (const Points& points)
        {
            if (kind == withoutTimes) rig.synth.getParam (volume).setValueNotifyingHost (points.back().position); // AU and LV2 hosts
            else                      rig.send (volume, points, kind == asSteps);
        };
        rig.play (1024, at (0, note));
        send ({ { 300, 0.9f } });
        auto midi = at (400, juce::MidiMessage::programChange (1, isThere ? programs.half : 100));
        midi.addEvent (juce::MidiMessage::controllerEvent (1, cc, 0), 410);
        rig.play (1024, midi);
        send (next);
        rig.play (1024, nextProgramAt < 0 ? juce::MidiBuffer() : at (nextProgramAt, juce::MidiMessage::programChange (1, programs.full)));
        for (int i = 0; i < 2; ++i) rig.play (1024);
        const double heard = gainAt (rig.sound, full.sound, rig.sound.size() - 64);
        rig.synth.update();
        CHECK_NEAR (rig.synth.getValue (volume), 100.0 * heard, 1.0);
        return heard;
    };
    for (const int kind : { asLines, asSteps, withoutTimes }) CHECK_NEAR (play (kind, { { 100, 0.8f } }), 0.0, 1.0e-6);
    for (const int kind : { asLines, asSteps }) CHECK_NEAR (play (kind, { { 100, 0.8f }, { 500, 0.7f } }), 0.7, 0.01); // longer than that
    CHECK_NEAR (play (asSteps, { { 175, 0.7f } }, 140), 0.7, 0.01); // and here the curve is over before the next program change
    for (const int kind : { asLines, asSteps, withoutTimes }) CHECK_NEAR (play (kind, { { 100, 0.7f } }, -1, false), 0.7, 0.01); // no such program
}

TEST_CASE ("automation: in an export, a controller before a program change hides neither the end of a curve nor what the host moves after it")
{
    // The controller at sample 100 is for the sound before, unless the volume is locked. The host goes on under it, and the program changes at
    // sample 1000. The jump is for that. The curve ends there, too, though its last point is at sample 1280
    Rig full;
    full.synth.setValue (volume, 100.0f);
    full.play (1024, at (0, note));
    full.play (4096);
    const Points jump { { 1299, 1.0f }, { 1300, 0.25f } };
    Points curve;
    for (int time = 0; time <= 1280; time += 64) curve.push_back ({ time, 1.0f - (float) time / 2048.0f });
    const auto play = [&full] (const Points& points, int size, bool isLocked, bool isStep, int nextProgramAt = 5000)
    {
        Rig rig (true);
        const HalfAndFull programs (rig.synth);
        rig.synth.getPresets().setLocked ({ volume }, isLocked);
        rig.play (1024, at (0, note));
        auto midi = at (100, juce::MidiMessage::controllerEvent (1, rig.synth.getMidiMap().getCcFor (volume), 0));
        midi.addEvent (juce::MidiMessage::programChange (1, programs.half), 1000);
        midi.addEvent (juce::MidiMessage::programChange (1, programs.full), nextProgramAt);
        for (int start = 0; start < 4000; start += size)
        {
            Points now;
            for (const auto& p : points)
                if (p.time >= start && p.time < start + size) now.push_back ({ p.time - start, p.position });
            if (! now.empty()) rig.send (volume, now, isStep);
            juce::MidiBuffer events;
            events.addEvents (midi, start, size, -start);
            rig.play (size, events);
        }
        const double heard = gainAt (rig.sound, full.sound, rig.sound.size() - 64);
        rig.synth.update();
        CHECK_NEAR (rig.synth.getValue (volume), 100.0 * heard, 1.0);
        return heard;
    };
    for (const bool isStep : { false, true })
    {
        for (const int size : { 2000, 1000 }) CHECK_NEAR (play (curve, size, false, isStep), 0.5, 0.01); // all in one block, or the program change in the next one
        CHECK_NEAR (play (jump, 2000, false, isStep), 0.25, 0.01);
        for (const auto& points : { jump, curve }) CHECK_NEAR (play (points, 2000, true, isStep), 0.0, 0.01);
    }
    CHECK_NEAR (play ({ { 1300, 0.5f }, { 1400, 0.25f } }, 2000, false, true, 1350), 0.25, 0.01); // it was at half already, so it was not moving there

    // A controller from some blocks before has the last word, too, as long as a program from the host's list is not loaded
    for (const bool hasTimes : { false, true })
    {
        Rig rig (true);
        const HalfAndFull programs (rig.synth);
        const auto move = [&rig, hasTimes] (float position, const juce::MidiBuffer& events = {})
        {
            if (hasTimes) rig.send (volume, { { 511, position } });
            else          rig.synth.getParam (volume).setValueNotifyingHost (position);
            rig.play (512, events);
        };
        rig.play (1024, at (0, note));
        std::thread ([&] { rig.synth.setCurrentProgram (programs.full); }).join();
        rig.play (512, at (0, juce::MidiMessage::controllerEvent (1, rig.synth.getMidiMap().getCcFor (volume), 0)));
        for (const float position : { 0.9f, 0.8f, 0.7f })
        {
            move (position);
            CHECK_NEAR (gainAt (rig.sound, full.sound, rig.sound.size() - 64), 0.0, 0.01);
        }
        move (0.6f, at (300, juce::MidiMessage::programChange (1, programs.half)));
        move (0.3f);
        rig.play (1024);
        CHECK_NEAR (gainAt (rig.sound, full.sound, rig.sound.size() - 64), 0.5, 0.01);
        rig.synth.update();
        CHECK_NEAR (rig.synth.getValue (volume), 50.0f, 1.0e-3f);
    }

    // What the host only repeats is no move, so nothing goes on after the second program
    Rig rig (true);
    const HalfAndFull programs (rig.synth);
    rig.synth.getPresets().loadProgram (programs.half);
    rig.play (1024, at (0, note));
    rig.send (volume, { { 100, 0.5f }, { 700, 0.25f } }, true);
    auto midi = at (200, juce::MidiMessage::programChange (1, programs.full));
    midi.addEvent (juce::MidiMessage::programChange (1, programs.half), 600);
    rig.play (1024, midi);
    rig.play (1024);
    CHECK_NEAR (gainAt (rig.sound, full.sound, rig.sound.size() - 64), 0.25, 0.01);
}

TEST_CASE ("automation: with one value per block, an export goes on with the second one after a program change")
{
    // AU and LV2 hosts send no times. The volume is moving when the program changes, and the next value may be the end of that,
    // however long ago the last one was
    constexpr int size = 2048;
    const auto play = [] (Rig& rig, float position, const juce::MidiBuffer& events = {})
    {
        if (position >= 0.0f) rig.synth.getParam (volume).setValueNotifyingHost (position);
        rig.play (size, events);
    };
    Rig full;
    play (full, 1.0f, at (0, note));
    for (int i = 0; i < 5; ++i) play (full, -1.0f);
    const auto position = [&] (const Rig& rig) { return gainAt (rig.sound, full.sound, rig.sound.size() - 64); }; // in the end
    for (const bool hasController : { false, true })
        for (const auto& [isTwice, next] : { std::pair { false, -1.0f }, { false, 0.25f }, { true, 0.25f } })
        {
            Rig rig (true);
            const HalfAndFull programs (rig.synth);
            const auto program = at (1000, juce::MidiMessage::programChange (1, programs.half));
            auto events = program;
            if (hasController) events.addEvent (juce::MidiMessage::controllerEvent (1, rig.synth.getMidiMap().getCcFor (volume), 127), 1500);
            const float sound = hasController && ! isTwice ? 1.0f : 0.5f;
            play (rig, 0.9f, at (0, note));
            play (rig, 0.8f, events);
            play (rig, 0.0f, isTwice ? program : juce::MidiBuffer()); // this value is not heard, so it does not look like a curve that goes on
            CHECK_NEAR (position (rig), sound, 0.01);
            play (rig, next);
            const float expected = next < 0.0f ? sound : next;
            CHECK_NEAR (position (rig), expected, 0.01);
            rig.synth.update();
            CHECK_NEAR (rig.synth.getValue (volume), 100.0f * expected, 1.0e-3f);
            play (rig, -1.0f);
            CHECK_NEAR (position (rig), expected, 0.01);
        }
}

TEST_CASE ("automation: an export that ends with a program change leaves the synth with that program")
{
    // The volume is moving, so the program is not loaded yet
    const std::function<void (MigueloProcessor&)> ends[] { [] (auto& s) { s.setNonRealtime (false); }, [] (auto& s) { s.releaseResources(); },
                                                           [] (auto& s) { s.prepareToPlay (48000.0, 4096); } };
    for (const auto& end : ends)
    {
        Rig rig (true);
        const HalfAndFull programs (rig.synth);
        rig.play (1024);
        rig.send (volume, { { 1023, 0.2f } });
        rig.play (1024, at (1000, juce::MidiMessage::programChange (1, programs.half)));
        rig.synth.update();
        CHECK (rig.synth.getPresets().getCurrent().name == "Full");
        end (rig.synth);
        rig.synth.update();
        CHECK (rig.synth.getPresets().getCurrent().name == "Half");
        CHECK_NEAR (rig.synth.getValue (volume), 50.0f, 1.0e-3f);
    }

    // In real time a controller has the last word again, though the program is not loaded yet
    {
        Rig rig (true);
        const HalfAndFull programs (rig.synth);
        rig.play (1024, at (0, note));
        rig.play (1024, at (1000, juce::MidiMessage::programChange (1, programs.half)));
        rig.synth.setNonRealtime (false);
        rig.play (1024, at (0, juce::MidiMessage::controllerEvent (1, rig.synth.getMidiMap().getCcFor (volume), 0)));
        rig.send (volume, { { 500, 0.8f }, { 1023, 0.7f } });
        rig.play (1024);
        CHECK_LT (peak (rig.sound, rig.sound.size() - 1024, 1024), 1.0e-6);
    }

    // What has been automated since then stays, too, also if the song starts anew before the program is loaded
    Rig rig (true);
    const HalfAndFull programs (rig.synth);
    rig.play (1024, at (0, juce::MidiMessage::programChange (1, programs.half)));
    rig.send (volume, { { 500, 0.2f } }, true);
    rig.play (1024);
    rig.synth.prepareToPlay (48000.0, 4096);
    rig.play (1024);
    rig.synth.update();
    CHECK (rig.synth.getPresets().getCurrent().name == "Half");
    CHECK_NEAR (rig.synth.getValue (volume), 20.0f, 1.0e-3f);
}

TEST_CASE ("automation: no controller and no knob holds back a program in an export, for only a curve of the host may go on")
{
    Rig rig (true);
    const HalfAndFull programs (rig.synth);
    const int cc = rig.synth.getMidiMap().getCcFor (volume);
    REQUIRE (cc >= 0);
    for (const bool wasAutomated : { false, true })
        for (int move = 0; move < 128; ++move)
        {
            rig.synth.setValue (volume, 70.0f); // before the export somebody has turned it
            rig.synth.prepareToPlay (48000.0, 4096);
            rig.play (64);
            if (wasAutomated) rig.send (volume, { { 0, 0.9f } }); // a curve that is long over
            rig.play (2048);
            rig.play (64, at (0, juce::MidiMessage::controllerEvent (1, cc, move)));
            rig.synth.update(); // the parameter follows, to all but the last bits
            rig.play (64, at (0, juce::MidiMessage::programChange (1, move % 2 == 0 ? programs.half : programs.full)));
            rig.synth.update();
            CHECK (rig.synth.getPresets().getCurrent().name == (move % 2 == 0 ? "Half" : "Full"));
        }
}

TEST_CASE ("automation: a program change in an export ends a curve, however slow or new, but not what comes after a controller")
{
    const auto play = [] (int param, const std::vector<float>& curve, float after, int controller = -1)
    {
        Rig rig (true);
        const HalfAndFull programs (rig.synth);
        rig.synth.prepareToPlay (48000.0, 4096);
        for (const float position : curve) // one value per block, as AU and LV2 hosts do it
        {
            rig.play (512);
            rig.synth.getParam (param).setValueNotifyingHost (position);
        }
        if (controller >= 0)
        {
            rig.play (2048);
            rig.play (512, at (0, juce::MidiMessage::controllerEvent (1, rig.synth.getMidiMap().getCcFor (param), controller)));
            rig.synth.update(); // the parameter is so close that it stays where it is
        }
        rig.play (512, at (400, juce::MidiMessage::programChange (1, programs.half)));
        rig.synth.getParam (param).setValueNotifyingHost (after);
        for (int i = 0; i < 4; ++i) rig.play (512);
        rig.synth.update();
        CHECK (rig.synth.getPresets().getCurrent().name == "Half");
        return rig.synth.getParam (param).getValue();
    };
    std::vector<float> slow (20);
    for (size_t i = 0; i < slow.size(); ++i) slow[i] = 0.9f + (float) i / 1048576.0f; // it would need three hours from one end to the other
    CHECK_NEAR (play (volume, slow, 0.90001f), 0.5f, 1.0e-5f);
    const int cutoff = filterParam (0, FltCutoff);
    CHECK_NEAR (play (cutoff, { 0.0f }, 0.01f), Rig().synth.getParam (cutoff).getValue(), 1.0e-5f); // the first value of all
    for (const float distance : { 0.0f, 3.0e-6f, 9.0e-5f }) CHECK_NEAR (play (volume, { 64.0f / 127.0f + distance }, 0.9f, 64), 0.9f, 1.0e-5f);
}

TEST_CASE ("automation: in an export, what a VST3 host only gives back counts for nothing")
{
    // The message thread passes on what a controller has moved. Its echo comes with one of the next blocks, when the controller is somewhere else
    const auto controller = [] (Rig& rig, int value) { return at (0, juce::MidiMessage::controllerEvent (1, rig.synth.getMidiMap().getCcFor (volume), value)); };
    const auto isSilent = [] (const Rig& rig) { return peak (rig.sound, rig.sound.size() - 256) < 1.0e-6; };
    for (const int delay : { 0, 1, 5 })
    {
        Rig rig (true);
        Echo host (rig);
        rig.play (1024, at (0, note));
        std::vector<std::pair<int, float>> onTheirWay;
        for (const int value : { 100, 50 })
        {
            rig.play (1024, controller (rig, value));
            rig.synth.update();
            REQUIRE (host.heard.size() == 1);
            onTheirWay.push_back (host.heard.front());
            host.heard.clear();
        }
        rig.play (1024, controller (rig, 0));
        for (int i = 0; i < delay; ++i) rig.play (1024);
        for (const auto& value : onTheirWay)
        {
            host.heard = { value };
            host.giveBack();
            rig.play (1024);
            CHECK (isSilent (rig));
        }
        rig.synth.update();
        CHECK_NEAR (rig.synth.getValue (volume), 0.0f, 0.0f);
        host.giveBack();
        for (int i = 0; i < 2; ++i) rig.play (1024);
        CHECK (isSilent (rig));

        rig.send (volume, { { 0, onTheirWay.back().second } }); // and this is the host's own, though it is the same value
        for (int i = 0; i < 2; ++i) rig.play (1024);
        CHECK (! isSilent (rig));
        CHECK_NEAR (rig.synth.getValue (volume), 100.0f * 50.0f / 127.0f, 1.0e-3f);
    }

    // The same with a program. In real time the parameter takes what the host gives it, as in version 1.0
    for (const bool isExport : { true, false })
    {
        Rig rig (isExport);
        const HalfAndFull programs (rig.synth);
        rig.synth.prepareToPlay (48000.0, 4096);
        rig.play (1024);
        Echo host (rig);
        for (const int program : { programs.half, programs.full })
        {
            rig.play (1024, at (0, juce::MidiMessage::programChange (1, program)));
            rig.synth.update();
        }
        CHECK (rig.synth.getPresets().getCurrent().name == "Full");
        REQUIRE (host.heard.size() == 2 && host.heard.front().first == volume);
        host.heard.pop_back();
        host.giveBack();
        rig.play (1024);
        CHECK_NEAR (rig.synth.getValue (volume), isExport ? 100.0f : 50.0f, 1.0e-3f);
    }

    // By chance the first point of a curve is what the host has just heard, and the rest of that program comes back after the next one:
    // all of it, or what an export has not heard before its block ends
    const int cutoff = filterParam (0, FltCutoff), delay = delayParam (DlyOn);
    for (const bool inTwoBlocks : { false, true })
    {
        Rig rig (true);
        int first = 0, second = 0;
        for (int* program : { &first, &second })
        {
            const bool isFirst = program == &first;
            rig.synth.setValue (volume, isFirst ? 50.0f : 100.0f);
            rig.synth.setValue (cutoff, isFirst ? 500.0f : 8000.0f);
            rig.synth.setValue (delay, isFirst ? 1.0f : 0.0f);
            for (const int other : { oscParam (1, OscVolume), oscParam (2, OscVolume), mixerParam (MixMain) }) rig.synth.setValue (other, isFirst ? 20.0f : 80.0f);
            CHECK (rig.synth.getPresets().saveUserPreset (isFirst ? "First" : "Second", "Bass", {}, {}, "Automation", true).wasOk());
            *program = rig.synth.getPresets().getCurrentProgram();
        }
        rig.synth.prepareToPlay (48000.0, 4096);
        Echo host (rig);
        rig.play (1024, at (0, juce::MidiMessage::programChange (1, first)));
        if (inTwoBlocks)
            host.onHearing = [&] (int param)
            {
                if (param != oscParam (2, OscVolume)) return;
                rig.play (1024);
                host.giveBack();
            };
        rig.synth.update();
        REQUIRE (host.heard.size() == (inTwoBlocks ? 3 : 6));
        host.move (delay, { { 300, 1.0f } });
        rig.play (1024);
        rig.play (1024, at (0, juce::MidiMessage::programChange (1, second)));
        host.giveBack();
        rig.play (1024);
        rig.synth.update();
        CHECK (rig.synth.getPresets().getCurrent().name == "Second");
        CHECK_NEAR (rig.synth.getValue (volume), 100.0f, 1.0e-3f);
        CHECK_NEAR (rig.synth.getValue (cutoff), 8000.0f, 1.0f);
        CHECK_NEAR (rig.synth.getValue (mixerParam (MixMain)), 80.0f, 1.0e-3f); // only the delay stays on: the point has used up its value
    }

    // What the host has heard before an export does not matter: nothing has happened since then. Nor does it while playing
    enum { startsAnew, goesOn, isPlaying };
    for (const int how : { startsAnew, goesOn, isPlaying })
    {
        Rig later;
        const HalfAndFull programs (later.synth);
        for (const int program : { programs.half, programs.full }) later.synth.getPresets().loadProgram (program);
        if (how == goesOn) later.play (1024);
        later.synth.setNonRealtime (how != isPlaying);
        if (how == startsAnew) later.synth.prepareToPlay (48000.0, 4096);
        later.send (volume, { { 0, 0.5f } });
        later.play (1024);
        CHECK_NEAR (later.synth.getValue (volume), 50.0f, 1.0e-3f);
    }
}

TEST_CASE ("automation: in an export, a jump to where the program has the parameter, too, is the host's own")
{
    // The host moves the volume after the program change, so it stays there when the program is loaded. Then it jumps to where that has it
    for (const bool givesBack : { true, false })
        for (const int time : { 0, 300 })
            for (const int blocksBetween : { 0, 1, 3 })
            {
                Rig rig (true);
                const HalfAndFull programs (rig.synth);
                rig.synth.prepareToPlay (48000.0, 4096);
                Echo host (rig);
                const auto play = [&] (const Points& points, const juce::MidiBuffer& events = {})
                {
                    if (givesBack) host.giveBack();
                    host.move (volume, points);
                    rig.play (1024, events);
                };
                play ({}, at (0, juce::MidiMessage::programChange (1, programs.half)));
                play ({ { 500, 0.8f } });
                rig.synth.update();
                CHECK (rig.synth.getPresets().getCurrent().name == "Half" && rig.synth.getPresets().isModified());
                CHECK_NEAR (rig.synth.getValue (volume), 80.0f, 1.0e-3f);
                CHECK (host.heard.empty()); // the host knows
                for (int i = 0; i < blocksBetween; ++i) play ({});
                play ({ { time, 0.5f } });
                rig.synth.update();
                CHECK (! rig.synth.getPresets().isModified());
                CHECK_NEAR (rig.synth.getValue (volume), 50.0f, 1.0e-3f);
            }
}

TEST_CASE ("automation: what a VST3 host gives back is told from its own points")
{
    HostEcho echo;
    const auto playBlocks = [&echo] (int number) { for (int i = 0; i < number; ++i) echo.blockIsOver(); };
    const auto wait = [&] // twice the time that a value may take
    {
        for (int i = 0; i < 2; ++i)
        {
            juce::Thread::sleep (110);
            playBlocks (3);
        }
    };
    const auto tell = [&echo] { for (int param = 0; param < 10; ++param) echo.add (param, 0.5f); }; // such as a program

    // A value comes back once, at any sample. Then the ones before it do not come any more
    const int cutoff = filterParam (0, FltCutoff);
    for (const float position : { 0.25f, 0.5f, 0.75f }) echo.add (volume, position);
    CHECK (echo.contains (volume, 100, 0.50005f)); // some hosts round
    playBlocks (1);
    CHECK (! echo.contains (cutoff, 0, 0.75f));
    CHECK (! echo.contains (volume, 0, 0.5f));
    CHECK (! echo.contains (volume, 0, 0.25f));

    // Both have curves of their own now. Of these only the first sample may be something else
    CHECK (! echo.contains (volume, 100, 0.75f));
    CHECK (echo.contains (volume, 0, 0.75f));
    CHECK (! echo.contains (volume, 0, 0.75f));

    // And it may be the curve all the same: what has been told before that is still to come
    echo.add (volume + 1, 0.5f);
    echo.add (volume, 0.25f);
    CHECK (echo.contains (volume, 0, 0.25f));
    playBlocks (1);
    CHECK (echo.contains (volume + 1, 0, 0.5f));

    // Nor do those of other parameters, for the host may keep to its own automation there. But one alone is the first point of a curve
    for (const bool isAlone : { false, true })
    {
        echo.clear();
        tell();
        for (int param = 0; param < 10; ++param)
            if (isAlone ? param == 7 : param != 3) CHECK (echo.contains (param, 100, 0.5f));
        playBlocks (1);
        CHECK (echo.contains (3, 0, 0.5f) == isAlone);
    }
    for (const int inOneBlock : { 1, 6 }) // also where they come back little by little, and one has a curve of its own
    {
        echo.clear();
        CHECK (! echo.contains (0, 5, 0.9f));
        tell();
        int number = 0;
        for (const int param : { 8, 0, 1, 2, 3, 4, 5, 6, 7, 9 })
        {
            CHECK (echo.contains (param, 0, 0.5f));
            if (++number % inOneBlock == 0) playBlocks (1);
        }
    }

    // Nothing comes after a long time. This host does not give back what it moves itself
    echo.clear();
    for (int param = 0; param < 8; ++param) CHECK (! echo.contains (param, 100, 0.25f));
    tell();
    CHECK (echo.contains (8, 0, 0.5f));
    wait();
    CHECK (! echo.contains (9, 0, 0.5f));
    tell();
    CHECK (echo.contains (8, 0, 0.5f));

    // This one gives back nothing at all, and one of its own points is there by chance
    echo.clear();
    tell();
    CHECK (echo.contains (4, 0, 0.5f));
    wait();
    tell();
    for (int param = 0; param < 10; ++param) CHECK (! echo.contains (param, 0, 0.5f));

    // A single value that does not come back says nothing about the others
    echo.clear();
    echo.add (volume, 0.5f);
    wait();
    echo.add (cutoff, 0.5f);
    CHECK (echo.contains (cutoff, 0, 0.5f));

    // And a host that gives them back gets more of them than there is room for
    echo.clear();
    for (int i = 0; i < 3000; ++i) echo.add (i % kNumParams, (float) i / 3000.0f);
    CHECK (! echo.contains (900 % kNumParams, 0, 900.0f / 3000.0f));
    CHECK (echo.contains (1000 % kNumParams, 0, 1000.0f / 3000.0f));
    wait();
    CHECK (! echo.contains (2999 % kNumParams, 0, 2999.0f / 3000.0f));
}

TEST_CASE ("automation: the amp envelopes are linked at the sample of the switch")
{
    auto play = [] (const Points& points)
    {
        Rig rig;
        rig.synth.setValue (volume, 0.0f); // only part B sounds
        rig.synth.setValue (oscParam (2, OscVoices), 1.0f);
        rig.synth.setValue (ampEnvParam (0, AmpSustain), 0.0f);
        rig.play (1024, at (0, note));
        rig.play (4096);
        if (! points.empty()) rig.send (kAmpLinkParam, points);
        rig.play (1024);
        return rig.sound;
    };
    for (const auto& points : { Points { { 499, 0.0f }, { 500, 1.0f } }, Points { { 500, 1.0f } } }) // a switch knows no lines
    {
        const int first = firstDifference (play (points), play ({}), 5120);
        CHECK (first >= 500 && first < 516);
    }
}

#if JUCE_LINUX || JUCE_BSD
TEST_CASE ("automation: the host does not get it back")
{
    struct Ears final : juce::AudioProcessorListener
    {
        void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override { ++changes; }
        void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails&) override {}
        int changes = 0;
    };
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_VST3);
    Rig rig;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    juce::Thread::sleep (550); // the timers stand still: now processBlock() tells the host what the controllers have moved
    Ears host;
    rig.synth.addListener (&host);
    Rng rng;
    for (int block = 0; block < 30; ++block)
    {
        for (int i = 0; i < kNumParams; ++i)
            if (paramInfo (i).automatable) rig.send (i, { { 100, rng.next01() }, { 101, rng.next01() }, { 511, rng.next01() } }, block % 2 == 0);
        host.changes = 0;
        rig.play (512);
        CHECK (host.changes == 0);
    }
    rig.synth.removeListener (&host);
}

TEST_CASE ("automation: what a controller has moved is no curve of the host, also when the timers stand still")
{
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_VST3);
    Rig rig (true);
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    const HalfAndFull programs (rig.synth);
    juce::Thread::sleep (550);
    rig.play (1024, at (0, note));
    rig.play (1024, at (0, juce::MidiMessage::controllerEvent (1, rig.synth.getMidiMap().getCcFor (volume), 30)));
    CHECK_NEAR (rig.synth.getValue (volume), 100.0f * 30.0f / 127.0f, 1.0e-3f);
    rig.play (1024, at (1000, juce::MidiMessage::programChange (1, programs.half)));
    rig.send (volume, { { 100, 0.9f } }); // so this is for the new sound
    for (int i = 0; i < 2; ++i) rig.play (1024);
    CHECK_NEAR (rig.synth.getValue (volume), 90.0f, 1.0e-3f);
}
#endif

TEST_CASE ("automation: nothing gets lost in a flush, a block without samples or a bypass")
{
    // Between the second block and the third one the host sets another value
    enum { WithTheNextBlock, Flush, NoSamples };
    auto play = [] (int how)
    {
        Rig rig;
        rig.play (512, at (0, note));
        rig.send (volume, { { 511, 0.8f } });
        rig.play (512);
        Points points { { 511, 0.6f } };
        if (how == WithTheNextBlock) points.insert (points.begin(), { 0, 0.1f });
        else                         rig.send (volume, { { 0, 0.1f } });
        if (how == NoSamples) rig.play (0);
        rig.send (volume, points);
        rig.play (512);
        rig.play (512);
        return rig.sound;
    };
    const auto expected = play (WithTheNextBlock);
    CHECK_LT (rms (expected, 1024 + 400, 64), 0.7 * rms (expected, 512, 64));
    CHECK (play (Flush) == expected);
    CHECK (play (NoSamples) == expected);

    Rig rig, bypassed;
    for (auto* r : { &rig, &bypassed })
    {
        r->play (512, at (0, note));
        for (int block = 0; block < 100; ++block)
        {
            r->send (volume, { { 511, 1.0f - (float) block / 200.0f } });
            juce::MidiBuffer none;
            juce::AudioBuffer<float> audio (2, 512);
            if (r == &rig) r->synth.processBlock (audio, none);
            else           r->synth.processBlockBypassed (audio, none);
        }
        r->send (volume, { { 511, 0.2f } });
        r->play (512);
    }
    CHECK_GT (rms (rig.sound, 512), 0.01);
    CHECK (rig.sound == bypassed.sound);
}

TEST_CASE ("automation: when there are too many points, a block is played as in version 1.0")
{
    Rig rig, old;
    for (auto* r : { &rig, &old })
    {
        r->play (4096, at (0, note));
        Points points;
        for (int t = 0; t < 4096; ++t) points.push_back ({ t, 1.0f - (float) t / 8192.0f });
        for (const int param : { volume, mixerParam (MixMain), oscParam (0, OscPan) })
            if (r == &rig) r->send (param, points);
            else           r->synth.getParam (param).setValueNotifyingHost (points.back().position);
        r->play (4096);
    }
    CHECK (rig.sound == old.sound);
    rig.send (volume, { { 2047, 0.5f }, { 2048, 0.0f } }); // the next one has its times again
    rig.play (4096);
    CHECK_GT (rms (rig.sound, 8192 + 1024, 1024), 0.01);
    CHECK_LT (peak (rig.sound, 8192 + 2048 + 640, 1024), 1.0e-6);
}

TEST_CASE ("automation: nonsense from the host does no harm")
{
    const float strange[] { std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(), -std::numeric_limits<float>::infinity(), -3.0f, 7.0f };
    for (const bool isExport : { false, true })
    {
        Rig rig (isExport);
        rig.play (512, at (0, note));
        Rng rng;
        for (int block = 0; block < 300; ++block)
        {
            const int n = (int) (rng.nextU32() % 600);
            for (int k = 0; k < 20; ++k)
            {
                const int param = (int) (rng.nextU32() % (uint32_t) (kNumParams + 20)) - 10, time = (int) (rng.nextU32() % 2000) - 700;
                const float position = rng.nextU32() % 4 == 0 ? strange[rng.nextU32() % 5] : rng.next01();
                rig.synth.addAutomation (param, time, position, rng.nextU32() % 2 == 0);
                if (param >= 0 && param < kNumParams) rig.synth.getParam (param).setValueNotifyingHost (position);
            }
            auto events = at (n / 2, note);
            if (block % 7 == 0) events.addEvent (juce::MidiMessage::programChange (1, block / 7), n / 2);
            if (block % 3 == 0) rig.synth.update();
            rig.play (n, events);
        }
        CHECK (allFinite (rig.sound));
    }

    // Times that go back count as the latest one, and those after the block as its last sample
    HostAutomation automation;
    automation.prepare (576);
    for (const int param : { -1, volume, kNumParams }) // the wrappers have parameters of their own
        for (const auto& p : Points { { 300, 0.9f }, { 100, 0.1f }, { 900, 0.9f } }) automation.add (param, p.time, p.position, false);
    automation.makeMoves (512);
    const auto& moves = automation.getMoves();
    REQUIRE (moves.size() == 3);
    CHECK (moves[0].start == 0 && moves[0].end == 301 && moves[1].start == 300 && moves[1].end == 301 && moves[2].start == 301 && moves[2].end == 512);
}

TEST_CASE ("automation: it starts afresh, and goes on in blocks of a single sample or none")
{
    HostAutomation automation;
    for (const int time : { 511, 0, 511 }) // one value per block, at its last sample or, as in version 1.0, at its first one
    {
        automation.prepare (576);
        for (const int samples : { 512, 1, 1, 1, 0, 512 })
        {
            automation.add (volume, std::clamp (time, 0, std::max (0, samples - 1)), 0.5f, false);
            automation.makeMoves (samples);
            CHECK (automation.getMoves().size() == (time > 0 && samples > 0 ? 1u : 0u));
        }
        automation.add (volume, time, 0.7f, false); // this block is never played
    }
}
