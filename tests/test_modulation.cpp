// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt
// The modulation: what the sources are worth, how far the amounts reach, and that all of it stays smooth.
#include "engine/Engine.h"
#include "support/Analysis.h"
#include "support/MiniTest.h"

#include <memory>

using namespace miguelo;
using namespace analysis;

namespace
{
constexpr double kRate = 48000.0;

/** The values of a patch. Starts as Init. */
struct Patch
{
    Patch() { getDefaultValues (v.data()); }

    float& operator[] (int param) { return v[(size_t) param]; }

    /** One source and up to two destinations in a misc slot. */
    Patch& connect (int slot, ModSource source, ModDest dest1, float percent1, ModDest dest2 = ModDest::None, float percent2 = 0.0f)
    {
        const float values[] { (float) source, (float) dest1, percent1, (float) dest2, percent2 };
        for (int i = 0; i < kMiscStride; ++i) v[(size_t) miscParam (slot, i)] = values[i];
        return *this;
    }
    PatchSettings decoded() const
    {
        PatchSettings s;
        s.decode (v.data());
        return s;
    }

    std::array<float, (size_t) kNumParams> v {};
};

struct Stereo { std::vector<float> l, r; };

/** One note, held. */
Stereo play (const Patch& patch, int note, float velocity, double seconds)
{
    const auto e = std::make_unique<Engine>();
    e->prepare (kRate, 256);
    e->setParams (patch.v.data());
    e->noteOn (note, velocity);
    const auto n = (size_t) (seconds * kRate);
    Stereo x { std::vector<float> (n), std::vector<float> (n) };
    for (size_t i = 0; i < n; i += 256) e->process (&x.l[i], &x.r[i], (int) std::min<size_t> (256, n - i));
    return x;
}

double level (const Patch& patch, int note = 69, float velocity = 1.0f)
{
    return toDb (rms (play (patch, note, velocity, 0.4).l, 4800));
}

/** The sources after the first control blocks of a note. */
ModSources sourcesOf (const Patch& patch, int note, float velocity, int blocks = 1)
{
    UnisonOscillator::initialiseTables();
    const auto voice = std::make_unique<Voice>();
    const auto settings = patch.decoded();
    const GlobalModulation global;
    Rng rng;
    float l[2 * kControlBlock] {}, r[2 * kControlBlock] {};
    voice->prepare (kRate, 2, 20000.0);
    voice->start (note, velocity, -1.0f, 1, settings, global, rng);
    for (int i = 0; i < blocks; ++i) voice->render (settings, global, l, r, kControlBlock);
    return voice->getSources();
}
float source (const ModSources& s, ModSource which) { return s[(size_t) which]; }
} // namespace

TEST_CASE ("modulation: how far an amount reaches")
{
    struct Depth { ModDest dest; double half, full; };
    const Depth depths[] { { ModDest::VolumeA, 0.5, 1.0 }, { ModDest::PanB, 1.0, 2.0 }, { ModDest::PitchA, 30.0, 120.0 }, { ModDest::PhaseB, 0.5, 1.0 },
                           { ModDest::DetuneA, 0.5, 1.0 }, { ModDest::CutoffB, 60.0, 120.0 }, { ModDest::ResoA, 0.4, 0.8 }, { ModDest::MixB, 0.35, 0.7 },
                           { ModDest::Lfo1Rate, 0.5, 1.0 }, { ModDest::Lfo2Rate, 0.5, 1.0 }, { ModDest::Lfo2Gain, 0.5, 1.0 }, { ModDest::DistAmount, 0.5, 1.0 }, { ModDest::PhaserFreq, 0.5, 1.0 },
                           { ModDest::WidthB, 1.0, 2.0 } };
    for (const auto& d : depths)
        for (const float sign : { 1.0f, -1.0f })
        {
            const auto s = Patch().connect (0, ModSource::Velocity, d.dest, 50.0f * sign, d.dest, 100.0f * sign).decoded();
            REQUIRE (s.numRoutes == 2);
            CHECK (s.routes[0].dest == d.dest && s.routes[1].dest == d.dest);
            CHECK_NEAR (s.routes[0].amount, sign * d.half, 1.0e-5);
            CHECK_NEAR (s.routes[1].amount, sign * d.full, 1.0e-5);
        }

    for (const auto& [dest, a, b] : { std::tuple (ModDest::CutoffAB, ModDest::CutoffA, ModDest::CutoffB), std::tuple (ModDest::WidthAB, ModDest::WidthA, ModDest::WidthB) })
    {
        const auto both = Patch().connect (0, ModSource::ModEnv1, dest, 10.0f).decoded();
        CHECK (both.numRoutes == 2 && both.routes[0].dest == a && both.routes[1].dest == b);
        CHECK (both.routes[0].amount == both.routes[1].amount);
    }
}

TEST_CASE ("modulation: gain, offset and rate of the LFOs")
{
    PatchSettings::LfoSettings l;
    CHECK_NEAR (l.output (1.0f, 0.0f), 0.5, 1.0e-6);   // the whole swing is the amount
    CHECK_NEAR (l.output (-1.0f, 0.0f), -0.5, 1.0e-6);
    l.offset = 1.0f;                                   // one-sided
    CHECK_NEAR (l.output (1.0f, 0.0f), 1.0, 1.0e-6);
    CHECK_NEAR (l.output (-1.0f, 0.0f), 0.0, 1.0e-6);
    l.gain = 0.0f;
    CHECK_NEAR (l.output (1.0f, 0.0f), 0.0, 1.0e-6);   // the offset obeys the gain
    l.offset = 0.0f;
    CHECK_NEAR (l.output (0.5f, 0.3f), 0.15, 1.0e-6);
    CHECK_NEAR (l.output (0.5f, -0.3f), -0.15, 1.0e-6);

    for (const bool sync : { false, true })
    {
        l.sync = sync;
        l.rateHz = 2.0f;
        l.division = 0;
        while (kTempoDivisions[l.division].quarterNotes != 1.0) ++l.division;
        CHECK_NEAR (l.modulatedRate (120.0, 0.0f), 2.0, 1.0e-5);
        CHECK_NEAR (l.modulatedRate (120.0, 0.15f), 2.0 * std::exp2 (1.5), 1.0e-4); // an octave for every 10 %
        CHECK_NEAR (l.modulatedRate (120.0, -0.4f), 0.125, 1.0e-6);
        CHECK (l.modulatedRate (120.0, 1000.0f) < 1000.0f && l.modulatedRate (120.0, -1000.0f) == 0.0f);
    }
}

TEST_CASE ("modulation: what the sources are worth")
{
    Patch p;
    for (const int note : { 9, 45, 69, 81, 127 })
        CHECK_NEAR (source (sourcesOf (p, note, 1.0f), ModSource::KeyTrack), (note - 9) / 120.0, 1.0e-6); // half way at A4
    for (const float velocity : { 0.01f, 0.5f, 1.0f })
        CHECK (source (sourcesOf (p, 60, velocity), ModSource::Velocity) == velocity);

    // Envelopes: once, and in time with the note
    for (const int env : { 0, 1 })
    {
        p[modEnvParam (env, MenvAttack)] = p[ampEnvParam (env, AmpAttack)] = 0.0f;
        p[modEnvParam (env, MenvDecay)] = p[ampEnvParam (env, AmpDecay)] = 100.0f * (float) (env + 1);
        p[modEnvParam (env, MenvSustain)] = p[ampEnvParam (env, AmpSustain)] = 40.0f;
    }
    for (const int blocks : { 1, 20, 100, 1000 })
    {
        const auto s = sourcesOf (p, 60, 1.0f, blocks);
        CHECK_NEAR (source (s, ModSource::ModEnv1), source (s, ModSource::AmpEnvA), 0.005);
        CHECK_NEAR (source (s, ModSource::ModEnv2), source (s, ModSource::AmpEnvB), 0.005);
        if (blocks == 1000) CHECK_NEAR (source (s, ModSource::ModEnv1), 0.4, 0.01);
    }

    // An LFO that owes its gain to another source has it from the first moment on
    p[lfoParam (0, LfoWaveform)] = (float) LfoWave::Pulse;
    p[lfoParam (0, LfoRate)] = 1.0f;
    p[lfoParam (0, LfoSync)] = 0.0f;
    p[lfoParam (0, LfoGain)] = 0.0f;
    p.connect (0, ModSource::Velocity, ModDest::Lfo1Gain, 100.0f);
    CHECK_NEAR (source (sourcesOf (p, 60, 0.6f), ModSource::Lfo1), 0.6, 1.0e-6);
}

TEST_CASE ("modulation: levels follow beyond the knobs, and end at silence")
{
    Patch p;
    p[filterParam (0, FltType)] = (float) FilterType::Bypass;
    const double plain = level (p);
    CHECK_NEAR (level (Patch (p).connect (0, ModSource::Velocity, ModDest::VolumeA, 50.0f)) - plain, toDb (1.0 + 0.5 / (0.01 * p[oscParam (0, OscVolume)])), 0.05);
    CHECK_NEAR (level (Patch (p).connect (0, ModSource::Velocity, ModDest::MixA, 50.0f)) - plain, toDb (1.0 + 0.35 / (0.01 * p[mixerParam (MixPartA)])), 0.05);
    for (const auto dest : { ModDest::VolumeA, ModDest::MixA })
        CHECK_LT (level (Patch (p).connect (0, ModSource::Velocity, dest, -100.0f, dest, -100.0f)), -150.0);
}

TEST_CASE ("modulation: the width of a pulse, by hand and by a source")
{
    // A pulse with half of its width is the half pulse, whoever turns it
    for (int o = 0; o < kNumOscillators; ++o)
    {
        auto patch = [o] (Wave wave)
        {
            Patch p;
            p[oscParam (0, OscVoices)] = 0.0f;
            p[oscParam (o, OscVoices)] = 3.0f;
            p[oscParam (o, OscDetune)] = 40.0f;
            p[oscParam (o, OscRetrig)] = 1.0f;
            p[oscParam (o, OscWave)] = (float) wave;
            p[filterParam (o / 2, FltType)] = (float) FilterType::Bypass;
            return p;
        };
        auto isHalfPulse = [reference = play (patch (Wave::HalfPulse), 57, 0.5f, 0.2).l] (const Patch& p)
        {
            const auto x = play (p, 57, 0.5f, 0.2).l;
            double difference = 0.0;
            for (size_t i = 0; i < x.size(); ++i) difference = std::max (difference, (double) std::fabs (x[i] - reference[i]));
            return rms (reference) > 0.01 && difference < 1.0e-5;
        };
        const Patch square = patch (Wave::Pulse);
        CHECK (! isHalfPulse (square));
        const ModDest own = o < 2 ? ModDest::WidthA : ModDest::WidthB, other = o < 2 ? ModDest::WidthB : ModDest::WidthA;
        for (const ModDest dest : { own, ModDest::WidthAB })
            CHECK (isHalfPulse (Patch (square).connect (0, ModSource::Velocity, dest, -50.0f)));
        CHECK (! isHalfPulse (Patch (square).connect (0, ModSource::Velocity, other, -50.0f)));
        Patch turned = square;
        turned[oscWidthParam (o)] = -50.0f;
        CHECK (isHalfPulse (turned));
        CHECK (isHalfPulse (turned.connect (0, ModSource::Velocity, other, -50.0f)));
    }
}

TEST_CASE ("modulation: with Key Track at 100 % the cutoff keeps its distance to the note")
{
    Patch p;
    p[filterParam (0, FltType)] = (float) FilterType::LowPass;
    p[filterParam (0, FltSlope)] = 1.0f;
    p[filterParam (0, FltReso)] = 0.0f;
    p[filterParam (0, FltCutoff)] = 1280.0f;
    const double open = level (p, 69);
    p[filterParam (0, FltCutoff)] = 40.0f; // five octaves below: that is what the source adds at A4
    p.connect (0, ModSource::KeyTrack, ModDest::CutoffA, 100.0f);
    for (const int note : { 45, 57, 69, 81, 93 })
    {
        const double l = level (p, note) - open;
        INFO ("note %d: %+.2f dB", note, l);
        CHECK_NEAR (l, 0.0, 0.25);
    }
}

TEST_CASE ("modulation: the steps of the arpeggiator work as a gate while it is off")
{
    Patch p;
    p[filterParam (0, FltType)] = (float) FilterType::Bypass;
    p[mixerParam (MixPartA)] = 0.0f;
    p.connect (0, ModSource::StepVelocity, ModDest::MixAB, 100.0f);
    p[arpParam (ArpOn)] = 0.0f;
    p[arpParam (ArpSync)] = 0.0f;
    p[arpParam (ArpTimeMs)] = 100.0f;
    p[arpParam (ArpWrap)] = 4.0f;
    const int velocities[] { 127, 0, 64, 0 };
    for (int s = 0; s < 4; ++s) p[arpStepParam (s, StepVelocity)] = (float) velocities[s];
    const auto x = play (p, 57, 1.0f, 1.2).l;
    auto step = [&] (int i) { return rms (x, (size_t) (4800 * i + 100), 4600); };
    for (int s = 0; s < 12; ++s)
        CHECK_NEAR (step (s) / step (0), velocities[s % 4] / 127.0, 0.01);
}

TEST_CASE ("modulation: no zipper noise")
{
    // A sine, with a slow LFO on everything that changes its level, its place, its pitch or its colour
    INFO ("above 300 Hz beside the tone and its harmonics");
    for (const auto dest : { ModDest::VolumeA, ModDest::PanA, ModDest::PitchA, ModDest::PhaseA, ModDest::DetuneA, ModDest::CutoffA, ModDest::ResoA, ModDest::MixA, ModDest::WidthA })
        for (const auto rate : { 0.7f, 6.0f })
        {
            Patch p;
            p[oscParam (0, OscWave)] = (float) (dest == ModDest::WidthA ? Wave::Pulse : Wave::Sine);
            p[oscParam (0, OscVoices)] = dest == ModDest::DetuneA ? 2.0f : 1.0f;
            p[filterParam (0, FltType)] = (float) (dest == ModDest::CutoffA || dest == ModDest::ResoA ? FilterType::LowPass : FilterType::Bypass);
            p[filterParam (0, FltCutoff)] = 1500.0f;
            p[filterParam (0, FltReso)] = 40.0f;
            p[mixerParam (MixPartA)] = 60.0f;
            p[lfoParam (0, LfoWaveform)] = (float) LfoWave::Sine;
            p[lfoParam (0, LfoSync)] = 0.0f;
            p[lfoParam (0, LfoRate)] = rate;
            p[lfoParam (0, LfoGain)] = 100.0f;
            p[lfoParam (0, LfoDest1)] = (float) dest;
            p[lfoParam (0, LfoAmount1)] = dest == ModDest::PitchA || dest == ModDest::WidthA ? 10.0f : dest == ModDest::CutoffA ? 30.0f : 60.0f;
            const auto x = play (p, 84, 1.0f, 3.0).l;
            const double tone = 440.0 * std::exp2 (15.0 / 12.0), bin = kRate / (1 << 17);
            const auto db = spectrumDb (x, 6000, 1 << 17);
            const double loudest = *std::max_element (db.begin(), db.end());
            const size_t end = dest == ModDest::WidthA ? (size_t) (20000.0 / bin) : db.size(); // the highest harmonics of a pulse come and go
            double worst = -300.0;
            for (size_t i = 0; i < end; ++i)
            {
                const double f = (double) i * bin;
                if (f > 300.0 && std::fabs (f - tone * std::round (f / tone)) > 300.0) worst = std::max (worst, db[i] - loudest);
            }
            INFO ("destination %2d, %.1f Hz: %.0f dB", (int) dest, rate, worst);
            CHECK_LT (worst, -100.0);
        }
}

TEST_CASE ("modulation: LFOs that turn up themselves and everything else stay within limits")
{
    double loudest = 0.0;
    bool finite = true;
    for (int w = 0; w < (int) LfoWave::Count; ++w)
        for (const auto trigger : { LfoTrigger::Poly, LfoTrigger::Mono, LfoTrigger::Free })
            for (const float sign : { 1.0f, -1.0f })
                for (int d = 1; d < (int) ModDest::Count; ++d)
                {
                    Patch p;
                    p[filterParam (0, FltType)] = (float) FilterType::LowPass;
                    p[filterParam (0, FltReso)] = 100.0f;
                    p[filterCtrlParam (FcReso)] = 100.0f;
                    for (int l = 0; l < 2; ++l)
                    {
                        p[lfoParam (l, LfoWaveform)] = (float) w;
                        p[lfoParam (l, LfoTrig)] = (float) trigger;
                        p[lfoParam (l, LfoSync)] = 0.0f;
                        p[lfoParam (l, LfoRate)] = 40.0f;
                        p[lfoParam (l, LfoGain)] = 100.0f;
                        p[lfoParam (l, LfoOffset)] = 100.0f;
                        for (const int dest : { LfoDest1, LfoDest2 })
                            p[lfoParam (l, dest)] = (float) (l == 0 ? ModDest::Lfo1Gain : ModDest::Lfo2Gain);
                        for (const int amount : { LfoAmount1, LfoAmount2 }) p[lfoParam (l, amount)] = 100.0f;
                    }
                    for (int slot = 0; slot < kNumMiscSlots; ++slot)
                        p.connect (slot, slot % 2 == 0 ? ModSource::Lfo1 : ModSource::Lfo2, (ModDest) d, 100.0f * sign, (ModDest) d, 100.0f * sign);
                    const auto x = play (p, 57, 1.0f, 0.03);
                    finite = finite && allFinite (x.l) && allFinite (x.r);
                    loudest = std::max ({ loudest, peak (x.l), peak (x.r) });
                }
    INFO ("up to %.1f dBFS", toDb (loudest));
    CHECK (finite);
    CHECK_LT (toDb (loudest), 45.0);
}
