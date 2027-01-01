// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt

#include "support/Analysis.h"
#include "support/MiniTest.h"
#include "engine/Arpeggiator.h"

#include <chrono>
#include <set>

using namespace miguelo;

namespace
{
constexpr double kRate = 48000.0; // 120 bpm: 1/16 = 6000 samples

struct Note
{
    int64_t time;      // samples since the beginning
    double  ppq;       // song position at that sample
    ArpEvent event;
    int     step;      // currentStep() after the call that returned it

    bool operator== (const Note& o) const
    {
        return time == o.time && event.on == o.event.on && event.note == o.event.note && event.velocity == o.event.velocity;
    }
};

/** An arpeggiator with a host around it. Checks the rules every call has to obey. */
struct Rig
{
    Arpeggiator arp;
    ArpSettings s;
    Transport host;              // at the next sample
    int64_t now = 0;
    std::vector<Note> notes;
    std::set<int> sounding;
    int maxEvents = Arpeggiator::kMaxEvents;
    int sliceSize = 16;          // 0: random
    Rng slicer;
    bool legal = true;           // offsets ordered and in range, notes balanced

    Rig()
    {
        arp.prepare (kRate);
        s.on = true;
    }

    int run (int64_t samples)
    {
        int written = 0;
        while (samples > 0)
        {
            const int size = sliceSize > 0 ? sliceSize : 1 + (int) (slicer.nextU32() % 64);
            const int n = (int) std::min<int64_t> (samples, size);
            written += process (n);
            samples -= n;
        }
        return written;
    }

    int process (int n)
    {
        ArpEvent out[Arpeggiator::kMaxEvents];
        const int count = arp.process (s, host, n, out, maxEvents);
        const double perSample = host.bpm / (60.0 * kRate);
        legal = legal && count >= 0 && count <= maxEvents;
        int last = 0;
        for (int i = 0; i < count; ++i)
        {
            const auto& e = out[i];
            legal = legal && e.offset >= last && e.offset < n && e.note >= 0 && e.note <= 127
                          && (! e.on || (e.velocity > 0.0f && e.velocity <= 1.0f));
            last = e.offset;
            legal = legal && (e.on ? sounding.insert (e.note).second : sounding.erase (e.note) == 1);
            notes.push_back ({ now + e.offset, host.ppq + e.offset * perSample, e, arp.currentStep() });
        }
        now += n;
        if (host.playing) host.ppq += n * perSample;
        return count;
    }

    void press (std::initializer_list<int> keys, float velocity = 0.8f) { for (int k : keys) arp.keyDown (k, velocity); }
    void letGo (std::initializer_list<int> keys)                        { for (int k : keys) arp.keyUp (k); }

    std::vector<int> played (bool on = true) const
    {
        std::vector<int> v;
        for (const auto& n : notes) if (n.event.on == on) v.push_back (n.event.note);
        return v;
    }
    std::vector<int64_t> times (bool on = true) const
    {
        std::vector<int64_t> v;
        for (const auto& n : notes) if (n.event.on == on) v.push_back (n.time);
        return v;
    }
};

using Ints = std::vector<int>;
using Times = std::vector<int64_t>;

std::string text (const Rig& r)
{
    std::string t;
    for (const auto& n : r.notes)
        t += std::to_string (n.time) + (n.event.on ? "+" : "-") + std::to_string (n.event.note) + " ";
    return t;
}

/** What the arpeggiator plays in the first steps when all keys are pressed at once. */
Ints pattern (ArpMode mode, int octaves, int wrap, int steps, std::initializer_list<int> keys)
{
    Rig r;
    r.s.mode = mode;
    r.s.octaves = octaves;
    r.s.wrap = wrap;
    r.press (keys);
    r.run (6000 * steps);
    CHECK (r.legal);
    return r.played();
}
} // namespace

//==============================================================================
TEST_CASE ("arp: melodic patterns")
{
    using M = ArpMode;
    // Pressed in the order 64 60 67
    CHECK (pattern (M::Up,      1, 16, 7, { 64, 60, 67 }) == Ints ({ 60, 64, 67, 60, 64, 67, 60 }));
    CHECK (pattern (M::Down,    1, 16, 7, { 64, 60, 67 }) == Ints ({ 67, 64, 60, 67, 64, 60, 67 }));
    CHECK (pattern (M::UpDown,  1, 16, 9, { 64, 60, 67 }) == Ints ({ 60, 64, 67, 64, 60, 64, 67, 64, 60 }));
    CHECK (pattern (M::UpDown2, 1, 16, 9, { 64, 60, 67 }) == Ints ({ 60, 64, 67, 67, 64, 60, 60, 64, 67 }));
    CHECK (pattern (M::DownUp,  1, 16, 9, { 64, 60, 67 }) == Ints ({ 67, 64, 60, 64, 67, 64, 60, 64, 67 }));
    CHECK (pattern (M::DownUp2, 1, 16, 9, { 64, 60, 67 }) == Ints ({ 67, 64, 60, 60, 64, 67, 67, 64, 60 }));
    CHECK (pattern (M::Ordered, 1, 16, 7, { 64, 60, 67 }) == Ints ({ 64, 60, 67, 64, 60, 67, 64 }));

    CHECK (pattern (M::Up,      2, 16, 7, { 64, 60, 67 }) == Ints ({ 60, 64, 67, 72, 76, 79, 60 }));
    CHECK (pattern (M::Down,    2, 16, 7, { 64, 60, 67 }) == Ints ({ 79, 76, 72, 67, 64, 60, 79 }));
    CHECK (pattern (M::UpDown,  3, 16, 5, { 60 })         == Ints ({ 60, 72, 84, 72, 60 }));
    CHECK (pattern (M::Ordered, 2, 16, 7, { 64, 60, 67 }) == Ints ({ 64, 60, 67, 76, 72, 79, 64 }));

    // One and two notes, where turning round is special
    for (auto m : { M::Up, M::Down, M::UpDown, M::UpDown2, M::DownUp, M::DownUp2, M::Random, M::Ordered, M::StepSeq, M::StepChord })
        CHECK (pattern (m, 1, 16, 3, { 60 }) == Ints ({ 60, 60, 60 }));
    CHECK (pattern (M::UpDown,  1, 16, 5, { 60, 62 }) == Ints ({ 60, 62, 60, 62, 60 }));
    CHECK (pattern (M::DownUp2, 1, 16, 5, { 60, 62 }) == Ints ({ 62, 60, 60, 62, 62 }));

    // Wrap restarts the pattern, notes above 127 do not exist
    CHECK (pattern (M::Up,   1, 5, 11, { 60, 64, 67 }) == Ints ({ 60, 64, 67, 60, 64, 60, 64, 67, 60, 64, 60 }));
    CHECK (pattern (M::Up,   1, 1, 3, { 60, 64, 67 })  == Ints ({ 60, 60, 60 }));
    CHECK (pattern (M::Up,   1, 16, 18, { 60, 64, 67 }) == Ints ({ 60, 64, 67, 60, 64, 67, 60, 64, 67, 60, 64, 67, 60, 64, 67, 60, 60, 64 }));
    CHECK (pattern (M::Up,   1, 0, 18, { 60, 64, 67 })  == Ints ({ 60, 64, 67, 60, 64, 67, 60, 64, 67, 60, 64, 67, 60, 64, 67, 60, 64, 67 }));
    CHECK (pattern (M::Up,   4, 16, 6, { 100, 110 })   == Ints ({ 100, 110, 112, 122, 124, 100 }));
    CHECK (pattern (M::Down, 4, 16, 6, { 100, 110 })   == Ints ({ 124, 122, 112, 110, 100, 124 }));
}

TEST_CASE ("arp: Random never repeats a note and leaves none out")
{
    const auto two = pattern (ArpMode::Random, 1, 16, 200, { 60, 64 });
    const auto many = pattern (ArpMode::Random, 2, 16, 4000, { 60, 64, 67, 72 }); // 72 twice in the pattern
    int count[128] {};
    bool repeated = false;
    for (size_t i = 1; i < two.size(); ++i) repeated = repeated || two[i] == two[i - 1];
    for (size_t i = 1; i < many.size(); ++i) repeated = repeated || many[i] == many[i - 1];
    for (int n : many) ++count[n];
    CHECK (! repeated);
    CHECK (many.size() == 4000);
    INFO ("of 4000: %d %d %d %d %d %d %d", count[60], count[64], count[67], count[72], count[76], count[79], count[84]);
    for (int n : { 60, 64, 67, 76, 79, 84 }) CHECK_NEAR (count[n], 4000.0 / 7.7, 80.0);
    CHECK_GT (count[72], 800);
}

TEST_CASE ("arp: Step Seq and Step Chord")
{
    Rig r;
    r.s.wrap = 4;
    r.s.octaves = 3;
    r.s.steps[1].transpose = 7;
    r.s.steps[2].transpose = -24;
    r.s.steps[3].velocity = 0;
    r.s.mode = ArpMode::StepSeq;
    r.press ({ 48, 60 });
    r.run (6000 * 13);
    CHECK (r.played() == Ints ({ 60, 67, 36, 72, 79, 48, 84, 91, 60, 60 })); // one octave up per pass, then from the start

    // The last key counts, and when it is gone the one before
    Rig q;
    q.s.mode = ArpMode::StepSeq;
    q.press ({ 60 });
    q.run (6000);
    q.press ({ 50 });
    q.run (6000);
    q.press ({ 70 });
    q.run (6000);
    q.letGo ({ 70 });
    q.run (6000);
    CHECK (q.played() == Ints ({ 60, 50, 70, 50 }));

    Rig c;
    c.s.mode = ArpMode::StepChord;
    c.s.wrap = 2;
    c.s.octaves = 2;
    c.s.steps[1].transpose = 5;
    c.press ({ 67, 60, 120 });
    c.run (6000 * 4);
    CHECK (c.played() == Ints ({ 60, 67, 120, 65, 72, 125, 72, 79, 77, 84 })); // 132 and 137 do not exist
    CHECK (r.legal && q.legal && c.legal);
}

TEST_CASE ("arp: velocity modes")
{
    struct Expected { ArpVelocity mode; float first, second; };
    const float half = 64.0f / 127.0f;
    const Expected table[] { { ArpVelocity::Key, 0.9f, 0.5f }, { ArpVelocity::Hold, 0.5f, 0.5f }, { ArpVelocity::Step, half, 1.0f },
                             { ArpVelocity::StepKey, 0.9f * half, 0.5f }, { ArpVelocity::StepHold, 0.5f * half, 0.5f } };
    for (const auto& e : table)
    {
        Rig r;
        r.s.velocityMode = e.mode;
        r.s.steps[0].velocity = 64;
        r.s.steps[1].velocity = 127;
        r.press ({ 60 }, 0.9f);
        r.press ({ 64 }, 0.5f);
        r.run (12000);
        CHECK (r.played() == Ints ({ 60, 64 }));
        CHECK_NEAR (r.notes[0].event.velocity, e.first, 1.0e-6);
        CHECK_NEAR (r.notes[2].event.velocity, e.second, 1.0e-6);
    }
}

TEST_CASE ("arp: gate, rests, held steps and ties")
{
    Rig r;
    r.s.gate = 0.25f;
    r.s.mode = ArpMode::StepSeq;
    r.s.wrap = 8;
    r.s.steps[0].hold = true;                                    // slides into the next note
    r.s.steps[1].transpose = 3;
    r.s.steps[2].transpose = 5; r.s.steps[2].hold = true;        // tied to the same note
    r.s.steps[3].transpose = 5;
    r.s.steps[4].velocity = 0;  r.s.steps[4].hold = true;        // rest
    r.s.steps[5].hold = true;                                    // held into a rest
    r.s.steps[6].velocity = 0;
    r.s.steps[7].transpose = 1;
    r.press ({ 60 });
    r.run (48000);
    CHECK (r.legal);
    CHECK (text (r) == "0+60 6000+63 6000-60 7500-63 12000+65 19500-65 30000+60 36000-60 42000+61 43500-61 ");

    // Gate 100 %: off before on at the same sample. Gate 0: one sample
    Rig full, tiny;
    full.s.gate = 1.0f;
    tiny.s.gate = 0.0f;
    for (auto* x : { &full, &tiny }) { x->press ({ 60 }); x->run (12001); }
    CHECK (text (full) == "0+60 6000-60 6000+60 12000-60 12000+60 ");
    CHECK (text (tiny) == "0+60 1-60 6000+60 6001-60 12000+60 ");

    // Every step held: a legato line, and a chord whose common notes keep sounding
    Rig legato;
    legato.s.mode = ArpMode::StepChord;
    for (auto& st : legato.s.steps) st.hold = true;
    legato.s.steps[1].transpose = 4;
    legato.press ({ 60, 64 });
    legato.run (6001);
    CHECK (text (legato) == "0+60 0+64 6000+68 6000-60 ");

    // The gate acts at once, also in the middle of a note
    Rig moved;
    moved.s.gate = 0.9f;
    moved.press ({ 60 });
    moved.run (3200);
    moved.s.gate = 0.1f;
    moved.run (3200);
    CHECK (text (moved) == "0+60 3200-60 6000+60 ");
}

//==============================================================================
TEST_CASE ("arp: the internal clock does not drift")
{
    // 1/16 at 133 bpm and 44.1 kHz is no whole number of samples; twenty minutes of it
    Rig r;
    r.arp.prepare (44100.0);
    r.sliceSize = 64;
    r.host.bpm = 133.0;
    const double step = 0.25 * 60.0 / 133.0 * 44100.0;
    r.press ({ 60 });
    double worst = 0.0;
    int64_t steps = 0;
    for (int minute = 0; minute < 20; ++minute)
    {
        r.run (44100 * 60);
        for (int64_t t : r.times()) worst = std::max (worst, std::fabs ((double) t - std::ceil ((double) steps++ * step - 1.0e-4)));
        r.notes.clear();
    }
    INFO ("%lld steps: at most %.0f samples off", (long long) steps, worst);
    CHECK (worst == 0.0);

    // Without sync: milliseconds, whatever the tempo
    Rig ms;
    ms.s.sync = false;
    ms.s.timeMs = 12.7f;
    ms.host.bpm = 77.0;
    ms.press ({ 60 });
    ms.run (48000);
    CHECK (ms.times().size() == 79);
    for (size_t i = 0; i < 79; ++i) CHECK (ms.times()[i] == (int64_t) std::ceil ((double) i * 0.001 * 12.7f * kRate));
    CHECK (r.legal && ms.legal);
}

TEST_CASE ("arp: with the host playing, steps sit on the song's grid")
{
    // Pressed on the line, in the first half and in the second half of a grid step
    struct Start { double ppq; int64_t first, second; };
    for (const auto& st : { Start { 8.0, 0, 6000 },       Start { 8.1, 0, 3600 },    Start { 8.124, 0, 3024 },
                            Start { 8.126, 2976, 8976 }, Start { 8.2499, 3, 6003 }, Start { -0.05, 1200, 7200 } })
    {
        Rig r;
        r.host = { 120.0, st.ppq, true };
        r.press ({ 60 });
        r.run (9000);
        CHECK (r.legal && r.times().size() >= 2);
        CHECK (r.times()[0] == st.first);
        CHECK (r.times()[1] == st.second);
        CHECK (r.times (false)[0] == st.first + 3000);
    }

    // Every division, with a tempo that never rests and a position the host only knows roughly:
    // one step on every line and none in between
    constexpr double kHostError = 1.0e-4, kFastestSample = 180.0 / (60.0 * kRate); // quarter notes
    double worst = 0.0, best = 1.0;
    Rng rng;
    for (int division = kFirstStepDivision; division < kFirstStepDivision + kNumStepDivisions; ++division)
    {
        const double quarters = kTempoDivisions[division].quarterNotes;
        Rig r;
        r.s.division = division;
        r.host = { 120.0, 7.0 * quarters, true };
        r.press ({ 60 });
        for (int block = 0; block < 700; ++block)
        {
            r.host.bpm = 125.0 + 55.0 * std::sin (0.05 * block);
            r.run (300 + (int) (rng.nextU32() % 400));
            r.host.ppq += kHostError * rng.nextBipolar();
        }
        int64_t line = 7;
        for (const auto& n : r.notes)
        {
            if (! n.event.on) continue;
            const double late = n.ppq - (double) line++ * quarters;
            worst = std::max (worst, late);
            best = std::min (best, late);
        }
        CHECK (r.legal);
        CHECK ((double) line * quarters > r.host.ppq);  // no line left out
    }
    INFO ("steps start %.1e .. %.1e quarter notes after the line, one sample is up to %.1e", best, worst, kFastestSample);
    CHECK (worst < 1.01 * kFastestSample + kHostError && best > -1.0e-7);
}

TEST_CASE ("arp: song loops and jumps")
{
    // Two bars in a loop, the host cutting its blocks at the loop point (or a hair beside it)
    for (double error : { 0.0, 1.0e-10, -1.0e-10 })
    {
        Rig r;
        r.host = { 120.0, 0.0, true };
        r.press ({ 60, 64, 67 });
        for (int round = 0; round < 5; ++round)
        {
            r.run (8 * 24000);
            r.host.ppq = error;
        }
        CHECK (r.legal && r.times().size() == 5 * 32);
        for (size_t i = 0; i < r.times().size(); ++i) CHECK_NEAR (r.times()[i], 6000.0 * (double) i, 1.0);
    }
    {   // The host notices the end of the loop only with the next block
        Rig r;
        r.host = { 120.0, 0.0, true };
        r.press ({ 60 });
        for (int round = 0; round < 5; ++round)
        {
            r.run (8 * 24000 + (round == 0 ? 500 : 0));
            r.host.ppq -= 8.0;
        }
        CHECK (r.legal && r.times().size() == 5 * 32 + 1);
        for (size_t i = 0; i < r.times().size(); ++i) CHECK (r.times()[i] == 6000 * (int64_t) i);
    }

    // Jumps to anywhere: always back on the grid with the next step, never two steps in a hurry,
    // never a note much longer than its gate, never a longer hole than a step and a half
    Rng rng;
    Rig r;
    r.sliceSize = 0;
    r.host = { 120.0, 0.0, true };
    r.press ({ 60 });
    std::vector<int64_t> jumps;
    for (int i = 0; i < 2000; ++i)
    {
        r.run (1 + (int64_t) (rng.nextU32() % 20000));
        r.host.ppq = 400.0 * rng.nextBipolar();
        jumps.push_back (r.now);
    }
    CHECK (r.legal);
    const auto on = r.times(), off = r.times (false);
    int64_t shortest = 1 << 30, longest = 0, longestNote = 0;
    for (size_t i = 1; i < on.size(); ++i)
    {
        shortest = std::min (shortest, on[i] - on[i - 1]);
        longest = std::max (longest, on[i] - on[i - 1]);
        longestNote = std::max (longestNote, off[i - 1] - on[i - 1]);
    }
    INFO ("steps of 6000 samples took %d .. %d, the longest note %d", (int) shortest, (int) longest, (int) longestNote);
    CHECK (shortest >= 2690 && longest <= 9310 && longestNote <= 3001);
    size_t offGrid = 0;
    for (const auto& n : r.notes)
        if (n.event.on && std::fabs (std::remainder (n.ppq, 0.25)) > 1.01 / 24000.0)
        {
            ++offGrid; // only allowed right after a jump into the first half of a step
            CHECK (std::find (jumps.begin(), jumps.end(), n.time) != jumps.end());
        }
    INFO ("%d steps, %d of them at once after a jump", (int) on.size(), (int) offGrid);
}

TEST_CASE ("arp: starting and stopping the host, tempo and division changes")
{
    // Free start, then the host starts playing: on the grid after one step of odd length
    Rig r;
    r.press ({ 60 });
    r.run (13000);
    r.host.playing = true;
    r.host.ppq = 4.1;
    r.run (24000);
    CHECK (r.times() == Times ({ 0, 6000, 12000, 16600, 22600, 28600, 34600 }));
    // ... and stops again: carry on from there
    r.host.playing = false;
    r.run (12000);
    CHECK (r.times()[7] == 40600 && r.times()[8] == 46600);

    // The step under way keeps its length, the next one starts on the new grid
    for (bool playing : { false, true })
    {
        Rig d;
        d.host.playing = playing;
        d.s.division = 19; // 1/8
        d.press ({ 60 });
        d.run (13000);
        d.s.division = 22; // 1/16
        d.run (11000);
        d.s.division = 16; // 1/4
        d.run (50000);
        CHECK (d.times() == Times ({ 0, 12000, 24000, 48000, 72000 }));
        CHECK (d.legal);
    }
    Rig off;
    off.host = { 120.0, 0.0, true };
    off.press ({ 60 });
    off.run (6100);
    off.s.division = 16;  // from 1/16 to 1/4: the next quarter line
    off.run (24000);
    off.s.sync = false;   // and to free running
    off.s.timeMs = 100.0f;
    off.run (30000);
    off.s.sync = true;    // back to the grid
    off.s.division = 22;
    off.run (10000);
    CHECK (off.times() == Times ({ 0, 6000, 24000, 48000, 52800, 57600, 66000 }));

    // A free step that ends right on a line: no rounding error may turn it into two
    for (int line = 1; line <= 200; ++line)
    {
        Rig g;
        g.host = { 120.0, 0.25 * line, true };
        g.s.sync = false;
        g.s.timeMs = 125.0f;
        g.press ({ 60 });
        g.run (100);
        g.s.sync = true;
        g.run (6000);
        CHECK (g.times() == Times ({ 0, 6000 }));
    }

    // Tempo changes act at once, also without a playing host
    Rig t;
    t.press ({ 60 });
    t.run (3000);
    t.host.bpm = 60.0;
    t.run (20000);
    CHECK (t.times() == Times ({ 0, 9000, 21000 }));
    CHECK (r.legal && off.legal && t.legal);
}

TEST_CASE ("arp: swing")
{
    // Every second step is late by up to half a step, with the host on its grid and without one. The gate is a share of what is left
    for (bool playing : { false, true })
        for (const auto& [swing, late] : { std::pair { 0.0f, 0 }, { 0.5f, 1500 }, { 2.0f / 3.0f, 2000 }, { 1.0f, 3000 } })
        {
            Rig r;
            r.host = { 120.0, 0.0, playing };
            r.s.swing = swing;
            r.press ({ 60 });
            r.run (6 * 6000);
            CHECK (r.times() == Times ({ 0, 6000 + late, 12000, 18000 + late, 24000, 30000 + late }));
            CHECK (r.times (false) == Times ({ (6000 + late) / 2, 6000 + late + (6000 - late) / 2, 12000 + (6000 + late) / 2,
                                               18000 + late + (6000 - late) / 2, 24000 + (6000 + late) / 2, 30000 + late + (6000 - late) / 2 }));
            CHECK (r.legal);
        }

    // The song says which ones are late, whenever the first key comes: at once in the first half of a step, or else with the next line
    struct Start { double ppq; Times times; };
    for (const auto& st : { Start { 0.25, { 3000, 6000, 15000 } }, Start { 0.18, { 0, 4680, 7680 } }, Start { 0.38, { 0, 2880, 11880 } },
                            Start { 0.45, { 1200, 10200, 13200 } }, Start { -0.24, { 2760, 5760, 14760 } } })
    {
        Rig r;
        r.host = { 120.0, st.ppq, true };
        r.s.swing = 1.0f;
        r.press ({ 60 });
        r.run (16000);
        auto times = r.times();
        times.resize (3);
        CHECK (times == st.times);
    }

    // Free running starts with a long one again after silence
    Rig silent;
    silent.s.swing = 1.0f;
    silent.press ({ 60 });
    silent.run (10000);
    silent.letGo ({ 60 });
    silent.run (1000);
    silent.press ({ 60 });
    silent.run (12500);
    CHECK (silent.times() == Times ({ 0, 9000, 11000, 20000, 23000 }));

    // Turning it while the song runs moves the late steps and nothing else
    Rng rng;
    Rig turned;
    turned.sliceSize = 0;
    turned.host = { 120.0, 0.0, true };
    turned.press ({ 60 });
    for (int i = 0; i < 3000; ++i)
    {
        turned.run (1 + (int64_t) (rng.nextU32() % 3000));
        turned.s.swing = rng.next01();
    }
    const auto times = turned.times();
    CHECK (turned.legal && (int64_t) times.size() >= turned.now / 6000);
    for (size_t i = 0; i < times.size(); ++i)
    {
        const auto late = times[i] - 6000 * (int64_t) i;
        CHECK (i % 2 == 0 ? late == 0 : late >= 0 && late <= 3000);
    }
}

TEST_CASE ("arp: swing with song loops, jumps and other divisions")
{
    // Back to the grid with the next step, and its two kinds of steps never change places
    Rng rng;
    Rig r;
    r.sliceSize = 0;
    r.s.swing = 1.0f;
    r.host = { 120.0, 0.0, true };
    r.press ({ 60 });
    std::vector<int64_t> jumps;
    for (int i = 0; i < 2000; ++i)
    {
        r.run (1 + (int64_t) (rng.nextU32() % 20000));
        r.host.ppq = 400.0 * rng.nextBipolar();
        jumps.push_back (r.now);
    }
    CHECK (r.legal);
    const auto on = r.times();
    int64_t shortest = 1 << 30, longest = 0;
    for (size_t i = 1; i < on.size(); ++i)
    {
        shortest = std::min (shortest, on[i] - on[i - 1]);
        longest = std::max (longest, on[i] - on[i - 1]);
    }
    INFO ("steps of 9000 and 3000 samples took %d .. %d", (int) shortest, (int) longest);
    CHECK (shortest >= 1340 && longest <= 14000);
    for (const auto& n : r.notes)
        if (n.event.on)
        {
            const double inPair = n.ppq - 0.5 * std::floor (n.ppq / 0.5 + 1.0e-6);
            if (std::min (std::fabs (inPair), std::fabs (inPair - 0.375)) > 1.01 / 24000.0)
                CHECK (std::find (jumps.begin(), jumps.end(), n.time) != jumps.end());
        }

    // From sixteenths to eighths and back: lines that both have in common stay where they are
    Rig d;
    d.host = { 120.0, 0.0, true };
    d.s.swing = 1.0f;
    d.press ({ 60 });
    d.run (10000);
    d.s.division = 19; // 1/8
    d.run (62000);
    d.s.division = 22; // 1/16
    d.run (30000);
    CHECK (d.times() == Times ({ 0, 9000, 18000, 24000, 42000, 48000, 66000, 72000, 81000, 84000, 93000, 96000 }));
    CHECK (d.legal);

    // Whenever the division changes, the step under way keeps its length and the next one is on the new grid
    auto place = [] (double line, double step) { return (line + (std::fmod (line, 2.0) < 1.0 ? 0.0 : 0.5)) * step; };
    int cut = 0, astray = 0, steps = 0;
    for (const auto& [from, to] : { std::pair (22, 25), std::pair (22, 19), std::pair (22, 24), std::pair (25, 22), std::pair (19, 22), std::pair (24, 22) })
        for (int change = 24000; change < 48000; change += 370)
        {
            Rig c;
            c.host = { 120.0, 0.0, true };
            c.s.swing = 1.0f;
            c.s.division = from;
            c.press ({ 60 });
            c.run (change);
            c.s.division = to;
            c.run (48000);
            const double before = 24000.0 * kTempoDivisions[from].quarterNotes, after = 24000.0 * kTempoDivisions[to].quarterNotes;
            double last = 0.0;
            for (const auto time : c.times())
            {
                if (time < change) { last = (double) time; continue; }
                double line = 0.0;
                while (place (line, before) < last + 1.5) ++line; // where the step before was going to end
                if (steps++ > 0 && last < change && (double) time < place (line, before) - 1.0) ++cut;
                for (line = 0.0; place (line, after) < (double) time - 1.0;) ++line;
                if (place (line, after) > (double) time + 1.0) ++astray;
                last = 1.0e9;
            }
        }
    INFO ("%d steps after a change of division: %d cut a step short, %d are beside the grid", steps, cut, astray);
    CHECK (steps > 2000 && cut == 0 && astray == 0);
}

//==============================================================================
TEST_CASE ("arp: keys, pedal and switching off")
{
    // Letting go ends the note at once, the next key starts at step 1
    Rig r;
    r.press ({ 60, 64 });
    r.run (6100);
    CHECK (r.arp.currentStep() == 1);
    r.letGo ({ 60, 64 });
    CHECK (! r.arp.hasKeys());
    r.run (1000);
    CHECK (r.arp.currentStep() == -1);
    r.press ({ 50, 53 });
    r.run (100);
    CHECK (r.arp.currentStep() == 0);
    CHECK (text (r) == "0+60 3000-60 6000+64 6100-64 7100+50 ");

    // A new chord without a gap starts from step 1 as well; a key that overlaps does not
    r.letGo ({ 50, 53 });
    r.press ({ 40, 43 });
    r.run (6000);
    r.press ({ 45 });
    r.letGo ({ 40, 43 });
    r.run (6000);
    CHECK (text (r) == "0+60 3000-60 6000+64 6100-64 7100+50 7200-50 7200+40 10200-40 13200+45 16200-45 ");

    // Pedal: released keys stay until it comes up, a key pressed again moves to the end of the order
    Rig p;
    p.s.mode = ArpMode::Ordered;
    p.press ({ 60, 62, 64 });
    p.arp.setSustain (true);
    p.letGo ({ 60, 62, 64 });
    p.run (12000);
    p.press ({ 60 }, 0.3f);
    p.run (18000);
    CHECK (p.played() == Ints ({ 60, 62, 60, 62, 64 })); // now 62 64 60
    CHECK_NEAR (p.notes[4].event.velocity, 0.3, 1.0e-6);
    p.arp.setSustain (false);
    p.run (6000);
    CHECK (p.played().back() == 60 && p.arp.hasKeys());
    p.arp.setSustain (true);
    p.letGo ({ 60 });
    p.arp.allKeysUp();   // forgets the held ones too
    CHECK (! p.arp.hasKeys());
    p.run (100);
    CHECK (p.sounding.empty());

    // Off: note-off at once, keys are still tracked, and on again from step 1
    Rig o;
    o.press ({ 60, 64 });
    o.run (7000);
    o.s.on = false;
    o.run (5000);
    CHECK (o.sounding.empty() && o.arp.currentStep() == -1 && o.arp.hasKeys());
    o.press ({ 59 });
    o.s.on = true;
    o.run (100);
    CHECK (text (o) == "0+60 3000-60 6000+64 7000-64 12000+59 ");

    // Nonsense
    Rig x;
    x.letGo ({ 1, 2, 3 });
    x.press ({ -1, 128, 60, 60, 60 });
    x.letGo ({ 61 });
    x.run (100);
    x.letGo ({ 60, 60 });
    x.run (100);
    CHECK (text (x) == "0+60 100-60 ");
    CHECK (r.legal && p.legal && o.legal && x.legal);

    // reset() forgets everything without a word
    o.arp.reset();
    o.sounding.clear();
    o.notes.clear();
    o.run (10000);
    CHECK (o.notes.empty() && ! o.arp.hasKeys());
}

TEST_CASE ("arp: the current step is reported for the display and as a modulation source")
{
    Rig r;
    CHECK (r.arp.currentStep() == -1 && r.arp.currentStepVelocity() == 1.0f && ! r.arp.currentStepHold());
    r.s.wrap = 3;
    r.s.steps[0].velocity = 32;
    r.s.steps[0].hold = true;
    r.s.steps[1].velocity = 0;
    r.host = { 120.0, 0.2, true }; // 1200 samples before the line
    r.press ({ 60 });
    r.run (1000);
    CHECK (r.arp.currentStep() == -1 && r.arp.currentStepVelocity() == 1.0f && ! r.arp.currentStepHold());
    r.run (1000);
    CHECK (r.arp.currentStep() == 0 && r.arp.currentStepHold());
    CHECK_NEAR (r.arp.currentStepVelocity(), 32.0 / 127.0, 1.0e-6);
    r.s.steps[0] = {}; // from the next time on
    r.run (100);
    CHECK_NEAR (r.arp.currentStepVelocity(), 32.0 / 127.0, 1.0e-6);
    r.run (6000);
    CHECK (r.arp.currentStep() == 1 && r.arp.currentStepVelocity() == 0.0f && ! r.arp.currentStepHold());
    r.run (6000);
    CHECK (r.arp.currentStep() == 2);
    r.run (6000);
    CHECK (r.arp.currentStep() == 0 && ! r.arp.currentStepHold());
    r.arp.allKeysUp();
    r.run (1);
    CHECK (r.arp.currentStep() == -1 && r.arp.currentStepVelocity() == 1.0f);

    // Switched off, it goes on without a sound if someone needs it. The first step does not wait for the
    // song, the next one does
    r.notes.clear();
    r.s.on = false;
    r.s.modulates = true;
    r.host = { 120.0, 0.2, true };
    r.s.steps[0].velocity = 32;
    r.press ({ 60 });
    r.run (16);
    CHECK (r.arp.currentStep() == 0);
    CHECK_NEAR (r.arp.currentStepVelocity(), 32.0 / 127.0, 1.0e-6);
    r.run (1200 + 6000 - 16);
    CHECK (r.arp.currentStep() == 0);
    r.run (100);
    CHECK (r.arp.currentStep() == 1 && r.arp.currentStepVelocity() == 0.0f);
    CHECK (r.notes.empty());
    r.s.on = true; // from the start again
    r.run (3001);
    CHECK (text (r) == "27401+60 30401-60 ");
    r.s.on = false;
    r.run (100);
    CHECK (r.arp.currentStep() == 0 && r.sounding.empty() && r.legal);
}

//==============================================================================
namespace
{
ArpSettings randomSettings (Rng& rng)
{
    auto pick = [&rng] (int n) { return (int) (rng.nextU32() % (uint32_t) n); };
    ArpSettings s;
    s.on = pick (12) != 0;
    s.modulates = pick (2) != 0;
    s.mode = (ArpMode) pick ((int) ArpMode::Count);
    s.sync = pick (3) != 0;
    s.division = 16 + pick (kNumTempoDivisions - 16);
    s.timeMs = 10.0f + 200.0f * (rng.next01() * rng.next01());
    s.gate = pick (5) == 0 ? (float) pick (2) : rng.next01();
    s.swing = pick (3) == 0 ? 0.0f : rng.next01();
    s.octaves = 1 + pick (4);
    s.wrap = pick (17);
    s.velocityMode = (ArpVelocity) pick ((int) ArpVelocity::Count);
    for (auto& st : s.steps) st = { pick (4) == 0 ? 0 : 1 + pick (127), pick (49) - 24, pick (3) == 0 };
    return s;
}

/** Random keys, settings and transport for a while. The same seed gives the same input however the time is sliced. */
void improvise (Rig& r, uint32_t seed, int rounds)
{
    Rng rng;
    rng.seed (seed);
    auto pick = [&rng] (int n) { return (int) (rng.nextU32() % (uint32_t) n); };
    for (int i = 0; i < rounds; ++i)
    {
        for (int k = pick (4); k > 0; --k)
        {
            const int key = pick (6) == 0 ? pick (128) : 48 + pick (24);
            if (pick (2) == 0) r.arp.keyDown (key, 0.01f + 0.99f * rng.next01());
            else               r.arp.keyUp (key);
        }
        switch (pick (24))
        {
            case 0: r.arp.setSustain (true); break;
            case 1: r.arp.setSustain (false); break;
            case 2: r.arp.allKeysUp(); break;
            case 3: for (int k = 0; k < 128; ++k) r.arp.keyDown (k, 1.0f); break;
            case 4: case 5: case 6: r.s = randomSettings (rng); break;
            case 7: r.s.gate = rng.next01(); break;
            case 8: r.host.bpm = 40.0 + 200.0 * rng.next01(); break;
            case 9: r.host.playing = ! r.host.playing; break;
            case 10: r.host.ppq = 100.0 * rng.nextBipolar(); break;
            case 11: r.host.ppq = std::floor (r.host.ppq); break;
            case 12: r.s.swing = pick (3) == 0 ? 0.0f : rng.next01(); break;
            default: break;
        }
        r.run (1 + (int) (4000.0f * (rng.next01() * rng.next01())));
    }
}
} // namespace

TEST_CASE ("arp: the same events however the time is sliced")
{
    size_t compared = 0;
    for (uint32_t seed = 1; seed <= 10; ++seed)
    {
        std::vector<Note> reference;
        for (int slice : { 16, 1, 64, 0 })
        {
            Rig r;
            r.sliceSize = slice;
            r.slicer.seed (seed);
            improvise (r, seed, 300);
            CHECK (r.legal);
            if (slice == 16) { reference = r.notes; compared += r.notes.size(); }
            else             CHECK (r.notes == reference);
        }
    }
    INFO ("%d events in 4 slicings", (int) compared);
    CHECK (compared > 3000);
}

TEST_CASE ("arp: balanced, ordered and bounded whatever happens")
{
    int most = 0;
    for (uint32_t seed = 100; seed < 130; ++seed)
    {
        Rig r;
        r.sliceSize = 0;
        r.slicer.seed (seed);
        r.maxEvents = seed % 3 == 0 ? 5 : Arpeggiator::kMaxEvents; // a buffer that is too small loses notes, not note-offs
        improvise (r, seed, 400);
        CHECK (r.legal);

        r.arp.allKeysUp();
        for (int i = 0; i < 64; ++i) most = std::max (most, r.process (64));
        CHECK (r.sounding.empty());
        CHECK (r.played().size() == r.played (false).size());
    }

    // 128 keys held in chords: every step fits
    Rig big;
    big.s.mode = ArpMode::StepChord;
    big.s.gate = 1.0f;
    for (int k = 0; k < 128; ++k) big.arp.keyDown (k, 1.0f);
    big.run (6000 * 4);
    CHECK (big.legal && big.played().size() == 4 * 128 && big.played (false).size() == 3 * 128);

    // Tempos and positions no host should send
    for (double bpm : { 0.0, -5.0, 1.0e-300, 1.0e6, 1.0e300, std::nan ("") })
        for (double ppq : { 0.0, -1.0e6, 1.0e300, std::nan ("") })
            for (int division : { -5, 0, 28, 1000 })
            {
                Rig r;
                r.s.division = division;
                r.s.timeMs = 0.0f;
                r.s.sync = division != 1000;
                r.press ({ 60, 64 });
                for (int i = 0; i < 100; ++i)
                {
                    r.host = { bpm, ppq, i % 20 > 3 };
                    r.process (64);
                }
                CHECK (r.legal);
                CHECK (r.notes.size() <= 2 * 6400 / 28); // no step is shorter than 45 % of 64 samples
                r.arp.allKeysUp();
                r.process (1);
                CHECK (r.sounding.empty());
            }
}

TEST_CASE ("arp: speed")
{
    Rig r;
    r.host.playing = true;
    r.press ({ 48, 52, 55, 60, 64, 67, 72 });
    r.s.octaves = 4;
    ArpEvent out[Arpeggiator::kMaxEvents];
    const int calls = 400000;
    int events = 0;
    const auto t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < calls; ++i)
    {
        events += r.arp.process (r.s, r.host, 16, out, Arpeggiator::kMaxEvents);
        r.host.ppq += 16.0 * 120.0 / (60.0 * kRate);
    }
    const double ns = std::chrono::duration<double, std::nano> (std::chrono::steady_clock::now() - t0).count() / calls;
    INFO ("%.0f ns per control block = %.3f %% of a core", ns, ns * kRate / 16.0 * 1.0e-7);
    CHECK (events > 2000);
}
