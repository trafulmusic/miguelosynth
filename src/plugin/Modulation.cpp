// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt

#include "Modulation.h"

#include <algorithm>
#include <cmath>

namespace miguelo
{
namespace
{
constexpr int kNumPlaces = 2 * (2 + 2 + kNumMiscSlots); // two each: the modulation envelopes, the LFOs, the rows of the matrix

/** What a place for a connection holds, set or not. The places go in the order of the parameter table. */
ModConnection connectionAt (int place, const ParamValues& values)
{
    const int owner = place / 2, row = owner - 4;
    ModConnection c;
    if (row < 0)
    {
        c.source = (ModSource) ((int) ModSource::ModEnv1 + owner);
        c.destParam = owner < 2 ? modEnvParam (owner, MenvDest1) : lfoParam (owner - 2, LfoDest1);
    }
    else
    {
        c.sourceParam = miscParam (row, MiscSource);
        c.source = (ModSource) (int) values[(size_t) c.sourceParam];
        c.destParam = miscParam (row, MiscDest1);
    }
    c.destParam += 2 * (place % 2);
    c.amountParam = c.destParam + 1;
    c.dest = (ModDest) (int) values[(size_t) c.destParam];
    c.amount = values[(size_t) c.amountParam];
    return c;
}
} // namespace

//==============================================================================
std::array<ModRange, (size_t) ModDest::Count> modulationRanges (const PatchSettings& s)
{
    // One source can go to a destination from several places, and what it adds there can cancel out: first the sum of its amounts
    using Amounts = std::array<float, (size_t) ModSource::Count>;
    std::array<Amounts, (size_t) ModDest::Count> amounts {};
    for (int i = 0; i < s.numRoutes; ++i)
    {
        const auto& r = s.routes[(size_t) i];
        amounts[(size_t) r.dest][(size_t) r.source] += r.amount;
    }
    const std::array<Amounts, 2> gains { amounts[(size_t) ModDest::Lfo1Gain], amounts[(size_t) ModDest::Lfo2Gain] };
    constexpr auto lfo1 = (size_t) ModSource::Lfo1, lfo2 = (size_t) ModSource::Lfo2;

    auto keyTrack = [] (float note) { return (note - 9.0f) / (12.0f * kModOctaves); };
    std::array<ModRange, (size_t) ModSource::Count> sources;
    sources.fill ({ 0.0f, 1.0f });
    sources[(size_t) ModSource::KeyTrack] = { keyTrack (0.0f), keyTrack (127.0f) };
    sources[(size_t) ModSource::PitchBend] = sources[(size_t) ModSource::NoteRandom] = { -1.0f, 1.0f };
    sources[lfo1] = sources[lfo2] = {};

    auto total = [&sources] (const Amounts& row)
    {
        ModRange sum;
        for (size_t i = 0; i < row.size(); ++i)
        {
            const float a = row[i] * sources[i].low, b = row[i] * sources[i].high;
            sum.low += std::min (a, b);
            sum.high += std::max (a, b);
        }
        return sum;
    };

    // The LFOs can move their own gain. Their ranges grow from nothing until they hold themselves, as in the engine; if that
    // takes too long, they come down from the widest ones instead, which can leave them too wide but never too narrow
    constexpr int patience = 300;
    constexpr ModRange widest { -1.0e6f, 1.0e6f }; // output() has a limit
    bool moves = true;
    for (int round = 0; moves && round < 2 * patience; ++round)
    {
        moves = false;
        for (size_t l = 0; l < 2; ++l)
        {
            const auto& lfo = s.lfo[l];
            auto& range = sources[lfo1 + l];
            const auto gain = round == patience && range.low < range.high ? widest : total (gains[l]);
            const auto [low, high] = std::minmax ({ lfo.output (-1.0f, gain.low), lfo.output (1.0f, gain.low),
                                                    lfo.output (-1.0f, gain.high), lfo.output (1.0f, gain.high) });
            auto differs = [] (float now, float before) { return std::fabs (now - before) > 1.0e-5f * std::fabs (now); };
            moves = moves || differs (low, range.low) || differs (high, range.high);
            range = { low, high };
        }
    }

    bool isLimited = false;
    for (size_t l = 0; l < 2; ++l)
    {
        const auto& lfo = s.lfo[l];
        const float wave = lfo.offset < 0.0f ? -1.0f : 1.0f; // the end that is never 0
        const auto gain = total (gains[l]);
        isLimited = isLimited || std::fabs (lfo.output (wave, gain.high) - lfo.output (wave, gain.low) - (wave + lfo.offset) * (gain.high - gain.low)) > 1.0e-4f;
    }

    auto hasLfo = [&] (const Amounts& row) { return std::fabs (row[lfo1]) + std::fabs (row[lfo2]) > 0.0f; };
    const int numBlocks = hasLfo (gains[0]) || hasLfo (gains[1]) ? 2 : 1;
    std::array<ModRange, (size_t) ModDest::Count> ranges;
    for (size_t d = 0; d < ranges.size(); ++d)
    {
        const auto& direct = amounts[d];
        ranges[d] = total (direct);
        if (isLimited || ! hasLfo (direct)) continue;

        // What moves the gain of an LFO may also go where the LFO goes, or move the other gain the opposite way, and so take back
        // what it adds. With both LFOs at one end or the other of their waves it is all one sum again, unless a gain gets to its
        // limit. An LFO in one of the gains is such a sum itself, with the wave that it had in the block before
        ModRange ends { widest.high, widest.low };
        for (int waves = 0; waves < 1 << (2 * numBlocks); ++waves) // a bit for each LFO in each block
        {
            auto row = direct;
            float still = 0.0f;
            for (int block = 0; block < numBlocks; ++block)
            {
                const std::array<float, 2> through { std::exchange (row[lfo1], 0.0f), std::exchange (row[lfo2], 0.0f) };
                for (size_t l = 0; l < 2; ++l)
                {
                    const auto& lfo = s.lfo[l];
                    const float wave = ((waves >> (2 * block + (int) l)) & 1) != 0 ? 1.0f : -1.0f;
                    still += through[l] * lfo.output (wave, 0.0f);
                    for (size_t i = 0; i < row.size(); ++i) row[i] += through[l] * (wave + lfo.offset) * gains[l][i];
                }
            }
            const auto sum = total (row);
            ends = { std::min (ends.low, still + sum.low), std::max (ends.high, still + sum.high) };
        }
        ranges[d] = ends;
    }
    return ranges;
}

float knobTravel (ModDest dest)
{
    // A knob, and what a modulation of 1 adds to it: in its own unit, or in octaves if it goes through them evenly
    int param = -1;
    float added = 100.0f;
    switch (dest)
    {
        case ModDest::VolumeA: case ModDest::VolumeB: case ModDest::VolumeAB: param = oscParam (0, OscVolume); break;
        case ModDest::PanA:    case ModDest::PanB:    case ModDest::PanAB:    param = oscParam (0, OscPan); break;
        case ModDest::PhaseA:  case ModDest::PhaseB:  case ModDest::PhaseAB:  param = oscParam (0, OscPhase); added = 360.0f; break;
        case ModDest::DetuneA: case ModDest::DetuneB: case ModDest::DetuneAB: param = oscParam (0, OscDetune); break;
        case ModDest::WidthA:  case ModDest::WidthB:  case ModDest::WidthAB:  param = oscWidthParam (0); break;
        case ModDest::CutoffA: case ModDest::CutoffB: case ModDest::CutoffAB: param = filterParam (0, FltCutoff); added = 1.0f / 12.0f; break;
        case ModDest::ResoA:   case ModDest::ResoB:   case ModDest::ResoAB:   param = filterParam (0, FltReso); break;
        case ModDest::MixA:    case ModDest::MixB:    case ModDest::MixAB:    param = mixerParam (MixPartA); break;
        case ModDest::Lfo1Rate: case ModDest::Lfo2Rate: param = lfoParam (0, LfoRate); added = kModOctaves; break;
        case ModDest::Lfo1Gain: case ModDest::Lfo2Gain: param = lfoParam (0, LfoGain); added = 200.0f; break; // the knob counts half: LfoSettings::output()
        case ModDest::DistAmount: param = distParam (DistAmount); break;
        case ModDest::PhaserFreq: param = phaserParam (PhsFreq); added = kPhaserModOctaves; break;
        case ModDest::DelayMix:   param = delayParam (DlyMix); break;
        case ModDest::ReverbMix:  param = reverbParam (RevMix); break;
        case ModDest::PitchA: case ModDest::PitchB: case ModDest::PitchAB: case ModDest::None: case ModDest::Count: return 0.0f;
    }
    const auto& info = paramInfo (param);
    return added / (info.curve == Curve::Log ? std::log2 (info.max / info.min) : info.max - info.min);
}

//==============================================================================
ModDest destinationOf (int param)
{
    static const auto dests = []
    {
        std::array<ModDest, (size_t) kNumParams> all {};
        auto set = [&all] (int p, ModDest first, int offset = 0) { all[(size_t) p] = (ModDest) ((int) first + offset); };
        for (int o = 0; o < kNumOscillators; ++o)
        {
            const int part = o / 2;
            set (oscParam (o, OscVolume), ModDest::VolumeA, part);
            set (oscParam (o, OscPan), ModDest::PanA, part);
            for (const int p : { OscOctave, OscNote, OscFine }) set (oscParam (o, p), ModDest::PitchA, part);
            set (oscParam (o, OscPhase), ModDest::PhaseA, part);
            set (oscParam (o, OscDetune), ModDest::DetuneA, part);
            set (oscWidthParam (o), ModDest::WidthA, part);
        }
        for (int part = 0; part < kNumParts; ++part)
        {
            set (filterParam (part, FltCutoff), ModDest::CutoffA, part);
            set (filterParam (part, FltReso), ModDest::ResoA, part);
            set (mixerParam (MixPartA + part), ModDest::MixA, part);
        }
        set (filterCtrlParam (FcCutoff), ModDest::CutoffAB);
        set (filterCtrlParam (FcReso), ModDest::ResoAB);
        for (int l = 0; l < 2; ++l)
        {
            for (const int p : { LfoRate, LfoDivision }) set (lfoParam (l, p), ModDest::Lfo1Rate, 2 * l);
            set (lfoParam (l, LfoGain), ModDest::Lfo1Gain, 2 * l);
        }
        set (distParam (DistAmount), ModDest::DistAmount);
        set (phaserParam (PhsFreq), ModDest::PhaserFreq);
        set (delayParam (DlyMix), ModDest::DelayMix);
        set (reverbParam (RevMix), ModDest::ReverbMix);
        return all;
    }();
    return dests[(size_t) param];
}

ModDest forBothParts (ModDest dest)
{
    if (dest >= ModDest::VolumeA && dest <= ModDest::MixAB) return (ModDest) (((int) dest + 2) / 3 * 3); // A, B and both in turns
    if (dest >= ModDest::WidthA && dest <= ModDest::WidthAB) return ModDest::WidthAB;
    return ModDest::None;
}

bool reaches (ModDest set, ModDest dest)
{
    return set != ModDest::None && (set == dest || set == forBothParts (dest));
}

const std::string& nameOf (ModSource source) { return paramInfo (miscParam (0, MiscSource)).choices[(size_t) source]; }
const std::string& nameOf (ModDest dest)     { return paramInfo (miscParam (0, MiscDest1)).choices[(size_t) dest]; }

std::string describe (ModDest dest)
{
    const auto& name = nameOf (dest);
    const auto both = forBothParts (dest);
    if (both == ModDest::None) return name;
    if (both == ModDest::MixAB) return dest == both ? name + " (both parts)" : name;
    if (both == ModDest::CutoffAB || both == ModDest::ResoAB) return dest == both ? name + " (both filters)" : name;
    return name + (dest == both ? " (all oscillators)" : (int) both - (int) dest == 2 ? " (A1 and A2)" : " (B1 and B2)");
}

std::string describe (const ModConnection& c)
{
    return nameOf (c.source) + " > " + nameOf (c.dest) + ", " + valueToText (paramInfo (miscParam (0, MiscAmount1)), c.amount);
}

//==============================================================================
std::vector<ModConnection> connectionsTo (ModDest dest, const ParamValues& values)
{
    std::vector<ModConnection> found;
    for (int i = 0; i < kNumPlaces; ++i)
        if (const auto c = connectionAt (i, values); c.source != ModSource::None && reaches (c.dest, dest)) found.push_back (c);
    return found;
}

float defaultAmount (ModSource source, ModDest dest)
{
    const bool goesBothWays = source == ModSource::Lfo1 || source == ModSource::Lfo2 || source == ModSource::PitchBend || source == ModSource::NoteRandom;
    const auto both = forBothParts (dest);
    if (both == ModDest::PitchAB) return goesBothWays ? 7.0f : 100.0f * std::sqrt (1.0f / kModOctaves); // a vibrato, or exactly an octave
    if (both == ModDest::PanAB || both == ModDest::WidthAB) return goesBothWays ? 50.0f : 25.0f;         // their knobs have two sides of 100 %
    return 25.0f;
}

ModOffer offerConnection (ModSource source, ModDest dest, const ParamValues& values)
{
    ModOffer offer;
    offer.connection.source = source;
    offer.connection.dest = dest;
    offer.connection.amount = defaultAmount (source, dest);
    if (source == ModSource::None || dest == ModDest::None) return offer;

    /** What a place is good for, from nothing to being this very connection. */
    enum Fit { Taken, RowWithoutDests, RowWithoutSource, Free, SilentForBoth, Silent, ThereForBoth, There };
    auto fitOf = [&] (int place)
    {
        const auto c = connectionAt (place, values);
        if (c.source == source && c.dest == ModDest::None) return Free;
        if (c.source == source && reaches (c.dest, dest))
        {
            if (std::fabs (c.amount) > 0.0f) return c.dest == dest ? There : ThereForBoth;
            return c.dest == dest ? Silent : SilentForBoth;
        }
        if (c.sourceParam < 0 || place % 2 != 0) return Taken;
        if (c.source == ModSource::None) return RowWithoutSource;
        return c.dest == ModDest::None && connectionAt (place + 1, values).dest == ModDest::None ? RowWithoutDests : Taken;
    };
    int place = 0;
    for (int i = 1; i < kNumPlaces; ++i)
        if (fitOf (i) > fitOf (place)) place = i;
    const auto fit = fitOf (place);
    if (fit == Taken) return offer;

    auto c = connectionAt (place, values);
    if (fit >= ThereForBoth) return { ModOffer::Existing, c, {} };

    auto set = [&] (int param, float value)
    {
        if (std::fabs (values[(size_t) param] - value) > 0.0f) offer.changes.emplace_back (param, value);
    };
    auto setSource = [&] { if (c.sourceParam >= 0) set (c.sourceParam, (float) source); };

    c.source = source;
    if (fit <= Free) c.dest = dest;
    c.amount = defaultAmount (source, c.dest);
    if (fit <= RowWithoutSource) // what is left in the other half of the row would come to life with it
    {
        const auto other = connectionAt (place + 1, values);
        set (other.amountParam, 0.0f);
        set (other.destParam, (float) ModDest::None);
    }
    set (c.amountParam, c.amount);
    if (fit != RowWithoutSource) setSource(); // what makes it sound comes last, as the engine can look in between
    set (c.destParam, (float) c.dest);
    if (fit == RowWithoutSource) setSource();

    offer.kind = ModOffer::New;
    offer.connection = c;
    return offer;
}

std::vector<std::pair<int, float>> changesToRemove (const ModConnection& connection, const ParamValues& values)
{
    std::vector<std::pair<int, float>> changes;
    for (int i = 0; i < kNumPlaces; ++i)
        if (const auto c = connectionAt (i, values); c.destParam == connection.destParam && c.source == connection.source && c.dest == connection.dest)
        {
            const bool isLast = connectionAt (i ^ 1, values).dest == ModDest::None;
            if (c.sourceParam >= 0 && isLast) changes.emplace_back (c.sourceParam, (float) ModSource::None);
            changes.emplace_back (c.destParam, (float) ModDest::None);
            if (std::fabs (c.amount) > 0.0f) changes.emplace_back (c.amountParam, 0.0f);
        }
    return changes;
}

} // namespace miguelo
