// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt
// Import of Sylenth1 presets, checked with files made up here. No real preset is needed or included.
#include "engine/Voice.h"
#include "support/MiniTest.h"
#include "support/SylenthFiles.h"

using namespace miguelo;
using namespace sylenthfiles;

namespace
{
std::string read (const Bytes& b, sy::File& f, const sy::Inflate& inflate = nullptr) { return sy::parse (b.data(), b.size(), inflate, f); }

struct Values
{
    std::array<float, (size_t) kNumParams> v {};
    explicit Values (const sy::Patch& p) { sy::toParameters (p, v.data()); }
    float operator[] (int i) const { return v[(size_t) i]; }
};
} // namespace

TEST_CASE ("sylenth: reads a preset and its name")
{
    auto p = blank ("BS F\xfc\x72 Elise"); // Latin-1
    p.raw[sy::FilterA + sy::FilterCutoff] = 0.625f;
    sy::File f;
    CHECK (read (fxp (chunkOf ({ p })), f).empty());
    CHECK (! f.isBank);
    REQUIRE (f.patches.size() == 1);
    CHECK (f.patches[0].name == "BS F\xc3\xbcr Elise"); // UTF-8
    CHECK (f.patches[0].raw == p.raw);
}

TEST_CASE ("sylenth: the header names a preset without a name")
{
    sy::File f;
    CHECK (read (fxp (chunkOf ({ blank ("") })), f).empty());
    REQUIRE (f.patches.size() == 1);
    CHECK (f.patches[0].name == "From header");
}

TEST_CASE ("sylenth: reads a bank in order and skips unused slots")
{
    std::vector<sy::Patch> all;
    for (int i = 0; i < 512; ++i) all.push_back (blank (i % 4 == 3 ? "Init" : "Sound " + std::to_string (i)));
    for (size_t i = 0; i < all.size(); ++i)
        if (all[i].name != "Init") all[i].raw[sy::MainVolume] = (float) i / 512.0f;
    all[7].raw[sy::MainVolume] = 0.123f; // somebody forgot to give this one a name
    all[2].name.clear();
    sy::File f;
    CHECK (read (fxb (chunkOf (all), 512), f).empty());
    CHECK (f.isBank);
    REQUIRE (f.patches.size() == 385);
    CHECK (f.patches[0].name == "Sound 0");
    CHECK (f.patches[2].name == "Init");
    CHECK (f.patches[6].name == "Init");
    CHECK_NEAR (f.patches[6].raw[sy::MainVolume], 0.123f, 1.0e-6f);
    CHECK (f.patches[384].name == "Sound 510");
    CHECK_NEAR (f.patches[384].raw[sy::MainVolume], 510.0f / 512.0f, 1.0e-6f);
}

TEST_CASE ("sylenth: reads files of old versions, which lack the EQ mode and the counts")
{
    for (const size_t name : { (size_t) 0, (size_t) 24, (size_t) 36 })
    {
        std::vector<sy::Patch> all { blank ("PD One"), blank ("PD Two"), blank ("PD Three") };
        for (auto& p : all) p.raw[sy::SelectedPart] = 1.0f;
        sy::File f;
        CHECK (read (fxb (chunkOf (all, 2011, sy::kNumValues - 1, name), 3), f).empty());
        REQUIRE (f.patches.size() == 3);
        CHECK (f.patches[2].name == (name == 0 ? "Sound 3" : "PD Three"));
        CHECK (f.patches[2].raw == all[2].raw);
    }
    sy::File f;
    CHECK (read (fxp (chunkOf ({ blank ("") }, 2011, sy::kNumValues - 1, 0)), f).empty());
    REQUIRE (f.patches.size() == 1);
    CHECK (f.patches[0].name == "From header");
}

TEST_CASE ("sylenth: reads packed files")
{
    const auto plain = chunkOf ({ blank ("LD Packed") });
    // stands for zlib: the "stream" is a zlib header and the number of the real data
    const sy::Inflate inflate = [&plain] (const uint8_t* d, size_t n) { return n >= 3 && d[2] == 42 ? plain : Bytes(); };
    for (const bool afterTag : { false, true })
    {
        Bytes chunk;
        if (afterTag) { text (chunk, "1lys", 4); little (chunk, 3050); }
        for (const int c : { 0x78, 0x9c, 42, 1, 2, 3 }) chunk.push_back ((uint8_t) c);
        chunk.resize (400);
        sy::File f;
        CHECK (read (fxp (chunk), f, inflate).empty());
        REQUIRE (f.patches.size() == 1);
        CHECK (f.patches[0].name == "LD Packed");
        CHECK (! read (fxp (chunk), f, [] (const uint8_t*, size_t) { return Bytes(); }).empty());
        CHECK (! read (fxp (chunk), f).empty());
    }
}

TEST_CASE ("sylenth: refuses what it cannot read, and says why")
{
    sy::File f;
    const auto chunk = chunkOf ({ blank ("X") });
    CHECK (read (fxp (chunk, "X", "Mass"), f).find ("another synth") != std::string::npos);
    CHECK (! read (fxp (chunk, "X", "syl1", "FxCk"), f).empty());
    CHECK (! read ({}, f).empty());
    CHECK (! read (Bytes (2000, 0x41), f).empty());
    CHECK (f.patches.empty());
}

TEST_CASE ("import: values that a newer version has added at the end are skipped")
{
    std::vector<sy::Patch> all { blank ("PD One"), blank ("PD Two"), blank ("PD Three") };
    for (auto& p : all) // the knobs are where no switch and no list can be
    {
        auto turn = [&p] (int from, int to) { for (int i = from; i < to; ++i) p.raw[(size_t) i] = 0.37f; };
        turn (0, sy::OscA1);
        turn (sy::PhaserCenter, sy::StepHolds);
        turn (sy::StepTransposes, sy::ArpOn);
        for (const int q : { sy::OscDetunes, sy::OscFines, sy::OscPans, sy::OscPhases, sy::OscStereos, sy::OscVolumes })
            for (int o = 0; o < 4; ++o) p.raw[(size_t) (sy::OscA1 + sy::kNumOscValues * o + q)] = 0.37f;
    }
    all[2].raw[sy::MainVolume] = 0.9f;

    sy::File f;
    CHECK (read (fxb (chunkOf (all), 3), f).empty() && ! f.isNewer);
    for (const size_t more : { 1, 2, 9, 36, 243, 1000 })
    {
        auto bank = chunkOf (all, 9999, sy::kNumValues + more);
        CHECK (read (fxb (bank, 3), f).empty() && f.isNewer);
        REQUIRE (f.patches.size() == 3);
        for (size_t i = 0; i < 3; ++i) CHECK (f.patches[i].name == all[i].name && f.patches[i].raw == all[i].raw);

        CHECK (read (fxp (chunkOf ({ all[1] }, 9999, sy::kNumValues + more)), f).empty() && f.isNewer);
        REQUIRE (f.patches.size() == 1);
        CHECK (f.patches[0].name == "PD Two" && f.patches[0].raw == all[1].raw);

        ++bank[12]; // the number of values in the header
        CHECK (! read (fxb (bank, 3), f).empty());
    }

    // Something new in the middle moves everything else
    auto bank = chunkOf (all);
    bank[12] = (uint8_t) (sy::kNumValues + 1);
    for (size_t i = all.size(); i-- > 0;) bank.insert (bank.begin() + (std::ptrdiff_t) (20 + i * (4 * sy::kNumValues + 36) + 4 * sy::ArpGate), 4, (uint8_t) 0);
    CHECK (! read (fxb (bank, 3), f).empty());
}

TEST_CASE ("import: the lists of a file keep their entries, however long ours become")
{
    struct List { int raw, entries, param; };
    const List lists[] { { sy::ArpMode, 10, arpParam (ArpModeSel) }, { sy::ArpVelocity, 5, arpParam (ArpVelocityMode) }, { sy::ArpTime, 19, arpParam (ArpDivision) },
                         { sy::DistType, 5, distParam (DistTypeSel) }, { sy::PhaserLfoRate, 36, phaserParam (PhsDivision) },
                         { sy::Lfo1 + sy::LfoRates, 36, lfoParam (0, LfoDivision) }, { sy::Lfo2 + sy::LfoRates, 36, lfoParam (1, LfoDivision) } };
    for (const auto& l : lists)
        for (int i = 0; i < l.entries; ++i)
        {
            auto p = blank ("List");
            p.raw[(size_t) l.raw] = (float) i / (float) (l.entries - 1);
            CHECK (Values (p)[l.param] == (float) i);
        }
}

TEST_CASE ("import: what a file knows nothing about stays as in the Init patch")
{
    std::array<float, (size_t) kNumParams> init;
    getDefaultValues (init.data());
    Rng rng;
    for (int round = 0; round < 20; ++round)
    {
        auto p = blank ("Anything");
        for (auto& x : p.raw) x = rng.next01();
        const Values v (p);
        for (int o = 0; o < kNumOscillators; ++o) CHECK (v[oscWidthParam (o)] == 0.0f);
        for (const int i : { kArpSwingParam, kAmpLinkParam }) CHECK (v[i] == init[(size_t) i]);
    }
}

TEST_CASE ("sylenth: damaged files never crash and never yield values out of range")
{
    Rng rng;
    std::vector<sy::Patch> all;
    for (int i = 0; i < 6; ++i) all.push_back (blank ("Sound " + std::to_string (i)));
    const Bytes files[] { fxp (chunkOf ({ all[0] })), fxb (chunkOf (all), 6), fxb (chunkOf (all, 2011, sy::kNumValues - 1, 24), 6), chunkOf (all),
                          fxb (chunkOf (all, 9999, sy::kNumValues + 5), 6) };
    const sy::Inflate inflate = [] (const uint8_t* d, size_t n) { return Bytes (d, d + n); };
    bool inRange = true;
    for (int round = 0; round < 4000; ++round)
    {
        Bytes b = files[(size_t) round % std::size (files)];
        if (round % 3 != 0) b.resize (rng.nextU32() % (b.size() + 1));
        for (uint32_t k = rng.nextU32() % 12; k > 0 && ! b.empty(); --k)
        {
            const bool header = rng.nextU32() % 2 == 0;
            b[rng.nextU32() % (header ? std::min<size_t> (200, b.size()) : b.size())] = (uint8_t) rng.nextU32();
        }
        sy::File f;
        const auto error = read (b, f, round % 5 == 0 ? inflate : sy::Inflate());
        inRange = inRange && (error.empty() != f.patches.empty());
        for (const auto& p : f.patches)
        {
            for (const float x : p.raw) inRange = inRange && x >= 0.0f && x <= 1.0f;
            const Values v (p);
            for (int i = 0; i < kNumParams; ++i) inRange = inRange && std::isfinite (v[i]) && v[i] >= paramInfo (i).min && v[i] <= paramInfo (i).max;
        }
    }
    CHECK (inRange);
}

TEST_CASE ("sylenth: oscillators and filters")
{
    auto p = blank ("X");
    auto osc = [&p] (int o, int q) -> float& { return p.raw[(size_t) (sy::OscA1 + sy::kNumOscValues * o + q)]; };
    osc (2, sy::OscWaves) = 4.0f / 7.0f;            // half pulse
    osc (2, sy::OscVoiceCounts) = 0.75f;
    osc (2, sy::OscOctaves) = 1.0f / 6.0f;
    osc (2, sy::OscNotes) = 12.0f / 14.0f;
    osc (2, sy::OscFines) = 0.6f;
    osc (2, sy::OscPans) = 0.25f;
    osc (2, sy::OscPhases) = 0.5f;
    osc (2, sy::OscInverted) = 1.0f;
    p.raw[sy::FilterA + sy::FilterTypes] = 1.0f / 3.0f;
    p.raw[sy::FilterA + sy::FilterInputs] = 0.5f;
    p.raw[sy::FilterB + sy::FilterTypes] = 1.0f;
    p.raw[sy::FilterB + sy::FilterInputs] = 1.0f;
    p.raw[sy::FilterB + sy::FilterSlope] = 1.0f;
    p.raw[sy::FilterA + sy::FilterCutoff] = 0.5f;
    p.raw[sy::FilterB + sy::FilterCutoff] = 0.4f;
    p.raw[sy::CtrlCutoff] = 0.5f;
    p.raw[sy::CtrlReso] = 0.3f;

    const Values v (p);
    CHECK ((Wave) (int) v[oscParam (2, OscWave)] == Wave::HalfPulse);
    CHECK_NEAR (v[oscParam (2, OscVoices)], 6.0f, 0.0f);
    CHECK_NEAR (v[oscParam (2, OscOctave)], -2.0f, 0.0f);
    CHECK_NEAR (v[oscParam (2, OscNote)], 5.0f, 0.0f);
    CHECK_NEAR (v[oscParam (2, OscFine)], 20.0f, 1.0e-3f);
    CHECK_NEAR (v[oscParam (2, OscPan)], -50.0f, 1.0e-3f);
    CHECK_NEAR (v[oscParam (2, OscPhase)], 180.0f, 1.0e-3f);
    CHECK_NEAR (v[oscParam (2, OscInvert)], 1.0f, 0.0f);
    CHECK_NEAR (v[oscParam (0, OscVoices)], 0.0f, 0.0f);

    CHECK ((FilterType) (int) v[filterParam (0, FltType)] == FilterType::LowPass);
    CHECK ((FilterInput) (int) v[filterParam (0, FltInput)] == FilterInput::Both);
    CHECK_NEAR (v[filterParam (0, FltSlope)], 1.0f, 0.0f);
    CHECK ((FilterType) (int) v[filterParam (1, FltType)] == FilterType::HighPass);
    CHECK ((FilterInput) (int) v[filterParam (1, FltInput)] == FilterInput::None);
    CHECK_NEAR (v[filterParam (1, FltSlope)], 0.0f, 0.0f);
    CHECK_NEAR (v[filterParam (0, FltCutoff)], 1661.0f, 5.0f);
    CHECK_NEAR (v[filterCtrlParam (FcCutoff)], 0.0f, 1.0e-3f);
    CHECK_NEAR (v[filterCtrlParam (FcReso)], 30.0f, 1.0e-3f);

    // The filter tracks the keyboard from A-1 there: the note A-1 itself must keep its cutoff
    p.raw[sy::CtrlKeytrack] = 1.0f;
    const Values tracked (p);
    CHECK_NEAR (tracked[filterParam (1, FltCutoff)] * std::exp2 ((9.0f - 60.0f) / 12.0f) / v[filterParam (1, FltCutoff)], 1.0f, 1.0e-3f);
}

TEST_CASE ("sylenth: lists and tempo-synced times")
{
    auto p = blank ("X");
    p.raw[sy::SyncOn] = 1.0f;
    p.raw[sy::DelayTimeL] = 12.0f / 15.0f;
    p.raw[sy::DelayTimeR] = 1.0f;
    p.raw[sy::ArpTime] = 12.0f / 18.0f;
    p.raw[sy::Lfo1 + sy::LfoRates] = 16.0f / 35.0f;
    p.raw[sy::Lfo1 + sy::LfoWaves] = 0.9f;
    p.raw[sy::Lfo2 + sy::LfoIsFree] = 1.0f;
    p.raw[sy::Lfo2 + sy::LfoWaves] = 1.0f;
    p.raw[sy::PhaserLfoRate] = 7.0f / 35.0f;
    p.raw[sy::ArpMode] = 8.0f / 9.0f;
    p.raw[sy::PortaMode] = 0.0f;
    p.raw[sy::BendRange] = 11.0f / 23.0f;

    const Values v (p);
    auto name = [&v] (int i) { return valueToText (paramInfo (i), v[i]); };
    CHECK (name (delayParam (DlyDivL)) == "1/4");
    CHECK (name (delayParam (DlyDivR)) == "1/2");
    CHECK (name (arpParam (ArpDivision)) == "1/16");
    CHECK (name (arpParam (ArpModeSel)) == "Step Seq");
    CHECK (name (lfoParam (0, LfoDivision)) == "1/4");
    CHECK (name (lfoParam (0, LfoWaveform)) == "S&H");
    CHECK (name (lfoParam (0, LfoTrig)) == "Poly");
    CHECK (name (lfoParam (0, LfoSync)) == "On");
    CHECK (name (lfoParam (1, LfoWaveform)) == "Random");
    CHECK (name (lfoParam (1, LfoTrig)) == "Free");
    CHECK (name (lfoParam (1, LfoSync)) == "Off");
    CHECK (name (phaserParam (PhsDivision)) == "2/1");
    CHECK (name (globalParam (GloPortaMode)) == "Slide");
    CHECK_NEAR (v[globalParam (GloBendRange)], 12.0f, 0.0f);
}

TEST_CASE ("sylenth: delay and reverb")
{
    auto p = blank ("X");
    p.raw[sy::DelayLowCut] = 0.0f;
    p.raw[sy::DelayHighCut] = 0.0f;
    const Values open (p);
    CHECK_NEAR (open[delayParam (DlyLowCut)], 2.42f, 0.01f);
    CHECK (open[delayParam (DlyHighCut)] == paramInfo (delayParam (DlyHighCut)).max);

    p.raw[sy::DelayLowCut] = 1.0f;
    p.raw[sy::DelayHighCut] = 1.0f;
    p.raw[sy::DelayFeedback] = 1.0f;
    p.raw[sy::DelaySmear] = 0.3f;
    p.raw[sy::DelayMix] = 0.4f;
    p.raw[sy::ReverbSize] = 0.7f;
    p.raw[sy::ReverbDamp] = 0.2f;
    p.raw[sy::ReverbPredelay] = 0.25f;
    p.raw[sy::ReverbMix] = 0.6f;
    const Values v (p);
    CHECK_NEAR (v[delayParam (DlyLowCut)], 19860.0f, 60.0f);
    CHECK_NEAR (v[delayParam (DlyHighCut)], 110.0f, 0.5f);
    CHECK_NEAR (v[delayParam (DlyFeedback)], 100.0f, 0.0f);
    CHECK_NEAR (v[delayParam (DlySmear)], 30.0f, 1.0e-3f);
    CHECK_NEAR (v[delayParam (DlyMix)], 40.0f, 1.0e-3f);
    CHECK_NEAR (v[reverbParam (RevSize)], 70.0f, 1.0e-3f);
    CHECK_NEAR (v[reverbParam (RevDamp)], 20.0f, 1.0e-3f);
    CHECK_NEAR (v[reverbParam (RevPredelay)], 50.0f, 1.0e-3f);
    CHECK_NEAR (v[reverbParam (RevMix)], 60.0f, 1.0e-3f);
}

TEST_CASE ("sylenth: chorus and compressor")
{
    auto p = blank ("X");
    p.raw[sy::ChorusRate] = 0.5f;
    p.raw[sy::CompThreshold] = 0.0f;
    const Values v (p);
    CHECK_NEAR (v[chorusParam (ChoRate)], 0.6077f, 1.0e-3f);
    CHECK_NEAR (v[compParam (CmpThreshold)], 0.0f, 1.0e-3f);
    p.raw[sy::ChorusRate] = 1.0f;
    p.raw[sy::CompThreshold] = 2.0f / 3.0f;
    const Values w (p);
    CHECK_NEAR (w[chorusParam (ChoRate)], 27.5f, 0.02f);
    CHECK_NEAR (w[compParam (CmpThreshold)], -20.0f, 1.0e-3f); // the more, the denser
}

TEST_CASE ("sylenth: modulation keeps its depth")
{
    auto p = blank ("X");
    p.raw[sy::EnvLfoDests] = 6.0f / 32.0f;          // mod env 1 -> pitch A+B
    p.raw[sy::EnvLfoAmounts] = 0.55f;               // +1 of 10: one octave
    p.raw[sy::EnvLfoDests + 4] = 13.0f / 32.0f;     // LFO 1 -> cutoff A
    p.raw[sy::EnvLfoAmounts + 4] = 0.25f;
    p.raw[sy::MiscSlots + 3 * 2 + 2] = 11.0f / 11.0f; // third slot: step velocity
    p.raw[sy::MiscDests + 2 * 2 + 1] = 19.0f / 32.0f; // its second destination: phaser
    p.raw[sy::MiscSlots + 3 * 2 + 1] = 1.0f;

    const Values v (p);
    CHECK ((ModDest) (int) v[modEnvParam (0, MenvDest1)] == ModDest::PitchAB);
    CHECK_NEAR (pitchModSemitones (0.01f * v[modEnvParam (0, MenvAmount1)]), 12.0f, 0.01f);
    CHECK ((ModDest) (int) v[lfoParam (0, LfoDest1)] == ModDest::CutoffA);
    CHECK_NEAR (v[lfoParam (0, LfoAmount1)], -50.0f, 1.0e-3f);
    CHECK ((ModSource) (int) v[miscParam (2, MiscSource)] == ModSource::StepVelocity);
    CHECK ((ModDest) (int) v[miscParam (2, MiscDest2)] == ModDest::PhaserFreq);
    CHECK_NEAR (v[miscParam (2, MiscAmount2)], 100.0f, 1.0e-3f);
    CHECK ((ModDest) (int) v[miscParam (2, MiscDest1)] == ModDest::None);

    p.raw[sy::MiscDests + 2 * 2 + 1] = 27.0f / 32.0f; // the distortion's amount, which stays where it is
    CHECK ((ModDest) (int) Values (p)[miscParam (2, MiscDest2)] == ModDest::None);
}

TEST_CASE ("sylenth: phaser and chorus keep their range")
{
    auto p = blank ("X");
    p.raw[sy::PhaserCenter] = 0.5f;
    p.raw[sy::PhaserSpread] = 0.3f;
    p.raw[sy::PhaserOffset] = 0.25f;
    p.raw[sy::PhaserLfoGain] = 0.2f;
    p.raw[sy::ChorusDelay] = 0.5f;
    p.raw[sy::ChorusRate] = 0.0f;
    p.raw[sy::ChorusDepth] = 0.6f;
    p.raw[sy::ChorusMode] = 1.0f;
    const Values v (p);
    CHECK_NEAR (v[phaserParam (PhsFreq)], 480.0f, 0.1f);
    CHECK_NEAR (v[phaserParam (PhsSpread)], 30.0f, 1.0e-3f);
    CHECK_NEAR (v[phaserParam (PhsOffset)], -50.0f, 1.0e-3f);
    CHECK_NEAR (v[phaserParam (PhsGain)], 20.0f, 1.0e-3f);
    CHECK_NEAR (v[chorusParam (ChoDelay)], 20.5f, 1.0e-3f);
    CHECK_NEAR (v[chorusParam (ChoRate)], 27.5f / 2048.0f, 1.0e-5f);
    CHECK_NEAR (v[chorusParam (ChoDepth)], 60.0f, 1.0e-3f);
    CHECK_NEAR (v[chorusParam (ChoDual)], 1.0f, 0.0f);

    // A tenth of the knob is a factor of e^2, from one end to the other
    for (float knob : { 0.0f, 0.1f, 0.6f, 1.0f })
    {
        p.raw[sy::PhaserCenter] = knob;
        CHECK_NEAR (Values (p)[phaserParam (PhsFreq)] / (480.0f * std::exp (20.0f * (knob - 0.5f))), 1.0f, 1.0e-3f);
    }
}

TEST_CASE ("sylenth: a preset saved with Solo on only plays the selected part")
{
    auto p = blank ("X");
    p.raw[sy::MixA] = p.raw[sy::MixB] = 0.7f;
    CHECK_NEAR (Values (p)[mixerParam (MixPartB)], 70.0f, 1.0e-3f);
    p.raw[sy::SoloOn] = 1.0f;
    CHECK_NEAR (Values (p)[mixerParam (MixPartA)], 70.0f, 1.0e-3f);
    CHECK_NEAR (Values (p)[mixerParam (MixPartB)], 0.0f, 0.0f);
    p.raw[sy::SelectedPart] = 1.0f;
    CHECK_NEAR (Values (p)[mixerParam (MixPartA)], 0.0f, 0.0f);
    CHECK_NEAR (Values (p)[mixerParam (MixPartB)], 70.0f, 1.0e-3f);
}

TEST_CASE ("sylenth: one unit of a modulation is an octave, of the pitch as of the cutoff")
{
    auto p = blank ("X");
    p.raw[sy::EnvLfoDests] = 6.0f / 32.0f;      // mod env 1 -> pitch A+B
    p.raw[sy::EnvLfoAmounts] = 0.55f;           // +1 of 10
    p.raw[sy::EnvLfoDests + 4] = 13.0f / 32.0f; // LFO 1 -> cutoff A
    p.raw[sy::EnvLfoAmounts + 4] = 0.25f;       // -5 of 10

    const Values v (p);
    PatchSettings s;
    s.decode (v.v.data());
    auto semitones = [&s] (ModDest d)
    {
        for (int i = 0; i < s.numRoutes; ++i)
            if (s.routes[(size_t) i].dest == d) return s.routes[(size_t) i].amount;
        return 0.0f;
    };
    CHECK_NEAR (semitones (ModDest::PitchA), 12.0f, 0.01f);
    CHECK_NEAR (semitones (ModDest::PitchB), 12.0f, 0.01f);
    CHECK_NEAR (semitones (ModDest::CutoffA), -60.0f, 1.0e-3f);
}

TEST_CASE ("sylenth: volumes keep their proportion, 10 dB down")
{
    for (const float volume : { 0.0f, 0.1f, 0.5f, 1.0f })
    {
        auto p = blank ("X");
        p.raw[sy::MainVolume] = volume;
        CHECK_NEAR (mainGain (Values (p)[mixerParam (MixMain)]), 0.316f * volume, 1.0e-4f);
    }
}

TEST_CASE ("sylenth: categories from the usual names")
{
    const char* cases[][2] { { "BS Fat One", "Bass" }, { "LD-Trance", "Lead" }, { "01 PL Bright", "Pluck" }, { "Hello PL", "User" }, { "Hyper Pluck 2", "Pluck" }, { "Warm Pad", "Pad" },
                             { "ARP Runner", "Arp" }, { "Plain", "User" }, { "Church Organ", "Keys" }, { "Basement", "User" }, { "", "User" }, { "SFX Laser", "FX" } };
    for (const auto& c : cases) CHECK (sy::guessCategory (c[0]) == c[1]);
}
