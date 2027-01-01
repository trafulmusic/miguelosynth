// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt

#include "Voice.h"

#include <utility>

namespace miguelo
{
namespace
{
constexpr float kMaxLfoHz = 700.0f;       // about as fast as the control blocks can follow
constexpr float kStealFadeMs = 5.0f;
constexpr float kSwitchSeconds = 0.005f;  // from off to on
constexpr float kStepSeconds = 0.0015f;   // the same for the steps of the arpeggiator, which can be a gate
constexpr float kControllerSeconds = 0.006f; // time constant for whatever comes in 128 steps
constexpr float kDriftSemitones = 0.03f;  // analogue oscillators are never quite in tune
constexpr float kOscillation = 1.14f;     // the resonance from which on a filter makes sound without input
// No patch in earnest gets here. An LFO that turns up its own gain would, though, and never stop
constexpr float kMostGain = 4.0f, kMostReso = 3.0f;
constexpr float kLowestCutoff = -36.0f, kHighestCutoff = 180.0f; // notes: 1 Hz, where a low pass is shut, and 270 kHz, where a high pass is

inline float clamp01 (float x) { return std::clamp (x, 0.0f, 1.0f); }
inline float noteToHz (float note) { return 440.0f * std::exp2 ((note - 69.0f) * (1.0f / 12.0f)); }
} // namespace

//==============================================================================
void PatchSettings::decode (const float* p)
{
    ++revision;

    for (int o = 0; o < kNumOscillators; ++o)
    {
        auto at = [&] (int q) { return p[oscParam (o, q)]; };
        auto& d = osc[(size_t) o];
        d.wave = (Wave) (int) at (OscWave);
        d.voices = (int) at (OscVoices);
        d.semitones = 12.0f * at (OscOctave) + at (OscNote) + 0.01f * at (OscFine);
        d.volume = 0.01f * at (OscVolume);
        d.startPhase = at (OscPhase) / 360.0f;
        d.detune = 0.01f * at (OscDetune);
        d.stereo = 0.01f * at (OscStereo);
        d.pan = 0.01f * at (OscPan);
        d.width = 0.01f * p[oscWidthParam (o)];
        d.polarity = at (OscInvert) >= 0.5f ? -1.0f : 1.0f;
        d.retrig = at (OscRetrig) >= 0.5f;
    }

    const float ctrlCutoff = 0.01f * p[filterCtrlParam (FcCutoff)] * kFilterCtrlSemitones;
    ctrlReso = 0.01f * p[filterCtrlParam (FcReso)];
    keytrack = 0.01f * p[filterCtrlParam (FcKeytrack)];
    warmDrive = p[filterCtrlParam (FcWarm)] >= 0.5f;

    const auto solo = (Solo) (int) p[globalParam (GloSolo)];

    for (int i = 0; i < kNumParts; ++i)
    {
        auto at = [&] (int q) { return p[filterParam (i, q)]; };
        auto& f = filter[(size_t) i];
        const auto in = (FilterInput) (int) at (FltInput);
        f.type = (FilterType) (int) at (FltType);
        f.slope24 = at (FltSlope) >= 0.5f;
        f.input[0] = in == FilterInput::PartA || in == FilterInput::Both;
        f.input[1] = in == FilterInput::PartB || in == FilterInput::Both;
        f.cutoffNote = 69.0f + 12.0f * std::log2 (at (FltCutoff) / 440.0f) + ctrlCutoff;
        f.reso = 0.01f * at (FltReso);
        f.drive = 0.01f * at (FltDrive);

        ampEnv[(size_t) i] = { p[ampEnvParam (i, AmpAttack)], p[ampEnvParam (i, AmpDecay)],
                               0.01f * p[ampEnvParam (i, AmpSustain)], p[ampEnvParam (i, AmpRelease)] };
        mix[(size_t) i] = 0.01f * p[mixerParam (MixPartA + i)];

        const bool soloed = solo == Solo::Off || (solo == Solo::PartA) == (i == 0);
        const bool fed = (f.input[0] && osc[0].voices + osc[1].voices > 0)
                      || (f.input[1] && osc[2].voices + osc[3].voices > 0);
        const bool whistles = f.type != FilterType::Bypass && f.reso + ctrlReso > kOscillation;
        partOn[(size_t) i] = soloed && (fed || whistles);
    }

    //==== Modulation
    numRoutes = 0;
    auto add = [this] (ModSource source, float dest, float percent)
    {
        const int d = (int) dest;
        if (source == ModSource::None || d == 0 || percent == 0.0f) return;

        auto push = [&] (ModDest target)
        {
            const float a = 0.01f * percent;
            float amount = a;
            switch (target)
            {
                case ModDest::PitchA: case ModDest::PitchB:       amount = pitchModSemitones (a); break;
                case ModDest::CutoffA: case ModDest::CutoffB:     amount = 12.0f * kModOctaves * a; break;
                case ModDest::PanA: case ModDest::PanB:           amount = kPanModDepth * a; break;
                case ModDest::WidthA: case ModDest::WidthB:       amount = kWidthModDepth * a; break;
                case ModDest::ResoA: case ModDest::ResoB:         amount = kResoModDepth * a; break;
                case ModDest::MixA: case ModDest::MixB:           amount = kMixModDepth * a; break;
                default: break;
            }
            routes[(size_t) numRoutes++] = { source, target, amount };
        };

        // VolumeA, VolumeB, VolumeAB, PanA, PanB, PanAB, ... up to MixAB, and Width
        if ((d <= (int) ModDest::MixAB && (d - 1) % 3 == 2) || d == (int) ModDest::WidthAB)
        {
            push ((ModDest) (d - 2));
            push ((ModDest) (d - 1));
        }
        else
            push ((ModDest) d);
    };

    for (int i = 0; i < 2; ++i)
    {
        auto env = [&] (int q) { return p[modEnvParam (i, q)]; };
        modEnv[(size_t) i] = { env (MenvAttack), env (MenvDecay), 0.01f * env (MenvSustain), env (MenvRelease) };
        const auto envSource = i == 0 ? ModSource::ModEnv1 : ModSource::ModEnv2;
        add (envSource, env (MenvDest1), env (MenvAmount1));
        add (envSource, env (MenvDest2), env (MenvAmount2));

        auto at = [&] (int q) { return p[lfoParam (i, q)]; };
        auto& l = lfo[(size_t) i];
        l.wave = (LfoWave) (int) at (LfoWaveform);
        l.trigger = (LfoTrigger) (int) at (LfoTrig);
        l.sync = at (LfoSync) >= 0.5f;
        l.division = (int) at (LfoDivision);
        l.rateHz = at (LfoRate);
        l.gain = 0.01f * at (LfoGain);
        l.offset = 0.01f * at (LfoOffset);
        const auto lfoSource = i == 0 ? ModSource::Lfo1 : ModSource::Lfo2;
        add (lfoSource, at (LfoDest1), at (LfoAmount1));
        add (lfoSource, at (LfoDest2), at (LfoAmount2));
    }
    for (int m = 0; m < kNumMiscSlots; ++m)
    {
        const auto source = (ModSource) (int) p[miscParam (m, MiscSource)];
        add (source, p[miscParam (m, MiscDest1)], p[miscParam (m, MiscAmount1)]);
        add (source, p[miscParam (m, MiscDest2)], p[miscParam (m, MiscAmount2)]);
    }

    //==== Global
    polyphony = std::clamp ((int) p[globalParam (GloPolyphony)], 1, kMaxVoices);
    monoLegato = p[globalParam (GloMonoLegato)] >= 0.5f;
    portaMs = p[globalParam (GloPortaTime)];
    portaMode = (PortaMode) (int) p[globalParam (GloPortaMode)];
    bendRange = p[globalParam (GloBendRange)];
    tuneSemitones = 0.01f * p[globalParam (GloTune)];
}

float PatchSettings::LfoSettings::modulatedRate (double bpm, float modulation) const
{
    const float plain = sync ? (float) (1.0 / divisionToSeconds (division, bpm)) : rateHz;
    return std::min (kMaxLfoHz, plain * std::exp2 (kModOctaves * modulation));
}

float PatchSettings::LfoSettings::output (float waveform, float gainModulation) const
{
    return std::clamp (0.5f * gain + gainModulation, -kMostGain, kMostGain) * (waveform + offset);
}

//==============================================================================
void Voice::prepare (double hostRate, int oversamplingFactor, double maxPartialHz)
{
    sampleRate = hostRate;
    oversampling = oversamplingFactor;
    internalRate = hostRate * oversamplingFactor;
    maxPartial = maxPartialHz;
    for (auto& e : ampEnv) e.prepare (internalRate);
    for (auto& e : modEnv) e.prepare (hostRate);
    for (auto& l : lfo) l.prepare (hostRate);
    reset();
}

void Voice::reset()
{
    active = held = dying = false;
    for (auto& e : ampEnv) e.reset();
    for (auto& e : modEnv) e.reset();
    filter.reset();
}

void Voice::updateEnvelopes (const PatchSettings& s)
{
    patchRevision = s.revision;
    for (size_t i = 0; i < 2; ++i)
    {
        const auto& a = s.ampEnv[i];
        const auto& m = s.modEnv[i];
        ampEnv[i].setParams (a.attackMs, a.decayMs, a.sustain, a.releaseMs);
        modEnv[i].setParams (m.attackMs, m.decayMs, m.sustain, m.releaseMs);
    }
}

void Voice::start (int newNote, float newVelocity, float glideFrom, uint64_t newOrder,
                   const PatchSettings& s, const GlobalModulation& g, Rng& rng)
{
    active = held = firstBlock = true;
    dying = false;
    note = newNote;
    noteRandom = rng.nextBipolar();
    drift = kDriftSemitones * rng.nextBipolar();
    order = newOrder;

    pitch = glideFrom >= 0.0f ? glideFrom : (float) newNote;
    velocity = newVelocity;
    glideTo (newNote, newVelocity, s);

    filter.reset();
    sources.fill (0.0f);
    sources[(size_t) ModSource::StepVelocity] = g.stepVelocity;
    sources[(size_t) ModSource::StepHold] = g.stepHold;
    updateEnvelopes (s);
    for (size_t i = 0; i < osc.size(); ++i) osc[i].start (s.osc[i].retrig, s.osc[i].startPhase, rng);
    for (auto& e : ampEnv) { e.reset(); e.gateOn (true); }
    for (auto& e : modEnv) { e.reset(); e.gateOn (true); }
    for (auto& l : lfo) l.reset (0.0, rng.nextU32());
}

void Voice::glideTo (int newNote, float newVelocity, const PatchSettings& s)
{
    note = newNote;
    targetPitch = (float) newNote;
    targetVelocity = newVelocity;
    glideLeft = std::max (1.0f, s.portaMs * 0.001f * (float) sampleRate);
}

void Voice::release()
{
    if (! active) return;
    held = false;
    if (dying) return;
    for (auto& e : ampEnv) e.gateOff();
    for (auto& e : modEnv) e.gateOff();
}

void Voice::kill()
{
    if (! active || dying) return;
    held = false;
    dying = true;
    for (auto& e : ampEnv) e.kill (kStealFadeMs);
}

//==============================================================================
void Voice::render (const PatchSettings& s, const GlobalModulation& g, float* busL, float* busR, int n)
{
    if (! active || n <= 0) return;
    const int ni = n * oversampling;

    if (s.revision != patchRevision) updateEnvelopes (s);

    //==== Glide
    if (glideLeft > 0.0f)
    {
        const float part = std::min (1.0f, (float) n / glideLeft);
        pitch += (targetPitch - pitch) * part;
        velocity += (targetVelocity - velocity) * part;
        glideLeft -= (float) n;
    }
    const float bentPitch = pitch + g.pitchBend * s.bendRange;

    //==== Modulation sources, at the end of this block
    alignas (16) float env[kNumParts][kMaxInternalBlock];
    float envPeak[kNumParts];
    for (int i = 0; i < kNumParts; ++i)
    {
        ampEnv[(size_t) i].process (env[i], ni);
        envPeak[i] = std::max (env[i][0], env[i][ni - 1]);
        // the peak of the attack can fall inside the block
        for (int k = 1; k < ni - 1; ++k) envPeak[i] = std::max (envPeak[i], env[i][k]);
    }

    // What jumps gets there in a few ms, but a new note begins with the right values
    auto turn = [this, n] (float& now, float goal, float seconds)
    {
        const float most = (float) n / (seconds * (float) sampleRate);
        now = firstBlock || std::fabs (goal - now) <= most ? goal : goal > now ? now + most : now - most;
    };
    auto src = [this] (ModSource m) -> float& { return sources[(size_t) m]; };
    auto follow = [&] (ModSource m, float goal) { src (m) += (firstBlock ? 1.0f : (float) n / (kControllerSeconds * (float) sampleRate)) * (goal - src (m)); };
    follow (ModSource::Velocity, velocity);
    follow (ModSource::ModWheel, g.modWheel);
    follow (ModSource::Aftertouch, g.aftertouch);
    follow (ModSource::PitchBend, g.pitchBend);
    follow (ModSource::Expression, g.expression);
    if (held) // they stay at their last value once the key is up
    {
        turn (src (ModSource::StepVelocity), g.stepVelocity, kStepSeconds);
        turn (src (ModSource::StepHold), g.stepHold, kStepSeconds);
    }
    src (ModSource::KeyTrack) = (pitch - 9.0f) * (1.0f / (12.0f * kModOctaves));
    src (ModSource::AmpEnvA) = env[0][ni - 1];
    src (ModSource::AmpEnvB) = env[1][ni - 1];
    src (ModSource::ModEnv1) = modEnv[0].advance (n);
    src (ModSource::ModEnv2) = modEnv[1].advance (n);
    src (ModSource::NoteRandom) = noteRandom;

    // The LFOs can be modulated themselves, even by each other. They go by the end of the previous block
    if (firstBlock) mods.evaluate (s, sources);
    for (size_t l = 0; l < 2; ++l)
    {
        const auto& ls = s.lfo[l];
        if (ls.trigger == LfoTrigger::Poly)
        {
            const float rate = ls.modulatedRate (g.bpm, mods[l == 0 ? ModDest::Lfo1Rate : ModDest::Lfo2Rate]);
            lfoValue[l] = ls.output (lfo[l].process (ls.wave, rate, n), mods[l == 0 ? ModDest::Lfo1Gain : ModDest::Lfo2Gain]);
        }
        else
        {
            if (std::exchange (lfoRestarts[l], g.lfoRestarts[l]) != g.lfoRestarts[l]) lfoRest[l] = lfoValue[l] - g.sharedLfo[l];
            turn (lfoRest[l], 0.0f, kSwitchSeconds);
            lfoValue[l] = g.sharedLfo[l] + lfoRest[l];
        }
        sources[(size_t) ModSource::Lfo1 + l] = lfoValue[l];
    }
    mods.evaluate (s, sources);

    //==== What actually needs rendering
    for (size_t o = 0; o < osc.size(); ++o) turn (polarity[o], s.osc[o].polarity, kSwitchSeconds);
    const auto inputStart = inputLevel;
    float gainEnd[kNumParts];
    bool renderPart[kNumParts], renderOsc[kNumParts] {};
    for (int i = 0; i < kNumParts; ++i)
    {
        turn (partLevel[(size_t) i], s.partOn[(size_t) i] ? 1.0f : 0.0f, kSwitchSeconds);
        gainEnd[i] = partLevel[(size_t) i] * std::clamp (s.mix[(size_t) i] + mods.part (ModDest::MixA, i), 0.0f, kMostGain);
        if (firstBlock) partGain[(size_t) i] = gainEnd[i];
        renderPart[i] = envPeak[i] > 0.0f && (gainEnd[i] > 0.0f || partGain[(size_t) i] > 0.0f);
        for (size_t k = 0; k < kNumParts; ++k)
        {
            float& level = inputLevel[(size_t) i][k];
            turn (level, s.filter[(size_t) i].input[k] ? 1.0f : 0.0f, kSwitchSeconds);
            renderOsc[k] = renderOsc[k] || (renderPart[i] && (level > 0.0f || inputStart[(size_t) i][k] > 0.0f));
        }
    }

    if (renderPart[0] || renderPart[1])
    {
        //==== Oscillators
        alignas (16) float oscL[kNumParts][kMaxInternalBlock] {}, oscR[kNumParts][kMaxInternalBlock] {};
        const float basePitch = bentPitch + drift + s.tuneSemitones;
        for (int o = 0; o < kNumOscillators; ++o)
        {
            const int part = o / 2;
            const auto& os = s.osc[(size_t) o];
            OscBlock b;
            b.wave = os.wave;
            b.voices = os.voices;
            b.freqHz = noteToHz (basePitch + os.semitones + mods.part (ModDest::PitchA, part));
            b.detune = clamp01 (os.detune + mods.part (ModDest::DetuneA, part));
            b.stereo = os.stereo;
            b.pan = std::clamp (os.pan + mods.part (ModDest::PanA, part), -1.0f, 1.0f);
            b.gain = polarity[(size_t) o] * std::clamp (os.volume + mods.part (ModDest::VolumeA, part), 0.0f, kMostGain);
            if (! renderOsc[part]) b.gain = 0.0f; // costs next to nothing, and it stays in step with the others
            b.phaseMod = mods.part (ModDest::PhaseA, part);
            b.width = std::clamp (os.width + mods.part (ModDest::WidthA, part), -1.0f, 1.0f);
            osc[(size_t) o].process (b, oscL[part], oscR[part], ni, internalRate, maxPartial);
        }

        for (int i = 0; i < kNumParts; ++i)
            for (int k = 0; k < ni; ++k)
            {
                oscL[i][k] *= env[i][k];
                oscR[i][k] *= env[i][k];
            }

        //==== Filter routing: A only, B only, both or nothing into each filter
        alignas (16) float fltL[kNumParts][kMaxInternalBlock], fltR[kNumParts][kMaxInternalBlock];
        FilterBlock fb[kNumParts];
        for (int i = 0; i < kNumParts; ++i)
        {
            const auto& f = s.filter[(size_t) i];
            const auto& end = inputLevel[(size_t) i];
            const auto& start = firstBlock ? end : inputStart[(size_t) i];
            const float da = (end[0] - start[0]) / (float) ni, db = (end[1] - start[1]) / (float) ni;
            for (int k = 0; k < ni; ++k)
            {
                const float a = start[0] + da * (float) (k + 1), b = start[1] + db * (float) (k + 1);
                fltL[i][k] = a * oscL[0][k] + b * oscL[1][k];
                fltR[i][k] = a * oscR[0][k] + b * oscR[1][k];
            }
            fb[i].type = f.type;
            fb[i].slope24 = f.slope24;
            fb[i].cutoffHz = noteToHz (std::clamp (f.cutoffNote + s.keytrack * (bentPitch - 60.0f) + mods.part (ModDest::CutoffA, i), kLowestCutoff, kHighestCutoff));
            fb[i].reso = std::clamp (f.reso + mods.part (ModDest::ResoA, i) + s.ctrlReso, 0.0f, kMostReso);
            fb[i].drive = f.drive;
        }
        filter.process (fb[0], fb[1], s.warmDrive, internalRate, fltL[0], fltR[0], fltL[1], fltR[1], ni);

        //==== Amplitude envelopes and part mixer
        for (int i = 0; i < kNumParts; ++i)
        {
            if (! renderPart[i]) continue;
            const float g0 = partGain[(size_t) i], dg = (gainEnd[i] - g0) / (float) ni;
            for (int k = 0; k < ni; ++k)
            {
                const float amp = env[i][k] * (g0 + dg * (float) (k + 1));
                busL[k] += fltL[i][k] * amp;
                busR[k] += fltR[i][k] * amp;
            }
        }
    }

    for (int i = 0; i < kNumParts; ++i) partGain[(size_t) i] = gainEnd[i];
    firstBlock = false;

    // A part that cannot be heard must not keep the note alive
    active = (partLevel[0] > 0.0f && ampEnv[0].isActive()) || (partLevel[1] > 0.0f && ampEnv[1].isActive());
    if (! active) held = dying = false;
}

} // namespace miguelo
