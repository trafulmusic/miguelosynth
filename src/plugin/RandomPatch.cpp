// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt

#include "RandomPatch.h"

#include "engine/Engine.h"

#include <initializer_list>
#include <memory>

namespace miguelo
{
namespace
{
/** Plays a chord behind the scenes, for as long as a slow attack takes, and returns its peak. */
float chordPeak (PatchValues values)
{
    constexpr int rate = 44100, block = 256;
    values[(size_t) globalParam (GloQuality)] = (float) Quality::Eco;

    const auto engine = std::make_unique<Engine>();
    engine->prepare (rate, block);
    engine->setParams (values.data());
    for (int note : { 48, 60, 64 }) engine->noteOn (note, 0.8f);

    float peak = 0.0f, left[block], right[block];
    for (int done = 0; done < rate + rate / 4; done += block)
    {
        engine->setParams (values.data());
        engine->process (left, right, block);
        for (int i = 0; i < block; ++i) peak = std::max ({ peak, std::abs (left[i]), std::abs (right[i]) });
    }
    return peak;
}

/** Chance makes some patches fifty times louder than others. */
void setVolume (PatchValues& v, const FixedValues& fixed)
{
    constexpr float wantedPeak = 0.35f; // leaves room for bigger chords
    const int volume = mixerParam (MixMain);
    for (const auto& [param, value] : fixed) v[(size_t) param] = value;
    if (std::any_of (fixed.begin(), fixed.end(), [] (const auto& f) { return f.first == mixerParam (MixMain); })) return;
    v[(size_t) volume] = 100.0f;
    v[(size_t) volume] = sanitiseValue (paramInfo (volume), std::max (15.0f, mainPosition (wantedPeak / std::max (1.0e-3f, chordPeak (v)))));
}
} // namespace

PatchValues wildPatch (Rng& r, const PatchValues& current, const FixedValues& fixed)
{
    auto v = current;
    for (int i = 0; i < kNumParams; ++i)
        if (paramInfo (i).inPreset) v[(size_t) i] = normalisedToValue (paramInfo (i), r.next01());
    for (const int i : { (int) GloPolyphony, (int) GloBendRange, (int) GloTune }) v[(size_t) globalParam (i)] = current[(size_t) globalParam (i)];
    v[(size_t) globalParam (GloSolo)] = 0.0f;
    setVolume (v, fixed);
    return v;
}

PatchValues randomPatch (Rng& r, const FixedValues& fixed)
{
    PatchValues v {};
    getDefaultValues (v.data());

    auto range = [&r] (float lo, float hi) { return lo + (hi - lo) * r.next01(); };
    auto chance = [&r] (float probability) { return r.next01() < probability; };
    auto pick = [&r] (std::initializer_list<float> list) { return *(list.begin() + std::min (list.size() - 1, (size_t) (r.next01() * (float) list.size()))); };
    auto set = [&v] (int index, float value) { v[(size_t) index] = sanitiseValue (paramInfo (index), value); };
    auto turnOn = [&set, &chance] (int index, float probability) { const bool on = chance (probability); set (index, on); return on; };

    // Oscillators: A1 always sounds, the rest join by chance. Octaves and fifths keep it in tune.
    const bool wide = chance (0.55f);
    for (int o = 0; o < kNumOscillators; ++o)
    {
        const bool on = o == 0 || chance (o == 1 ? 0.7f : 0.4f);
        set (oscParam (o, OscVoices), on ? (wide ? pick ({ 2, 4, 6, 8 }) : pick ({ 1, 1, 2 })) : 0.0f);
        set (oscParam (o, OscWave), o > 0 && chance (0.05f) ? (float) Wave::Noise : pick ({ 0, 0, 0, 1, 1, 2, 3, 4, 5, 6, 8 }));
        set (oscParam (o, OscOctave), pick ({ -1, 0, 0, 0, 1 }));
        set (oscParam (o, OscNote), o == 0 ? 0.0f : pick ({ 0, 0, 0, 0, 0, 7, -5 }));
        set (oscParam (o, OscFine), range (-8.0f, 8.0f));
        set (oscParam (o, OscVolume), range (55.0f, 100.0f));
        set (oscParam (o, OscDetune), range (15.0f, 45.0f));
        set (oscParam (o, OscStereo), range (30.0f, 100.0f));
        set (oscParam (o, OscPhase), range (0.0f, 360.0f));
        set (oscParam (o, OscRetrig), chance (0.5f));
    }

    // Filters: the cutoff stays audible; when it starts low an envelope opens it.
    const float cutoff = 200.0f * std::pow (60.0f, r.next01());
    const bool steep = chance (0.5f);
    for (int f = 0; f < kNumParts; ++f)
    {
        set (filterParam (f, FltType), (float) (f == 0 || chance (0.8f) ? FilterType::LowPass : FilterType::BandPass));
        set (filterParam (f, FltSlope), steep);
        set (filterParam (f, FltCutoff), cutoff * range (0.8f, 1.3f));
        set (filterParam (f, FltReso), range (0.0f, 60.0f));
        set (filterParam (f, FltDrive), chance (0.5f) ? range (0.0f, 35.0f) : 0.0f);
    }
    set (filterCtrlParam (FcKeytrack), range (0.0f, 100.0f));
    set (filterCtrlParam (FcWarm), chance (0.4f));

    // One of four characters
    enum { Pluck, Sustained, Pad, Stab };
    const int character = (int) pick ({ Pluck, Sustained, Pad, Stab });
    const float attack  = character == Pad ? range (150.0f, 900.0f) : range (0.0f, 12.0f);
    const float decay   = character == Pluck ? range (200.0f, 900.0f) : range (500.0f, 4000.0f);
    const float sustain = character == Pluck ? range (0.0f, 25.0f) : range (65.0f, 100.0f);
    const float release = character == Pad ? range (600.0f, 3000.0f) : range (60.0f, 600.0f);
    for (int e = 0; e < kNumParts; ++e)
    {
        set (ampEnvParam (e, AmpAttack), attack);
        set (ampEnvParam (e, AmpDecay), decay);
        set (ampEnvParam (e, AmpSustain), sustain);
        set (ampEnvParam (e, AmpRelease), release);
    }

    set (modEnvParam (0, MenvAttack), character == Pad ? range (200.0f, 1500.0f) : range (0.0f, 10.0f));
    set (modEnvParam (0, MenvDecay), range (150.0f, 2000.0f));
    set (modEnvParam (0, MenvSustain), range (0.0f, 40.0f));
    set (modEnvParam (0, MenvRelease), range (100.0f, 800.0f));
    set (modEnvParam (0, MenvDest1), (float) ModDest::CutoffAB);
    set (modEnvParam (0, MenvAmount1), cutoff < 1500.0f ? range (22.0f, 50.0f) : range (0.0f, 22.0f)); // up to five octaves

    if (chance (0.6f))
    {
        set (lfoParam (0, LfoWaveform), pick ({ 0, 3, 1, 2, 9 }));
        set (lfoParam (0, LfoSync), true);
        set (lfoParam (0, LfoDivision), pick ({ 4, 7, 10, 13, 14, 16, 17, 18, 19, 21 })); // 4/1 to 1/8T
        set (lfoParam (0, LfoDest1), (float) ModDest::CutoffAB);
        set (lfoParam (0, LfoAmount1), range (-35.0f, 35.0f)); // up to 1.75 octaves each way
    }
    if (chance (0.4f))
    {
        set (lfoParam (1, LfoRate), range (3.5f, 7.0f));
        set (lfoParam (1, LfoDest1), (float) ModDest::PitchAB);
        set (lfoParam (1, LfoAmount1), range (4.2f, 7.8f)); // 10 to 36 cents of vibrato
    }

    // Effects in tasteful amounts
    if (turnOn (distParam (DistOn), 0.3f))
    {
        set (distParam (DistTypeSel), pick ({ 0, 0, 1, 2 }));
        set (distParam (DistAmount), range (10.0f, 45.0f));
        set (distParam (DistMix), range (30.0f, 100.0f));
    }
    if (turnOn (phaserParam (PhsOn), 0.25f))
    {
        set (phaserParam (PhsRate), range (0.05f, 1.0f));
        set (phaserParam (PhsMix), range (30.0f, 100.0f));
    }
    if (turnOn (chorusParam (ChoOn), 0.5f))
    {
        set (chorusParam (ChoDepth), range (35.0f, 75.0f));
        set (chorusParam (ChoMix), range (20.0f, 55.0f));
    }
    if (turnOn (delayParam (DlyOn), 0.6f))
    {
        set (delayParam (DlyFeedback), range (20.0f, 55.0f));
        set (delayParam (DlyMix), range (35.0f, 60.0f));
        set (delayParam (DlyLowCut), range (100.0f, 500.0f));
        set (delayParam (DlyPingPong), chance (0.5f));
    }
    if (turnOn (reverbParam (RevOn), 0.75f))
    {
        set (reverbParam (RevSize), character == Pad ? range (45.0f, 85.0f) : range (20.0f, 60.0f));
        set (reverbParam (RevMix), character == Pad ? range (60.0f, 80.0f) : range (40.0f, 65.0f));
    }

    setVolume (v, fixed);
    return v;
}

} // namespace miguelo
