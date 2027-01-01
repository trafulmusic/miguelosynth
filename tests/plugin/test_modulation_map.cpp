// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt
// The modulation as the window shows it: how far it goes, which controls it moves, and where connections are made.
#include "engine/Engine.h"
#include "plugin/Modulation.h"
#include "plugin/PresetLibrary.h"
#include "support/Analysis.h"
#include "support/MiniTest.h"

#include <chrono>
#include <memory>

using namespace miguelo;

namespace
{
constexpr double kRate = 48000.0;
constexpr int kStep = 64; // the engine says this often what its modulation is
constexpr int kNumDests = (int) ModDest::Count, kNumSources = (int) ModSource::Count;

using Ranges = std::array<ModRange, (size_t) kNumDests>;
using Changes = std::vector<std::pair<int, float>>;

ParamValues init()
{
    ParamValues v;
    getDefaultValues (v.data());
    return v;
}

PatchSettings decode (const ParamValues& v)
{
    PatchSettings s;
    s.decode (v.data());
    return s;
}

void set (ParamValues& v, const Changes& changes)
{
    for (const auto& [param, value] : changes) v[(size_t) param] = value;
}

/** The two connections of an LFO, a modulation envelope or a row of the matrix, from the parameter of the first destination on. */
void connect (ParamValues& v, int dest1Param, ModDest dest1, float amount1, ModDest dest2 = ModDest::None, float amount2 = 0.0f)
{
    set (v, { { dest1Param, (float) dest1 }, { dest1Param + 1, amount1 }, { dest1Param + 2, (float) dest2 }, { dest1Param + 3, amount2 } });
}
void setRow (ParamValues& v, int row, ModSource source, ModDest dest1, float amount1, ModDest dest2 = ModDest::None, float amount2 = 0.0f)
{
    v[(size_t) miscParam (row, MiscSource)] = (float) source;
    connect (v, miscParam (row, MiscDest1), dest1, amount1, dest2, amount2);
}

/** What each source adds to each destination while it is at 1: all that the engine makes of the connections. */
using Sums = std::array<std::array<float, (size_t) kNumSources>, (size_t) kNumDests>;

Sums sumsOf (const ParamValues& v)
{
    Sums sums {};
    const auto s = decode (v);
    for (int i = 0; i < s.numRoutes; ++i)
    {
        const auto& r = s.routes[(size_t) i];
        sums[(size_t) r.dest][(size_t) r.source] += r.amount;
    }
    return sums;
}

/** Everything at random that modulates or that the modulation comes from: envelopes, LFOs, matrix, arpeggiator and glide. */
ParamValues randomPatch (Rng& rng)
{
    auto v = init();
    auto randomise = [&] (int i) { v[(size_t) i] = normalisedToValue (paramInfo (i), rng.next01()); };
    for (int i = kAmpBase; i < kDistBase; ++i) randomise (i);
    for (const int i : { GloMonoLegato, GloPortaTime, GloPortaMode }) randomise (globalParam (i));
    return v;
}

/** One end or the other half of the time, and anywhere in between for the rest. */
float anywhere (Rng& rng) { return std::clamp (2.0f * rng.next01() - 0.5f, 0.0f, 1.0f); }

/** Plays a patch, moving all that a player can move. Returns the least and the most that the engine added to each destination while
    notes sounded. What was over after one block does not count: an LFO takes its gain from the block before, and until then a source
    that jumps can do both of two things that cancel out. */
Ranges play (ParamValues v, Rng& rng, double seconds)
{
    // Little to compute, and the same modulation: one voice per oscillator, no effects
    for (int o = 0; o < kNumOscillators; ++o) v[(size_t) oscParam (o, OscVoices)] = std::min (1.0f, v[(size_t) oscParam (o, OscVoices)]);
    for (const int on : { distParam (DistOn), phaserParam (PhsOn), chorusParam (ChoOn), eqParam (EqOn), reverbParam (RevOn), delayParam (DlyOn), compParam (CmpOn) })
        v[(size_t) on] = 0.0f;
    v[(size_t) globalParam (GloQuality)] = (float) Quality::Eco;
    v[(size_t) globalParam (GloPolyphony)] = 4.0f;

    const auto e = std::make_unique<Engine>();
    e->prepare (kRate, kStep);
    e->setParams (v.data());
    Ranges seen {};
    std::array<float, (size_t) kNumDests> before {};
    std::array<int, 3> keys { 60, 60, 60 };
    float l[kStep], r[kStep];
    for (int i = 0; i < (int) (seconds * kRate) / kStep; ++i)
    {
        if (i % 60 == 0) // 80 ms
        {
            auto& key = keys[(size_t) (i / 60) % keys.size()];
            e->noteOff (key);
            key = (int) std::lround (127.0f * anywhere (rng));
            e->noteOn (key, std::max (0.01f, anywhere (rng)));
        }
        if (i % 20 == 0)  e->modWheel (anywhere (rng));
        if (i % 20 == 5)  e->pitchBend (2.0f * anywhere (rng) - 1.0f);
        if (i % 20 == 10) e->aftertouch (anywhere (rng));
        if (i % 20 == 15) e->expression (anywhere (rng));
        e->process (l, r, kStep);
        if (e->telemetry().activeNotes.load() == 0) continue; // the last note's values stay
        for (size_t d = 0; d < seen.size(); ++d)
        {
            const float now = e->telemetry().modulation[d].load(), last = std::exchange (before[d], now);
            seen[d] = { std::min (seen[d].low, std::max (last, now)), std::max (seen[d].high, std::min (last, now)) };
        }
    }
    return seen;
}

/** What the destinations get while all sources jump about their whole range: the LFOs from block to block, and the others from one
    place to the next, where they stay until the gain of the LFOs has followed. */
Ranges letAllJump (const PatchSettings& s, Rng& rng)
{
    ModSources sources {};
    ModFrame mods;
    Ranges seen {};
    std::array<float, 2> waves {};
    auto jump = [&rng] (float& now, float low, float high) { if (rng.next01() < 0.25f) now = low + (high - low) * anywhere (rng); };
    for (int i = 0; i < 12000; ++i)
    {
        const bool jumps = i % 3 == 0, hasFollowed = i % 3 == 2; // it takes two blocks if an LFO moves the gain of the other one
        for (int m = 1; m < kNumSources; ++m)
        {
            auto& now = sources[(size_t) m];
            if (m == (int) ModSource::Lfo1 || m == (int) ModSource::Lfo2)
            {
                const auto l = (size_t) (m - (int) ModSource::Lfo1);
                jump (waves[l], -1.0f, 1.0f);
                now = s.lfo[l].output (waves[l], mods[l == 0 ? ModDest::Lfo1Gain : ModDest::Lfo2Gain]); // by the modulation of the block before, as in a voice
            }
            else if (! jumps) continue;
            else if (m == (int) ModSource::PitchBend || m == (int) ModSource::NoteRandom) jump (now, -1.0f, 1.0f);
            else if (m == (int) ModSource::KeyTrack) jump (now, -9.0f / 120.0f, 118.0f / 120.0f);
            else jump (now, 0.0f, 1.0f);
        }
        mods.evaluate (s, sources);
        if (! hasFollowed) continue;
        for (size_t d = 0; d < seen.size(); ++d) seen[d] = { std::min (seen[d].low, mods.v[d]), std::max (seen[d].high, mods.v[d]) };
    }
    return seen;
}

/** How far anything seen went outside of its range, as a share of the range, and which share of every range was seen. */
struct Comparison
{
    void add (const Ranges& ranges, const Ranges& seen)
    {
        for (size_t d = 0; d < ranges.size(); ++d)
        {
            const float width = ranges[d].high - ranges[d].low;
            outside = std::max (outside, std::max (seen[d].high - ranges[d].high, ranges[d].low - seen[d].low) / (width + 1.0e-3f));
            if (width > 1.0e-3f) shares.push_back ((seen[d].high - seen[d].low) / width);
        }
    }
    float shareAt (double quantile)
    {
        std::sort (shares.begin(), shares.end());
        return shares[(size_t) (quantile * (double) (shares.size() - 1))];
    }

    float outside = 0.0f;
    std::vector<float> shares;
};
} // namespace

//==============================================================================
TEST_CASE ("modulation map: ranges that are easy to work out")
{
    ParamValues v = init();
    auto check = [&v] (ModDest dest, double low, double high)
    {
        const auto range = modulationRanges (decode (v))[(size_t) dest];
        CHECK_NEAR (range.low, low, 1.0e-4);
        CHECK_NEAR (range.high, high, 1.0e-4);
    };
    for (int d = 0; d < kNumDests; ++d) check ((ModDest) d, 0.0, 0.0);

    setRow (v, 0, ModSource::Velocity, ModDest::VolumeAB, -50.0f, ModDest::PanA, 50.0f);
    setRow (v, 1, ModSource::PitchBend, ModDest::PanA, 10.0f);
    setRow (v, 2, ModSource::KeyTrack, ModDest::CutoffA, 100.0f);
    check (ModDest::VolumeA, -0.5, 0.0);
    check (ModDest::VolumeB, -0.5, 0.0);
    check (ModDest::VolumeAB, 0.0, 0.0);
    check (ModDest::PanA, -0.2, 1.2);
    check (ModDest::CutoffA, -9.0, 118.0); // the cutoff follows the 128 keys exactly
    setRow (v, 3, ModSource::Velocity, ModDest::VolumeA, 50.0f); // the same source again, against the first one
    check (ModDest::VolumeA, 0.0, 0.0);
    check (ModDest::VolumeB, -0.5, 0.0);

    v = init();
    connect (v, lfoParam (1, LfoDest1), ModDest::WidthAB, 50.0f);
    check (ModDest::WidthA, -0.5, 0.5);
    check (ModDest::WidthB, -0.5, 0.5);
    v[(size_t) lfoParam (1, LfoOffset)] = 100.0f;
    check (ModDest::WidthB, 0.0, 1.0);
    v[(size_t) lfoParam (1, LfoGain)] = 40.0f;
    check (ModDest::WidthB, 0.0, 0.4);
    setRow (v, 0, ModSource::ModWheel, ModDest::Lfo2Gain, 30.0f);
    check (ModDest::WidthB, 0.0, 1.0);
    setRow (v, 0, ModSource::ModWheel, ModDest::Lfo2Gain, -30.0f); // the wheel turns it upside down on its way
    check (ModDest::WidthB, -0.2, 0.4);

    // The wheel leads from one LFO to the other, so that they are never both there in full
    v = init();
    connect (v, lfoParam (0, LfoDest1), ModDest::CutoffA, 50.0f);
    connect (v, lfoParam (1, LfoDest1), ModDest::CutoffA, 50.0f);
    v[(size_t) lfoParam (1, LfoGain)] = 0.0f;
    setRow (v, 0, ModSource::ModWheel, ModDest::Lfo1Gain, -50.0f, ModDest::Lfo2Gain, 50.0f);
    check (ModDest::CutoffA, -30.0, 30.0);
    setRow (v, 0, ModSource::ModWheel, ModDest::Lfo1Gain, -50.0f); // now to none at all
    setRow (v, 1, ModSource::Aftertouch, ModDest::Lfo2Gain, 50.0f);
    check (ModDest::CutoffA, -60.0, 60.0);

    // It opens the filter and brings a vibrato in, which only goes down
    setRow (v, 0, ModSource::ModWheel, ModDest::CutoffA, 50.0f, ModDest::Lfo2Gain, 25.0f);
    setRow (v, 1, ModSource::None, ModDest::None, 0.0f);
    set (v, { { lfoParam (0, LfoGain), 0.0f }, { lfoParam (1, LfoOffset), -100.0f } });
    check (ModDest::CutoffA, 0.0, 60.0);
    setRow (v, 1, ModSource::ModWheel, ModDest::Lfo2Gain, 50.0f); // and further down than it opens
    check (ModDest::CutoffA, -30.0, 60.0);

    // One that goes twice as far down turns itself up, upside down and back again, until the gain gets to its limit of 4
    connect (v, lfoParam (1, LfoDest1), ModDest::Lfo2Gain, 100.0f);
    check (ModDest::Lfo2Gain, -8.0, 8.75);
    for (const float amount : { 100.0f, -100.0f }) // which is as far down as up
    {
        v = init();
        connect (v, lfoParam (0, LfoDest1), ModDest::CutoffA, 100.0f);
        for (int row = 0; row < 3; ++row) setRow (v, row, (ModSource) ((int) ModSource::Velocity + row), ModDest::Lfo1Gain, amount, ModDest::Lfo1Gain, amount);
        check (ModDest::CutoffA, -480.0, 480.0);
    }

    // The wheel closes the filter, and brings in an LFO that shakes the gain of the other one. So the filter never opens
    for (const int l : { 0, 1 })
    {
        const ModDest gains[] { ModDest::Lfo1Gain, ModDest::Lfo2Gain };
        v = init();
        v[(size_t) lfoParam (0, LfoGain)] = v[(size_t) lfoParam (1, LfoGain)] = 0.0f;
        connect (v, lfoParam (l, LfoDest1), gains[1 - l], 100.0f);
        connect (v, lfoParam (1 - l, LfoDest1), ModDest::CutoffA, 100.0f);
        setRow (v, 0, ModSource::ModWheel, gains[l], 100.0f, ModDest::CutoffA, -100.0f);
        check (ModDest::CutoffA, -240.0, 0.0);
    }
}

TEST_CASE ("modulation map: an LFO that moves its own gain")
{
    // Every control block goes by the one before: a gain feeds on itself until it settles, or gets to the limit of 4
    struct Case { float gain, amount; double most; };
    for (const auto& c : { Case { 100.0f, 50.0f, 0.5 }, Case { 40.0f, -80.0f, 0.8 }, Case { 10.0f, 100.0f, 4.0 }, Case { 10.0f, 99.0f, 3.96 }, Case { 2.0f, 97.0f, 0.3233 }, Case { 0.0f, 100.0f, 0.0 } })
    {
        auto v = init();
        set (v, { { lfoParam (0, LfoWaveform), (float) LfoWave::Pulse }, { lfoParam (0, LfoRate), 8.0f }, { lfoParam (0, LfoGain), c.gain } });
        connect (v, lfoParam (0, LfoDest1), ModDest::Lfo1Gain, c.amount);
        const auto range = modulationRanges (decode (v))[(size_t) ModDest::Lfo1Gain];
        CHECK_NEAR (range.high, c.most, 1.0e-3);
        CHECK_NEAR (range.low, -c.most, 1.0e-3);

        Rng rng;
        const auto seen = play (v, rng, 0.5)[(size_t) ModDest::Lfo1Gain];
        CHECK (seen.high <= range.high + 1.0e-3f && seen.low >= range.low - 1.0e-3f);
        CHECK_NEAR (seen.high, c.most, 0.01);
    }
}

TEST_CASE ("modulation map: the engine never leaves the ranges")
{
    Rng rng;
    Comparison factory, random;
    for (const auto& p : PresetLibrary::getFactoryPresets()) factory.add (modulationRanges (decode (p.values)), play (p.values, rng, 1.0));
    for (int i = 0; i < 400; ++i)
    {
        const auto v = randomPatch (rng);
        random.add (modulationRanges (decode (v)), play (v, rng, 0.5));
    }
    for (auto* c : { &factory, &random })
    {
        INFO ("%s: %zu ranges, of which the playing uses %.0f %% (median); outside by %.5f %%", c == &factory ? "factory presets" : "random patches", c->shares.size(), 100.0 * c->shareAt (0.5), 100.0 * c->outside);
        CHECK_LT (c->outside, c == &factory ? 1.0e-3 : 0.03); // one patch in some thousands has a source that takes a few blocks to jump
        CHECK_GT (c->shareAt (0.5), 0.5);
    }
}

TEST_CASE ("modulation map: the ranges are no wider than what can be reached")
{
    Rng rng;
    Comparison factory, random;
    for (const auto& p : PresetLibrary::getFactoryPresets())
    {
        const auto s = decode (p.values);
        factory.add (modulationRanges (s), letAllJump (s, rng));
    }
    for (int i = 0; i < 400; ++i)
    {
        const auto s = decode (randomPatch (rng));
        random.add (modulationRanges (s), letAllJump (s, rng));
    }
    for (auto* c : { &factory, &random })
    {
        INFO ("%s: %zu ranges, reached to %.1f %% (median), %.1f %% (1 of 50), %.1f %% (least)", c == &factory ? "factory presets" : "random patches", c->shares.size(), 100.0 * c->shareAt (0.5), 100.0 * c->shareAt (0.02), 100.0 * c->shareAt (0.0));
        CHECK_LT (c->outside, 1.0e-3);
        CHECK_GT (c->shareAt (0.02), 0.95);
    }
    CHECK_GT (factory.shareAt (0.0), 0.95);
}

TEST_CASE ("modulation map: speed of the ranges")
{
    std::vector<PatchSettings> patches;
    for (const auto& p : PresetLibrary::getFactoryPresets()) patches.push_back (decode (p.values));
    auto slowest = init(); // an LFO that needs thousands of rounds until its gain settles
    slowest[(size_t) lfoParam (0, LfoGain)] = 0.02f;
    connect (slowest, lfoParam (0, LfoDest1), ModDest::Lfo1Gain, 99.99f);
    auto nanoseconds = [] (const std::vector<PatchSettings>& all)
    {
        double best = 1.0e9;
        float sum = 0.0f;
        for (int i = 0; i < 20; ++i)
        {
            const auto start = std::chrono::steady_clock::now();
            for (int k = 0; k < 128; ++k) sum += modulationRanges (all[(size_t) k % all.size()])[(size_t) ModDest::CutoffA].high;
            best = std::min (best, std::chrono::duration<double, std::nano> (std::chrono::steady_clock::now() - start).count() / 128.0);
        }
        CHECK (std::isfinite (sum));
        return best;
    };
    const double usual = nanoseconds (patches), most = nanoseconds ({ decode (slowest) });
    INFO ("%.0f ns for a factory preset, %.0f ns at most", usual, most);
    CHECK_LT (most, 1.0e5); // the window asks about 60 times per second
}

//==============================================================================
namespace
{
/** Two parts, both LFOs and all effects that can be modulated: whatever is modulated, it is heard. */
ParamValues everythingAudible()
{
    auto v = init();
    for (int o = 0; o < kNumOscillators; ++o)
        set (v, { { oscParam (o, OscWave), (float) (o % 2 == 0 ? Wave::Saw : Wave::Pulse) }, { oscParam (o, OscVoices), 3.0f }, { oscParam (o, OscNote), (float) (2 * o) },
                  { oscParam (o, OscVolume), 40.0f }, { oscParam (o, OscPhase), 90.0f }, { oscParam (o, OscDetune), 30.0f }, { oscParam (o, OscPan), -20.0f }, { oscWidthParam (o), -30.0f } });
    for (int part = 0; part < kNumParts; ++part) set (v, { { filterParam (part, FltCutoff), 800.0f }, { filterParam (part, FltReso), 30.0f }, { mixerParam (MixPartA + part), 30.0f } });
    for (int l = 0; l < 2; ++l) set (v, { { lfoParam (l, LfoRate), 3.0f }, { lfoParam (l, LfoGain), 40.0f } });
    connect (v, lfoParam (0, LfoDest1), ModDest::PitchAB, 12.0f);
    connect (v, lfoParam (1, LfoDest1), ModDest::CutoffAB, 20.0f);
    for (const int on : { distParam (DistOn), phaserParam (PhsOn), delayParam (DlyOn), reverbParam (RevOn) }) v[(size_t) on] = 1.0f;
    for (const int percent : { distParam (DistAmount), delayParam (DlyMix), reverbParam (RevMix) }) v[(size_t) percent] = 20.0f;
    return v;
}

/** The left and then the right side of a note that is held, once it is under way, and what the engine added to each destination. */
struct Take
{
    explicit Take (const ParamValues& v)
    {
        const auto e = std::make_unique<Engine>();
        e->prepare (kRate, kStep);
        e->setParams (v.data());
        e->noteOn (45, 1.0f);
        constexpr size_t n = 300 * kStep, start = 150 * kStep;
        std::vector<float> l (n), r (n);
        for (size_t i = 0; i < n; i += kStep) e->process (&l[i], &r[i], kStep);
        audio.assign (l.begin() + start, l.end());
        audio.insert (audio.end(), r.begin() + start, r.end());
        for (size_t d = 0; d < added.size(); ++d) added[d] = e->telemetry().modulation[d].load();
    }
    /** Of the level of the other one. */
    double differenceTo (const Take& other) const
    {
        auto difference = audio;
        for (size_t i = 0; i < audio.size(); ++i) difference[i] -= other.audio[i];
        return analysis::rms (difference) / analysis::rms (other.audio);
    }

    std::vector<float> audio;
    std::array<float, (size_t) kNumDests> added {};
};
} // namespace

TEST_CASE ("modulation map: a modulation sounds like the knobs turned as far as it says")
{
    const auto plain = everythingAudible();
    const Take unmodulated (plain);
    double worst = 0.0, least = 1.0e9;
    int knobs = 0;
    for (int d = 1; d < kNumDests; ++d)
    {
        const auto dest = (ModDest) d;
        if (const auto both = forBothParts (dest); both != ModDest::None) CHECK (juce::exactlyEqual (knobTravel (dest), knobTravel (both)));
        const bool isPitch = forBothParts (dest) == ModDest::PitchAB;
        CHECK (isPitch == (knobTravel (dest) <= 0.0f));
        if (isPitch || dest == forBothParts (dest)) continue; // the ones for both parts have the knobs of A and of B

        auto modulated = plain, turned = plain;
        setRow (modulated, 0, ModSource::Velocity, dest, 20.0f); // a source that stays at 1
        const Take take (modulated);
        for (int i = 0; i < kNumParams; ++i)
            if (const auto& p = paramInfo (i); destinationOf (i) == dest && p.type == ParamType::Float)
            {
                turned[(size_t) i] = normalisedToValue (p, valueToNormalised (p, plain[(size_t) i]) + (take.added[(size_t) d] - unmodulated.added[(size_t) d]) * knobTravel (dest));
                ++knobs;
            }
        const double apart = take.differenceTo (Take (turned)), heard = take.differenceTo (unmodulated);
        if (apart > 1.0e-3 || heard < 0.03) INFO ("%s: %.5f from its knobs, %.5f from no modulation", describe (dest).c_str(), apart, heard);
        CHECK_LT (apart, 1.0e-3);
        CHECK_GT (heard, 0.03);
        worst = std::max (worst, apart);
        least = std::min (least, heard);
    }
    INFO ("%d knobs: at most %.6f from what the modulation does, which itself makes a difference of %.2f or more", knobs, worst, least);
    CHECK (knobs == 5 * kNumOscillators + 3 * kNumParts + 2 * 2 + 4);
}

TEST_CASE ("modulation map: the controls that go in steps, and those of Filter Control")
{
    auto plain = everythingAudible();
    plain[(size_t) lfoParam (0, LfoSync)] = 1.0f;
    const Take unmodulated (plain);
    auto pitch = [] (double semitones) { return (float) (100.0 * std::sqrt (semitones / 120.0)); };
    struct Case { std::vector<int> params; float step; ModDest dest; float percent; };
    const Case cases[] { { { oscParam (0, OscOctave), oscParam (1, OscOctave) }, 1.0f, ModDest::PitchA, defaultAmount (ModSource::Velocity, ModDest::PitchA) },
                         { { oscParam (0, OscNote), oscParam (1, OscNote) }, 3.0f, ModDest::PitchA, pitch (3.0) },
                         { { oscParam (2, OscFine), oscParam (3, OscFine) }, 60.0f, ModDest::PitchB, pitch (0.6) },
                         { { filterCtrlParam (FcCutoff) }, 20.0f, ModDest::CutoffAB, 20.0f * kFilterCtrlSemitones / 120.0f },
                         { { filterCtrlParam (FcReso) }, 20.0f, ModDest::ResoAB, 20.0f / kResoModDepth },
                         { { lfoParam (0, LfoDivision) }, 0.0f, ModDest::Lfo1Rate, 10.0f } }; // from 1/4 to 1/8, an octave
    for (const auto& c : cases)
    {
        auto modulated = plain, turned = plain;
        setRow (modulated, 0, ModSource::Velocity, c.dest, c.percent);
        for (const int i : c.params)
        {
            CHECK (destinationOf (i) == c.dest);
            const auto& p = paramInfo (i);
            turned[(size_t) i] = p.type == ParamType::Choice ? textToValue (p, "1/8") : plain[(size_t) i] + c.step;
        }
        const Take take (modulated);
        CHECK_LT (take.differenceTo (Take (turned)), 2.0e-3);
        CHECK_GT (take.differenceTo (unmodulated), 0.03);
    }
}

TEST_CASE ("modulation map: every destination has its controls, and a name that says whom it moves")
{
    std::array<int, (size_t) kNumDests> controls {};
    for (int i = 0; i < kNumParams; ++i) ++controls[(size_t) destinationOf (i)];
    for (int d = 1; d < kNumDests; ++d)
    {
        const auto dest = (ModDest) d, both = forBothParts (dest);
        CHECK (controls[(size_t) d] > 0 || (dest == both && controls[(size_t) d - 1] > 0 && controls[(size_t) d - 2] > 0));

        // The engine splits those for both parts in two
        auto v = init();
        setRow (v, 0, ModSource::Velocity, dest, 10.0f);
        const auto sums = sumsOf (v);
        for (int k = 1; k < kNumDests; ++k)
            if (const auto other = (ModDest) k; other != forBothParts (other)) CHECK (reaches (dest, other) == (sums[(size_t) k][(size_t) ModSource::Velocity] > 0.0f));
            else CHECK (reaches (dest, other) == (dest == other));

        const auto name = paramInfo (lfoParam (0, LfoDest1)).choices[(size_t) d];
        CHECK (describe (dest).substr (0, name.size()) == name);
    }
    CHECK (describe (ModDest::WidthB).find (" (B1 and B2)") != std::string::npos && describe (ModDest::WidthAB).find (" (all oscillators)") != std::string::npos);
    CHECK (controls[0] == kNumParams - 50);
    CHECK (destinationOf (globalParam (GloTune)) == ModDest::None && destinationOf (filterCtrlParam (FcKeytrack)) == ModDest::None);
    CHECK (forBothParts (ModDest::None) == ModDest::None && forBothParts (ModDest::Lfo1Rate) == ModDest::None && forBothParts (ModDest::ReverbMix) == ModDest::None);
    CHECK (! reaches (ModDest::None, ModDest::None) && ! reaches (ModDest::None, ModDest::ReverbMix));

    CHECK (describe (ModDest::VolumeA) == "Volume A (A1 and A2)" && describe (ModDest::PanB) == "Pan B (B1 and B2)");
    CHECK (describe (ModDest::PitchAB) == "Pitch AB (all oscillators)" && describe (ModDest::CutoffAB) == "Cutoff AB (both filters)");
    CHECK (describe (ModDest::MixAB) == "Mix AB (both parts)" && describe (ModDest::MixB) == "Mix B" && describe (ModDest::ResoA) == "Reso A" && describe (ModDest::Lfo2Rate) == "LFO 2 Rate");
}

//==============================================================================
namespace
{
/** Every connection that is set, amounts of 0 included. */
std::vector<ModConnection> connectionsOf (const ParamValues& v)
{
    std::vector<ModConnection> all;
    for (int d = 1; d < kNumDests; ++d)
        for (const auto& c : connectionsTo ((ModDest) d, v))
            if (c.dest == (ModDest) d) all.push_back (c);
    return all;
}

/** The same connections in the same places, without anything that is left over around them. */
ParamValues tidied (ParamValues v)
{
    const auto connections = connectionsOf (v);
    for (int i = 0; i < 2; ++i)
    {
        connect (v, modEnvParam (i, MenvDest1), ModDest::None, 0.0f);
        connect (v, lfoParam (i, LfoDest1), ModDest::None, 0.0f);
    }
    for (int row = 0; row < kNumMiscSlots; ++row) setRow (v, row, ModSource::None, ModDest::None, 0.0f);
    for (const auto& c : connections)
    {
        set (v, { { c.destParam, (float) c.dest }, { c.amountParam, c.amount } });
        if (c.sourceParam >= 0) v[(size_t) c.sourceParam] = (float) c.source;
    }
    return v;
}

/** Makes changes as the window does, one parameter after the other. False if the engine could see something that is neither the old state nor the new one. */
bool goesStraight (ParamValues& v, const Changes& changes)
{
    auto after = v;
    set (after, changes);
    const auto old = sumsOf (v), wanted = sumsOf (after);
    return std::all_of (changes.begin(), changes.end(), [&] (const auto& change)
    {
        set (v, { change });
        const auto now = sumsOf (v);
        return now == old || now == wanted;
    });
}

/** Accepts an offer and takes the connection out again. True if both work, and nothing changes for all the others. */
bool worksOut (const ParamValues& before, ModSource source, ModDest dest)
{
    const auto offer = offerConnection (source, dest, before);
    const auto& c = offer.connection;
    if (c.source != source || ! reaches (c.dest, dest)) return false;
    if (offer.kind != ModOffer::New) return offer.changes.empty();

    auto v = before;
    if (! goesStraight (v, offer.changes) || offerConnection (source, dest, v).kind != ModOffer::Existing) return false;
    for (const auto& was : connectionsOf (before))
        for (const int i : { was.sourceParam, was.destParam, was.amountParam })
            if (i >= 0 && was.destParam != c.destParam && ! juce::exactlyEqual (v[(size_t) i], before[(size_t) i])) return false;

    auto alone = init();
    setRow (alone, 0, source, c.dest, defaultAmount (source, c.dest));
    const auto old = sumsOf (before), now = sumsOf (v), added = sumsOf (alone);
    for (size_t d = 0; d < old.size(); ++d)
        for (size_t m = 0; m < old[d].size(); ++m)
            if (std::fabs (now[d][m] - old[d][m] - added[d][m]) > 1.0e-4f) return false;

    return goesStraight (v, changesToRemove (c, v)) && sumsOf (v) == old;
}

/** Because CHECK cannot take a list in braces. */
bool same (const Changes& a, const Changes& b) { return a == b; }
} // namespace

TEST_CASE ("modulation map: connections to a control")
{
    auto v = init();
    connect (v, modEnvParam (0, MenvDest1), ModDest::CutoffA, 10.0f);
    connect (v, lfoParam (1, LfoDest1), ModDest::CutoffB, 5.0f, ModDest::CutoffAB, 20.0f);
    setRow (v, 0, ModSource::None, ModDest::CutoffA, 30.0f);
    setRow (v, 1, ModSource::Velocity, ModDest::ResoA, 40.0f, ModDest::CutoffA, 0.0f);

    const auto found = connectionsTo (ModDest::CutoffA, v);
    REQUIRE (found.size() == 3);
    const ModConnection expected[] { { ModSource::ModEnv1, ModDest::CutoffA, 10.0f, -1, modEnvParam (0, MenvDest1), modEnvParam (0, MenvAmount1) },
                                     { ModSource::Lfo2, ModDest::CutoffAB, 20.0f, -1, lfoParam (1, LfoDest2), lfoParam (1, LfoAmount2) },
                                     { ModSource::Velocity, ModDest::CutoffA, 0.0f, miscParam (1, MiscSource), miscParam (1, MiscDest2), miscParam (1, MiscAmount2) } };
    for (size_t i = 0; i < found.size(); ++i)
    {
        const auto &a = found[i], &b = expected[i];
        CHECK (a.source == b.source && a.dest == b.dest && juce::exactlyEqual (a.amount, b.amount));
        CHECK (a.sourceParam == b.sourceParam && a.destParam == b.destParam && a.amountParam == b.amountParam);
    }
    CHECK (connectionsTo (ModDest::CutoffB, v).size() == 2);
    CHECK (connectionsTo (ModDest::CutoffAB, v).size() == 1); // Filter Control has only what goes to both
    CHECK (connectionsTo (ModDest::ReverbMix, v).empty() && connectionsTo (ModDest::None, v).empty());
}

TEST_CASE ("modulation map: a new connection starts with an amount that can be heard and is in tune")
{
    for (int m = 1; m < kNumSources; ++m)
    {
        const auto source = (ModSource) m;
        const bool goesBothWays = source == ModSource::Lfo1 || source == ModSource::Lfo2 || source == ModSource::PitchBend || source == ModSource::NoteRandom;
        CHECK_NEAR (pitchModSemitones (0.01f * defaultAmount (source, ModDest::PitchA)), goesBothWays ? 0.588 : 12.0, 1.0e-4); // a vibrato or an octave
        for (const auto dest : { ModDest::PanAB, ModDest::WidthB }) CHECK_NEAR (defaultAmount (source, dest), goesBothWays ? 50.0 : 25.0, 1.0e-6);
        for (const auto dest : { ModDest::CutoffA, ModDest::Lfo1Gain, ModDest::ReverbMix }) CHECK_NEAR (defaultAmount (source, dest), 25.0, 1.0e-6);
    }
}

TEST_CASE ("modulation map: where new connections go")
{
    auto v = init();
    auto connectNext = [&v] (ModSource source, ModDest dest, int expectedParam)
    {
        CHECK (worksOut (v, source, dest));
        const auto offer = offerConnection (source, dest, v);
        CHECK (offer.kind == ModOffer::New && offer.connection.dest == dest && offer.connection.destParam == expectedParam);
        set (v, offer.changes);
        CHECK (offerConnection (source, dest, v).connection.destParam == expectedParam);
    };

    // An LFO and an envelope have two places of their own. After them come the rows, and first the other half of one that has the source
    connectNext (ModSource::Lfo1, ModDest::Lfo1Gain, lfoParam (0, LfoDest1)); // even itself
    connectNext (ModSource::Lfo1, ModDest::WidthAB, lfoParam (0, LfoDest2));
    connectNext (ModSource::Velocity, ModDest::VolumeA, miscParam (0, MiscDest1));
    connectNext (ModSource::Lfo1, ModDest::CutoffA, miscParam (1, MiscDest1));
    connectNext (ModSource::ModEnv2, ModDest::CutoffA, modEnvParam (1, MenvDest1));
    connectNext (ModSource::Velocity, ModDest::DelayMix, miscParam (0, MiscDest2));
    connectNext (ModSource::Lfo1, ModDest::Lfo1Rate, miscParam (1, MiscDest2));
    connectNext (ModSource::Velocity, ModDest::PitchB, miscParam (2, MiscDest1));
    connectNext (ModSource::ModWheel, ModDest::PitchB, miscParam (3, MiscDest1));

    // What is taken stays taken, whatever its amount
    for (int row = 0; row < kNumMiscSlots; ++row) v[(size_t) miscParam (row, MiscAmount1)] = 0.0f;
    const auto none = offerConnection (ModSource::Aftertouch, ModDest::ReverbMix, v);
    CHECK (none.kind == ModOffer::NoPlace && none.changes.empty() && none.connection.destParam == -1);
    CHECK (none.connection.source == ModSource::Aftertouch && none.connection.dest == ModDest::ReverbMix && none.connection.amount > 0.0f);
    CHECK (offerConnection (ModSource::Lfo1, ModDest::ReverbMix, v).kind == ModOffer::NoPlace);
    connectNext (ModSource::Velocity, ModDest::ReverbMix, miscParam (2, MiscDest2));
    connectNext (ModSource::ModWheel, ModDest::ReverbMix, miscParam (3, MiscDest2));
    connectNext (ModSource::Lfo2, ModDest::ReverbMix, lfoParam (1, LfoDest1));

    CHECK (offerConnection (ModSource::None, ModDest::ReverbMix, init()).kind == ModOffer::NoPlace);
    CHECK (offerConnection (ModSource::Lfo1, ModDest::None, init()).kind == ModOffer::NoPlace);
}

TEST_CASE ("modulation map: a connection that is there already")
{
    auto v = init();
    auto offer = [&v] (ModDest dest) { return offerConnection (ModSource::ModWheel, dest, v); };
    setRow (v, 1, ModSource::ModWheel, ModDest::CutoffA, 30.0f, ModDest::DetuneAB, -10.0f);
    CHECK (offer (ModDest::CutoffA).kind == ModOffer::Existing && juce::exactlyEqual (offer (ModDest::CutoffA).connection.amount, 30.0f));

    // The one for both parts is felt in each of them, but not the other way round
    CHECK (offer (ModDest::DetuneB).kind == ModOffer::Existing && offer (ModDest::DetuneB).connection.dest == ModDest::DetuneAB);
    CHECK (offer (ModDest::CutoffAB).kind == ModOffer::New && offer (ModDest::CutoffAB).connection.destParam == miscParam (0, MiscDest1));
    CHECK (offer (ModDest::CutoffB).kind == ModOffer::New);

    // One that does nothing gets its amount, and nothing else
    v[(size_t) miscParam (1, MiscAmount1)] = v[(size_t) miscParam (1, MiscAmount2)] = 0.0f;
    CHECK (offer (ModDest::CutoffA).kind == ModOffer::New && same (offer (ModDest::CutoffA).changes, { { miscParam (1, MiscAmount1), 25.0f } }));
    CHECK (offer (ModDest::DetuneA).kind == ModOffer::New && same (offer (ModDest::DetuneA).changes, { { miscParam (1, MiscAmount2), 25.0f } }));
    CHECK (offer (ModDest::DetuneA).connection.dest == ModDest::DetuneAB && juce::exactlyEqual (offer (ModDest::DetuneA).connection.amount, 25.0f));

    // Of several, it is the one that does something, and then the one with just this destination
    setRow (v, 0, ModSource::ModWheel, ModDest::CutoffAB, 0.0f, ModDest::CutoffA, 0.0f);
    CHECK (offer (ModDest::CutoffA).connection.destParam == miscParam (0, MiscDest2) && offer (ModDest::CutoffB).connection.destParam == miscParam (0, MiscDest1));
    setRow (v, 1, ModSource::ModWheel, ModDest::CutoffAB, 40.0f);
    CHECK (offer (ModDest::CutoffA).connection.destParam == miscParam (1, MiscDest1));
    setRow (v, 2, ModSource::ModWheel, ModDest::CutoffA, 50.0f);
    CHECK (offer (ModDest::CutoffA).connection.destParam == miscParam (2, MiscDest1));
}

TEST_CASE ("modulation map: rows with leftovers")
{
    auto v = init();
    setRow (v, 0, ModSource::Aftertouch, ModDest::None, 60.0f, ModDest::None, 80.0f);
    setRow (v, 1, ModSource::None, ModDest::CutoffA, 25.0f, ModDest::PitchA, 90.0f);
    setRow (v, 2, ModSource::Expression, ModDest::None, 70.0f, ModDest::PanB, 20.0f);

    // Half of a row that has the source comes before any empty row
    CHECK (worksOut (v, ModSource::Expression, ModDest::PhaseA));
    CHECK (same (offerConnection (ModSource::Expression, ModDest::PhaseA, v).changes, { { miscParam (2, MiscAmount1), 25.0f }, { miscParam (2, MiscDest1), (float) ModDest::PhaseA } }));

    // Then a row without a source. What is left in it does not come back to life
    CHECK (worksOut (v, ModSource::KeyTrack, ModDest::CutoffAB));
    auto changes = offerConnection (ModSource::KeyTrack, ModDest::CutoffAB, v).changes;
    CHECK (same (changes, { { miscParam (1, MiscAmount2), 0.0f }, { miscParam (1, MiscDest2), 0.0f },
                            { miscParam (1, MiscDest1), (float) ModDest::CutoffAB }, { miscParam (1, MiscSource), (float) ModSource::KeyTrack } }));
    set (v, changes);
    CHECK (offerConnection (ModSource::PitchBend, ModDest::PanA, v).connection.destParam == miscParam (3, MiscDest1));
    setRow (v, 3, ModSource::StepHold, ModDest::PanA, 0.0f);

    // And then one without destinations, whose old source must never get the new destination
    CHECK (worksOut (v, ModSource::PitchBend, ModDest::PanA));
    changes = offerConnection (ModSource::PitchBend, ModDest::PanA, v).changes;
    CHECK (same (changes, { { miscParam (0, MiscAmount2), 0.0f }, { miscParam (0, MiscAmount1), 50.0f },
                            { miscParam (0, MiscSource), (float) ModSource::PitchBend }, { miscParam (0, MiscDest1), (float) ModDest::PanA } }));
    set (v, changes);
    CHECK (offerConnection (ModSource::NoteRandom, ModDest::PanA, v).kind == ModOffer::NoPlace);
}

TEST_CASE ("modulation map: taking connections out")
{
    auto v = init();
    connect (v, lfoParam (0, LfoDest1), ModDest::PitchAB, 7.0f, ModDest::PanA, 50.0f);
    setRow (v, 2, ModSource::Velocity, ModDest::VolumeA, 30.0f, ModDest::CutoffA, 40.0f);
    const auto own = connectionsTo (ModDest::PanA, v).front(), first = connectionsTo (ModDest::VolumeA, v).front(), second = connectionsTo (ModDest::CutoffA, v).front();
    CHECK (same (changesToRemove (own, v), { { lfoParam (0, LfoDest2), 0.0f }, { lfoParam (0, LfoAmount2), 0.0f } }));
    CHECK (same (changesToRemove (first, v), { { miscParam (2, MiscDest1), 0.0f }, { miscParam (2, MiscAmount1), 0.0f } })); // its source has something else to do
    set (v, changesToRemove (first, v));
    CHECK (same (changesToRemove (second, v), { { miscParam (2, MiscSource), 0.0f }, { miscParam (2, MiscDest2), 0.0f }, { miscParam (2, MiscAmount2), 0.0f } }));
    set (v, changesToRemove (second, v));
    CHECK (changesToRemove (second, v).empty());
    connect (v, lfoParam (1, LfoDest1), ModDest::PanB, 0.0f); // an amount of 0 is right already
    CHECK (same (changesToRemove (connectionsTo (ModDest::PanB, v).front(), v), { { lfoParam (1, LfoDest1), 0.0f } }));

    // Something else has taken its place since the menu was opened
    setRow (v, 2, ModSource::Velocity, ModDest::VolumeB, 30.0f);
    CHECK (changesToRemove (first, v).empty());
    setRow (v, 2, ModSource::ModWheel, ModDest::VolumeA, 30.0f);
    CHECK (changesToRemove (first, v).empty() && changesToRemove ({}, v).empty());
}

TEST_CASE ("modulation map: a new connection never touches the others")
{
    std::array<int, 3> kinds {};
    auto allWork = [&kinds] (const ParamValues& v)
    {
        const auto tidy = tidied (v);
        for (int m = 1; m < kNumSources; ++m)
            for (int d = 1; d < kNumDests; ++d)
            {
                const auto source = (ModSource) m;
                const auto dest = (ModDest) d;
                ++kinds[(size_t) offerConnection (source, dest, v).kind];
                if (! worksOut (v, source, dest)) return false;

                const auto offer = offerConnection (source, dest, tidy);
                if (offer.kind != ModOffer::New || tidy[(size_t) offer.connection.destParam] > 0.0f) continue; // one that had its place already goes for good
                auto now = tidy;
                set (now, offer.changes);
                set (now, changesToRemove (offer.connection, now));
                if (now != tidy) return false;
            }
        return true;
    };

    int tidy = 0;
    for (const auto& p : PresetLibrary::getFactoryPresets())
    {
        CHECK (allWork (p.values));
        tidy += tidied (p.values) == p.values ? 1 : 0;
    }
    INFO ("factory presets, of which %d have no leftovers: %d new, %d there already, %d without a place", tidy, kinds[ModOffer::New], kinds[ModOffer::Existing], kinds[ModOffer::NoPlace]);

    // Patches as nobody makes them: a source in several rows, destinations without a source, amounts of 0
    Rng rng;
    kinds = {};
    for (int i = 0; i < 100; ++i)
    {
        auto v = randomPatch (rng);
        for (int row = 0; row < kNumMiscSlots; ++row) v[(size_t) miscParam (row, MiscSource)] = (float) std::array { ModSource::None, ModSource::Velocity, ModSource::Lfo1, ModSource::ModEnv2 }[rng.nextU32() % 4];
        for (int k = kMenvBase; k < kArpBase; ++k)
            if (const auto& name = paramInfo (k).label; (name.find ("Dest") == 0 || name.find ("Amount") == 0) && rng.next01() < 0.3f) v[(size_t) k] = 0.0f;
        CHECK (allWork (v));
    }
    INFO ("random patches: %d new, %d there already, %d without a place", kinds[ModOffer::New], kinds[ModOffer::Existing], kinds[ModOffer::NoPlace]);
    CHECK (std::all_of (kinds.begin(), kinds.end(), [] (int n) { return n > 500; }));
}
