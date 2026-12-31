// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt

#include "SylenthPreset.h"

#include <cctype>
#include <cstring>
#include <map>

namespace miguelo::sylenth
{
namespace
{

//==============================================================================
// What the numbers in a file mean, x = 0..1

float envelopeMs (float x)    { return 0.5f + 30000.0f * (std::pow (1024.0f, x) - 1.0f) / 1023.0f; }
float portamentoMs (float x)  { return 10000.0f * (std::pow (1024.0f, x) - 1.0f) / 1023.0f; }
float lfoHz (float x)         { return 0.04167f * std::pow (4608.0f, x); }
float chorusHz (float x)      { return 27.5f * std::exp2 (11.0f * x - 11.0f); }
float arpStepMs (float x)     { return 2000.0f * std::pow (64.0f, -x); }
float delayMs (float x)       { return 31.25f * std::pow (32.0f, x); }
// The delay's filters lose 3 dB at the frequency of their knob here. That is 3/4 (low cut) and 4/3 (high cut) of what the
// formulas of AudioVSTToolbox give
float delayLowCutHz (float x) { return 0.75f * 3.2328f * std::exp (9.0109f * x); }
float delayHighCutHz (float x) { return 4.0f / 3.0f * 21120.0f * std::exp (-5.545f * x); }
float compressorRatio (float x) { return 1.0f / (1.0f - 0.99f * x); }
/** 480 Hz in the middle, and a factor of e^10 to either side. */
float phaserHz (float x)
{
    constexpr float low = 480.0f / 22026.466f, high = 480.0f * 22026.466f;
    return low * std::pow (high / low, x);
}

/** The two cutoff values of a file add up; the second one is taken to be in the middle. Key tracking counts from the note
    A-1 in a file and from C3 here, 51 semitones higher. */
float cutoffHz (float x, float keytrack)
{
    return 0.064749088f * std::exp (10.152717f * (x + 0.5f)) * std::exp2 (keytrack * 51.0f / 12.0f);
}

/** A file stores pitch amounts in proportion to the pitch; the knob here is quadratic. */
float pitchAmount (float a) { return std::copysign (std::sqrt (std::fabs (a)), a); }

//==============================================================================
// Choice lists, translated to ours

constexpr Wave kWaves[] { Wave::Sine, Wave::Saw, Wave::Triangle, Wave::Pulse, Wave::HalfPulse, Wave::QuarterPulse, Wave::TriSaw, Wave::Noise };
constexpr LfoWave kLfoWaves[] { LfoWave::Sine, LfoWave::Saw, LfoWave::Ramp, LfoWave::Triangle, LfoWave::Pulse, LfoWave::HalfPulse, LfoWave::QuarterPulse,
                                LfoWave::TriSaw, LfoWave::Lorenz, LfoWave::SampleHold, LfoWave::Random };
constexpr ModSource kSources[] { ModSource::None, ModSource::Velocity, ModSource::ModWheel, ModSource::KeyTrack, ModSource::AmpEnvA, ModSource::AmpEnvB,
                                 ModSource::ModEnv1, ModSource::ModEnv2, ModSource::Lfo1, ModSource::Lfo2, ModSource::Aftertouch, ModSource::StepVelocity };
constexpr ModDest kDests[] { ModDest::None, ModDest::VolumeA, ModDest::VolumeB, ModDest::VolumeAB, ModDest::PitchA, ModDest::PitchB, ModDest::PitchAB,
                             ModDest::PhaseA, ModDest::PhaseB, ModDest::PhaseAB, ModDest::PanA, ModDest::PanB, ModDest::PanAB,
                             ModDest::CutoffA, ModDest::CutoffB, ModDest::CutoffAB, ModDest::ResoA, ModDest::ResoB, ModDest::ResoAB,
                             ModDest::PhaserFreq, ModDest::MixA, ModDest::MixB, ModDest::MixAB,
                             ModDest::Lfo1Rate, ModDest::Lfo1Gain, ModDest::Lfo2Rate, ModDest::Lfo2Gain,
                             ModDest::None }; // the amount of the distortion is not translated as a destination
constexpr int kDestSteps = 32; // a file stores the place in the list in steps of 1/32

/** Position in a list of count entries spread evenly over the knob. */
int choice (float x, int count) { return std::clamp ((int) std::lround (x * (float) (count - 1)), 0, count - 1); }

template <typename T, size_t count>
T pick (const T (&list)[count], float x) { return list[choice (x, (int) count)]; }

/** How long the lists of a file are, and how much of everything it holds. That never changes, while this synth may grow. */
constexpr int kFileOscillators = 4, kFileParts = 2, kFileSteps = 16, kFileSlots = 4;
constexpr int kFileArpModes = 10, kFileArpVelocities = 5, kFileDistTypes = 5, kFileStepDivisions = 19, kFileTempoDivisions = 36;
static_assert (kFileOscillators <= kNumOscillators && kFileParts <= kNumParts && kFileSteps <= kNumArpSteps && kFileSlots <= kNumMiscSlots
               && kFileArpModes <= (int) miguelo::ArpMode::Count && kFileArpVelocities <= (int) miguelo::ArpVelocity::Count
               && kFileDistTypes <= (int) miguelo::DistType::Count && kFileStepDivisions <= kNumStepDivisions && kFileTempoDivisions <= kNumTempoDivisions);

ModDest destination (float x)
{
    const auto i = (size_t) std::lround (x * (float) kDestSteps);
    return i < std::size (kDests) ? kDests[i] : ModDest::None;
}

//==============================================================================
// File layout. The container is big-endian, what is inside little-endian.

uint32_t bigEndian (const uint8_t* p)    { return (uint32_t) p[0] << 24 | (uint32_t) p[1] << 16 | (uint32_t) p[2] << 8 | p[3]; }
uint32_t littleEndian (const uint8_t* p) { return (uint32_t) p[3] << 24 | (uint32_t) p[2] << 16 | (uint32_t) p[1] << 8 | p[0]; }

bool hasTag (const uint8_t* p, const char* tag) { return std::memcmp (p, tag, 4) == 0; }

constexpr const char* kChunkTag = "1lys";
constexpr size_t kChunkHeader = 20, kNameLength = 36, kOldestValues = kNumValues - 1;
constexpr size_t kMaxPresets = 4096, kMaxValues = 4096;

float readValue (const uint8_t* p)
{
    const uint32_t bits = littleEndian (p);
    float x;
    std::memcpy (&x, &bits, 4);
    return std::isfinite (x) ? x : -1.0f; // out of range on purpose
}

/** Whether a record starts here. Switches and lists only take certain positions, which gives away one
    that is read from the wrong place, and the last value is a switch, not the beginning of a name. */
bool looksRight (const uint8_t* record, size_t numValues)
{
    int good = 0, total = 0;
    auto expect = [&] (int index, int steps)
    {
        const float x = readValue (record + 4 * index), position = x * (float) steps;
        ++total;
        if (x >= 0.0f && x <= 1.0f && std::fabs (position - std::round (position)) < 0.02f) ++good;
    };
    for (int o = 0; o < kFileOscillators; ++o)
    {
        const int base = OscA1 + kNumOscValues * o;
        expect (base + OscVoiceCounts, 8);
        expect (base + OscWaves, 7);
        expect (base + OscOctaves, 6);
        expect (base + OscNotes, 14);
        expect (base + OscRetrigs, 1);
        expect (base + OscInverted, 1);
    }
    for (int s = 0; s < kFileSteps; ++s) expect (StepHolds + s, 1);
    for (int i = ArpOn; i < EnvLfoDests; ++i) expect (i, 1);
    for (int i = EnvLfoDests; i < SelectedPart; ++i) expect (i, kDestSteps);
    if (10 * good < 9 * total) return false;

    good = 0;
    if (numValues >= kNumValues) expect (EqTwoPole, 1); else good = 1;
    return good == 1;
}

std::string latin1ToUtf8 (const uint8_t* p, size_t length)
{
    std::string s;
    for (size_t i = 0; i < length && p[i] != 0; ++i)
    {
        if (p[i] < 0x20) continue;
        if (p[i] < 0x80) s += (char) p[i];
        else
        {
            s += (char) (0xc0 | p[i] >> 6);
            s += (char) (0x80 | (p[i] & 0x3f));
        }
    }
    const auto first = s.find_first_not_of (' '), last = s.find_last_not_of (' ');
    return first == std::string::npos ? std::string() : s.substr (first, last - first + 1);
}

/** Size of the parts of a record. */
struct Layout { size_t numValues, nameLength; size_t size() const { return 4 * numValues + nameLength; } };

/** chunk starts with the tag. */
std::string readChunk (const uint8_t* chunk, size_t size, const std::string& presetName, File& dest)
{
    if (size < kChunkHeader + 4 * kOldestValues) return "The file is cut off.";
    const uint8_t* const body = chunk + kChunkHeader;
    const size_t bodySize = size - kChunkHeader;

    // Since version 2.2 the header tells how many presets and values there are. In older files the records
    // have to divide what follows evenly, and both the first and the last one have to look right.
    Layout layout { littleEndian (chunk + 12), kNameLength };
    size_t count = std::clamp<size_t> (littleEndian (chunk + 8), 1, kMaxPresets);
    bool isKnown = (layout.numValues == kNumValues || layout.numValues == kOldestValues)
                && 4 * layout.numValues <= bodySize && looksRight (body, layout.numValues);
    if (! isKnown)
    {
        const Layout header = layout;
        for (const size_t values : { (size_t) kNumValues, kOldestValues })
            for (const size_t name : { kNameLength, (size_t) 32, (size_t) 28, (size_t) 24, (size_t) 0 })
                if (const Layout l { values, name }; ! isKnown && bodySize >= l.size() && bodySize % l.size() == 0
                                                     && looksRight (body, values) && looksRight (body + bodySize - l.size(), values))
                {
                    layout = l;
                    count = std::min (bodySize / l.size(), kMaxPresets);
                    isKnown = true;
                }

        // A newer version may have added values at the end of each record. What we know has to be where the header says
        const size_t last = (count - 1) * header.size();
        if (! isKnown && header.numValues > kNumValues && header.numValues <= kMaxValues && last + 4 * header.numValues <= bodySize)
            dest.isNewer = isKnown = looksRight (body, header.numValues) && looksRight (body + last, header.numValues);
        if (! isKnown) return "This version of the Sylenth1 format is not known.";
    }

    for (size_t i = 0; i < count; ++i)
    {
        const size_t start = i * layout.size(), nameStart = start + 4 * layout.numValues;
        if (nameStart > bodySize) break; // cut off
        if (! looksRight (body + start, layout.numValues)) continue;

        Patch p;
        for (size_t v = 0; v < std::min (layout.numValues, p.raw.size()); ++v) p.raw[v] = std::clamp (readValue (body + start + 4 * v), 0.0f, 1.0f);
        p.name = latin1ToUtf8 (body + nameStart, std::min (layout.nameLength, bodySize - nameStart));
        if (dest.isBank && layout.nameLength > 0 && p.name.empty()) p.name = "Init";
        if (p.name.empty()) p.name = dest.isBank || presetName.empty() ? "Sound " + std::to_string (i + 1) : presetName;
        dest.patches.push_back (std::move (p));
    }
    if (dest.isBank && layout.nameLength > 0)
    {
        // Unused slots are called "Init" and sound alike. One that sounds like no other is somebody's work.
        // Somebody who only looked at it may have left the wheels or the switch between the parts elsewhere.
        auto soundOf = [] (const Patch& p) { auto raw = p.raw; raw[ModWheel] = raw[PitchBend] = raw[SelectedPart] = 0.0f; return raw; };
        std::map<std::array<float, kNumValues>, int> copies;
        for (const auto& p : dest.patches) ++copies[soundOf (p)];
        std::erase_if (dest.patches, [&] (const Patch& p) { return p.name == "Init" && copies[soundOf (p)] > 1; });
    }
    return dest.patches.empty() ? "There are no presets in this file." : "";
}

/** Some versions pack everything, or everything after the tag and the version, with zlib. */
std::vector<uint8_t> unpack (const uint8_t* chunk, size_t size, const Inflate& inflate)
{
    for (size_t start = 0; start + 2 < std::min<size_t> (size, 64); ++start)
        if (chunk[start] == 0x78 && (chunk[start] * 256 + chunk[start + 1]) % 31 == 0)
            if (auto data = inflate (chunk + start, size - start); data.size() > kChunkHeader && hasTag (data.data(), kChunkTag))
                return data;
    return {};
}

} // namespace

//==============================================================================
std::string parse (const uint8_t* data, size_t size, const Inflate& inflate, File& dest)
{
    dest = {};
    const uint8_t* chunk = data;
    size_t chunkSize = size;
    std::string presetName;

    if (size >= 28 && hasTag (data, "CcnK"))
    {
        if (! hasTag (data + 16, "syl1")) return "This is a preset of another synth, not of Sylenth1.";

        const uint8_t* magic = data + 8;
        dest.isBank = hasTag (magic, "FBCh");
        if (! dest.isBank && ! hasTag (magic, "FPCh")) return "This kind of preset file is not supported.";

        const size_t header = dest.isBank ? 160 : 60;
        if (size <= header) return "The file is cut off.";
        if (! dest.isBank) presetName = latin1ToUtf8 (data + 28, 28);
        chunk = data + header;
        chunkSize = std::min<size_t> (bigEndian (chunk - 4), size - header);
    }

    std::vector<uint8_t> unpacked;
    const bool isPlain = chunkSize >= kChunkHeader + 4 * kOldestValues && hasTag (chunk, kChunkTag) && looksRight (chunk + kChunkHeader, kOldestValues);
    if (! isPlain && inflate != nullptr)
    {
        unpacked = unpack (chunk, chunkSize, inflate);
        if (! unpacked.empty())
        {
            chunk = unpacked.data();
            chunkSize = unpacked.size();
        }
    }
    if (chunkSize <= kChunkHeader || ! hasTag (chunk, kChunkTag)) return "This is not a Sylenth1 preset.";
    return readChunk (chunk, chunkSize, presetName, dest);
}

//==============================================================================
void toParameters (const Patch& patch, float* values)
{
    getDefaultValues (values);
    const auto& raw = patch.raw;
    auto set = [values] (int index, float v) { values[index] = sanitiseValue (paramInfo (index), v); };
    auto isOn = [&raw] (int i) { return raw[(size_t) i] >= 0.5f; };
    auto percent = [&raw] (int i) { return 100.0f * raw[(size_t) i]; };
    auto bipolar = [&raw] (int i) { return 200.0f * raw[(size_t) i] - 100.0f; };
    auto x = [&raw] (int i) { return raw[(size_t) i]; };
    const bool sync = isOn (SyncOn);

    //==== Oscillators
    for (int o = 0; o < kFileOscillators; ++o)
    {
        const int from = OscA1 + kNumOscValues * o;
        set (oscParam (o, OscWave), (float) pick (kWaves, x (from + OscWaves)));
        set (oscParam (o, OscVoices), 8.0f * x (from + OscVoiceCounts));
        set (oscParam (o, OscOctave), std::round (6.0f * x (from + OscOctaves)) - 3.0f);
        set (oscParam (o, OscNote), std::round (14.0f * x (from + OscNotes)) - 7.0f);
        set (oscParam (o, OscFine), bipolar (from + OscFines));
        set (oscParam (o, OscVolume), percent (from + OscVolumes));
        set (oscParam (o, OscPhase), 360.0f * x (from + OscPhases));
        set (oscParam (o, OscDetune), percent (from + OscDetunes));
        set (oscParam (o, OscStereo), percent (from + OscStereos));
        set (oscParam (o, OscPan), bipolar (from + OscPans));
        set (oscParam (o, OscRetrig), isOn (from + OscRetrigs));
        set (oscParam (o, OscInvert), isOn (from + OscInverted));
    }

    //==== Filters
    const float keytrack = x (CtrlKeytrack);
    for (int f = 0; f < kFileParts; ++f)
    {
        const int from = f == 0 ? FilterA : FilterB;
        const auto own = f == 0 ? FilterInput::PartA : FilterInput::PartB;
        const FilterInput inputs[] { own, FilterInput::Both, FilterInput::None };
        set (filterParam (f, FltType), (float) choice (x (from + FilterTypes), 4)); // bypass, low, band, high pass
        set (filterParam (f, FltSlope), ! isOn (from + FilterSlope));
        set (filterParam (f, FltInput), (float) pick (inputs, x (from + FilterInputs)));
        set (filterParam (f, FltCutoff), cutoffHz (x (from + FilterCutoff), keytrack));
        set (filterParam (f, FltReso), percent (from + FilterReso));
        set (filterParam (f, FltDrive), percent (from + FilterDrive));
    }
    set (filterCtrlParam (FcCutoff), bipolar (CtrlCutoff));
    set (filterCtrlParam (FcReso), percent (CtrlReso));
    set (filterCtrlParam (FcKeytrack), 100.0f * keytrack);
    set (filterCtrlParam (FcWarm), isOn (CtrlWarmDrive));

    //==== Envelopes
    for (int e = 0; e < 2; ++e)
    {
        const int amp = e == 0 ? AmpEnvA : AmpEnvB, mod = e == 0 ? ModEnv1 : ModEnv2;
        set (ampEnvParam (e, AmpAttack), envelopeMs (x (amp + EnvAttack)));
        set (ampEnvParam (e, AmpDecay), envelopeMs (x (amp + EnvDecay)));
        set (ampEnvParam (e, AmpSustain), percent (amp + EnvSustain));
        set (ampEnvParam (e, AmpRelease), envelopeMs (x (amp + EnvRelease)));
        set (modEnvParam (e, MenvAttack), envelopeMs (x (mod + EnvAttack)));
        set (modEnvParam (e, MenvDecay), envelopeMs (x (mod + EnvDecay)));
        set (modEnvParam (e, MenvSustain), percent (mod + EnvSustain));
        set (modEnvParam (e, MenvRelease), envelopeMs (x (mod + EnvRelease)));
    }

    //==== LFOs
    for (int l = 0; l < 2; ++l)
    {
        const int from = l == 0 ? Lfo1 : Lfo2;
        const bool free = isOn (from + LfoIsFree); // neither restarts with the notes nor follows the tempo
        set (lfoParam (l, LfoWaveform), (float) pick (kLfoWaves, x (from + LfoWaves)));
        set (lfoParam (l, LfoTrig), (float) (free ? LfoTrigger::Free : LfoTrigger::Poly));
        set (lfoParam (l, LfoSync), sync && ! free);
        set (lfoParam (l, LfoRate), lfoHz (x (from + LfoRates)));
        set (lfoParam (l, LfoDivision), (float) choice (x (from + LfoRates), kFileTempoDivisions));
        set (lfoParam (l, LfoGain), percent (from + LfoGains));
        set (lfoParam (l, LfoOffset), bipolar (from + LfoOffsets));
    }

    //==== Modulation matrix
    auto route = [&] (int destParam, int amountParam, int destIndex, int amountIndex)
    {
        const auto dest = destination (x (destIndex));
        const float amount = 0.01f * bipolar (amountIndex);
        const bool isPitch = dest == ModDest::PitchA || dest == ModDest::PitchB || dest == ModDest::PitchAB;
        set (destParam, (float) dest);
        set (amountParam, 100.0f * (isPitch ? pitchAmount (amount) : amount));
    };
    for (int i = 0; i < 2; ++i)
    {
        route (modEnvParam (i, MenvDest1), modEnvParam (i, MenvAmount1), EnvLfoDests + 2 * i, EnvLfoAmounts + 2 * i);
        route (modEnvParam (i, MenvDest2), modEnvParam (i, MenvAmount2), EnvLfoDests + 2 * i + 1, EnvLfoAmounts + 2 * i + 1);
        route (lfoParam (i, LfoDest1), lfoParam (i, LfoAmount1), EnvLfoDests + 4 + 2 * i, EnvLfoAmounts + 4 + 2 * i);
        route (lfoParam (i, LfoDest2), lfoParam (i, LfoAmount2), EnvLfoDests + 5 + 2 * i, EnvLfoAmounts + 5 + 2 * i);
    }
    for (int m = 0; m < kFileSlots; ++m)
    {
        set (miscParam (m, MiscSource), (float) pick (kSources, x (MiscSlots + 3 * m + 2)));
        route (miscParam (m, MiscDest1), miscParam (m, MiscAmount1), MiscDests + 2 * m, MiscSlots + 3 * m);
        route (miscParam (m, MiscDest2), miscParam (m, MiscAmount2), MiscDests + 2 * m + 1, MiscSlots + 3 * m + 1);
    }

    //==== Arpeggiator
    set (arpParam (miguelo::ArpOn), isOn (ArpOn));
    set (arpParam (ArpModeSel), (float) choice (x (ArpMode), kFileArpModes));
    set (arpParam (ArpSync), sync);
    set (arpParam (ArpDivision), (float) choice (x (ArpTime), kFileStepDivisions));
    set (arpParam (ArpTimeMs), arpStepMs (x (ArpTime)));
    set (arpParam (miguelo::ArpGate), percent (ArpGate));
    set (arpParam (ArpOctaves), 1.0f + 3.0f * x (ArpOctave));
    set (arpParam (miguelo::ArpWrap), 16.0f * x (ArpWrap));
    set (arpParam (ArpVelocityMode), (float) choice (x (ArpVelocity), kFileArpVelocities));
    for (int s = 0; s < kFileSteps; ++s)
    {
        set (arpStepParam (s, StepVelocity), 127.0f * x (StepVelocities + s));
        set (arpStepParam (s, StepTranspose), std::round (48.0f * x (StepTransposes + s)) - 24.0f);
        set (arpStepParam (s, StepHold), isOn (StepHolds + s));
    }

    //==== Effects
    set (distParam (miguelo::DistOn), isOn (DistOn));
    set (distParam (DistTypeSel), (float) choice (x (DistType), kFileDistTypes));
    set (distParam (miguelo::DistAmount), percent (DistAmount));
    set (distParam (miguelo::DistMix), percent (DistMix));

    set (phaserParam (PhsOn), isOn (PhaserOn));
    set (phaserParam (PhsFreq), phaserHz (x (PhaserCenter)));
    set (phaserParam (PhsSpread), percent (PhaserSpread));
    set (phaserParam (PhsOffset), bipolar (PhaserOffset));
    set (phaserParam (PhsWidth), percent (PhaserWidth));
    set (phaserParam (PhsSync), sync);
    set (phaserParam (PhsRate), lfoHz (x (PhaserLfoRate)));
    set (phaserParam (PhsDivision), (float) choice (x (PhaserLfoRate), kFileTempoDivisions));
    set (phaserParam (PhsGain), percent (PhaserLfoGain));
    set (phaserParam (PhsFeedback), percent (PhaserFeedback));
    set (phaserParam (PhsMix), percent (PhaserMix));

    set (chorusParam (ChoOn), isOn (ChorusOn));
    set (chorusParam (ChoDelay), 1.0f + 39.0f * x (ChorusDelay));
    set (chorusParam (ChoRate), chorusHz (x (ChorusRate)));
    set (chorusParam (ChoDepth), percent (ChorusDepth));
    set (chorusParam (ChoFeedback), percent (ChorusFeedback));
    set (chorusParam (ChoWidth), percent (ChorusWidth));
    set (chorusParam (ChoDual), isOn (ChorusMode));
    set (chorusParam (ChoMix), percent (ChorusMix));

    set (eqParam (miguelo::EqOn), isOn (EqOn));
    set (eqParam (EqModeSel), isOn (EqTwoPole));
    set (eqParam (miguelo::EqBass), 15.0f * x (EqBass));
    set (eqParam (miguelo::EqBassFreq), 13.75f * std::exp2 (6.0f * x (EqBassFreq)));
    set (eqParam (miguelo::EqTreble), 15.0f * x (EqTreble));
    set (eqParam (miguelo::EqTrebleFreq), 440.0f * std::exp2 (6.0f * x (EqTrebleFreq)));

    set (reverbParam (RevOn), isOn (ReverbOn));
    set (reverbParam (RevPredelay), 200.0f * x (ReverbPredelay));
    set (reverbParam (RevDamp), percent (ReverbDamp));
    set (reverbParam (RevSize), percent (ReverbSize));
    set (reverbParam (RevWidth), percent (ReverbWidth));
    set (reverbParam (RevMix), percent (ReverbMix));

    set (delayParam (DlyOn), isOn (DelayOn));
    set (delayParam (DlySync), sync);
    set (delayParam (DlyDivL), 15.0f * x (DelayTimeL)); // 1/64 to 1/2, the beginning of our list
    set (delayParam (DlyDivR), 15.0f * x (DelayTimeR));
    set (delayParam (DlyMsL), delayMs (x (DelayTimeL)));
    set (delayParam (DlyMsR), delayMs (x (DelayTimeR)));
    set (delayParam (DlyFeedback), percent (DelayFeedback));
    set (delayParam (DlyPingPong), isOn (DelayPingPong));
    set (delayParam (DlySpread), percent (DelaySpread));
    set (delayParam (DlyWidth), percent (DelayWidth));
    set (delayParam (DlyLowCut), delayLowCutHz (x (DelayLowCut)));
    set (delayParam (DlyHighCut), delayHighCutHz (x (DelayHighCut)));
    set (delayParam (DlySmear), percent (DelaySmear));
    set (delayParam (DlyMix), percent (DelayMix));

    set (compParam (CmpOn), isOn (CompOn));
    set (compParam (CmpThreshold), -30.0f * x (CompThreshold));
    set (compParam (CmpRatio), compressorRatio (x (CompRatio)));
    set (compParam (CmpAttack), 0.1f + 299.9f * x (CompAttack));
    set (compParam (CmpRelease), 1.0f + 499.0f * x (CompRelease));

    //==== Mixer and global settings. A preset saved with Solo on only plays the selected part.
    const bool solo = isOn (SoloOn), partB = isOn (SelectedPart);
    set (mixerParam (MixPartA), solo && partB ? 0.0f : percent (MixA));
    set (mixerParam (MixPartB), solo && ! partB ? 0.0f : percent (MixB));
    // The volume in the file is linear. Full volume becomes -10 dB (0.316) here, which leaves room for chords.
    set (mixerParam (MixMain), mainPosition (0.316f * x (MainVolume)));

    set (globalParam (GloPolyphony), 16.0f * x (Polyphony)); // never less than 1
    set (globalParam (GloMonoLegato), isOn (MonoLegato));
    set (globalParam (GloPortaTime), portamentoMs (x (PortaTime)));
    set (globalParam (GloPortaMode), (float) (isOn (miguelo::sylenth::PortaMode) ? miguelo::PortaMode::Normal : miguelo::PortaMode::Slide));
    set (globalParam (GloBendRange), 1.0f + 23.0f * x (BendRange));
}

//==============================================================================
std::string guessCategory (const std::string& name)
{
    struct Hint { const char* word; const char* category; };
    static constexpr Hint hints[]
    {
        { "BASS", "Bass" }, { "BS", "Bass" }, { "BAS", "Bass" }, { "SUB", "Bass" }, { "BA", "Bass" }, { "REESE", "Bass" },
        { "LEAD", "Lead" }, { "LD", "Lead" }, { "LEA", "Lead" }, { "SYN", "Lead" }, { "SY", "Lead" }, { "SAW", "Lead" },
        { "PLUCK", "Pluck" }, { "PL", "Pluck" }, { "PLK", "Pluck" }, { "PLU", "Pluck" }, { "PK", "Pluck" }, { "BELL", "Pluck" }, { "BL", "Pluck" }, { "STAB", "Pluck" }, { "ST", "Pluck" },
        { "PAD", "Pad" }, { "PD", "Pad" }, { "PA", "Pad" }, { "ATMO", "Pad" }, { "ATM", "Pad" }, { "STRINGS", "Pad" }, { "STR", "Pad" },
        { "ARP", "Arp" }, { "AR", "Arp" }, { "SEQ", "Arp" }, { "SQ", "Arp" }, { "GATE", "Arp" },
        { "KEYS", "Keys" }, { "KEY", "Keys" }, { "KY", "Keys" }, { "PIANO", "Keys" }, { "PN", "Keys" }, { "PNO", "Keys" }, { "ORGAN", "Keys" }, { "ORG", "Keys" }, { "OR", "Keys" }, { "RHODES", "Keys" }, { "EP", "Keys" },
        { "CHORD", "Chord" }, { "CHORDS", "Chord" }, { "CHD", "Chord" }, { "CH", "Chord" }, { "CD", "Chord" },
        { "FX", "FX" }, { "SFX", "FX" }, { "SX", "FX" }, { "EFX", "FX" }, { "RISER", "FX" }, { "SWEEP", "FX" }, { "NOISE", "FX" }, { "UPLIFTER", "FX" }, { "IMPACT", "FX" },
        { "DRUM", "Drums" }, { "DRUMS", "Drums" }, { "DR", "Drums" }, { "PERC", "Drums" }, { "KICK", "Drums" }, { "KIK", "Drums" }, { "SNARE", "Drums" }, { "CLAP", "Drums" }, { "HAT", "Drums" }, { "TOM", "Drums" }
    };

    // Two-letter codes only count at the start ("BS Fat One"), words anywhere
    std::string word;
    bool isFirst = true;
    for (size_t i = 0; i <= name.size(); ++i)
    {
        const auto c = i < name.size() ? (unsigned char) name[i] : 0;
        if (std::isalpha (c)) { word += (char) std::toupper (c); continue; }
        if (word.empty()) continue;
        for (const auto& h : hints)
            if (word == h.word && (isFirst || word.size() > 2)) return h.category;
        word.clear();
        isFirst = false;
    }
    return "User";
}

} // namespace miguelo::sylenth
