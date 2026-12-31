// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt

#include "Engine.h"

#include <utility>

namespace miguelo
{
namespace
{
struct Connection { int source, dest, amount; }; // the source is -1 where it is always the same

constexpr auto kConnections = []
{
    std::array<Connection, 2 * (2 + 2 + kNumMiscSlots)> all {};
    size_t n = 0;
    for (int i = 0; i < 2; ++i)
    {
        all[n++] = { -1, modEnvParam (i, MenvDest1), modEnvParam (i, MenvAmount1) };
        all[n++] = { -1, modEnvParam (i, MenvDest2), modEnvParam (i, MenvAmount2) };
        all[n++] = { -1, lfoParam (i, LfoDest1), lfoParam (i, LfoAmount1) };
        all[n++] = { -1, lfoParam (i, LfoDest2), lfoParam (i, LfoAmount2) };
    }
    for (int row = 0; row < kNumMiscSlots; ++row)
    {
        all[n++] = { miscParam (row, MiscSource), miscParam (row, MiscDest1), miscParam (row, MiscAmount1) };
        all[n++] = { miscParam (row, MiscSource), miscParam (row, MiscDest2), miscParam (row, MiscAmount2) };
    }
    return all;
}();
} // namespace

//==============================================================================
void Engine::prepare (double newSampleRate, int)
{
    UnisonOscillator::initialiseTables();
    sampleRate = newSampleRate;

    distortion.prepare (sampleRate);
    phaser.prepare (sampleRate);
    chorus.prepare (sampleRate);
    equalizer.prepare (sampleRate);
    reverb.prepare (sampleRate);
    delay.prepare (sampleRate);
    compressor.prepare (sampleRate);
    arp.prepare (sampleRate);
    for (uint32_t l = 0; l < 2; ++l)
    {
        sharedLfo[l].prepare (sampleRate);
        sharedLfo[l].reset (0.0, l + 1); // always the same random sequence: every bounce sounds alike
    }
    mainVolume.prepare (sampleRate, 10.0f);
    cut.prepare (sampleRate, 1.5f);

    if (activeQuality < 0) getDefaultValues (target.data());
    activeQuality = -1; // forces applyQuality()
    snapParams = true;
    setParams (std::array<float, (size_t) kNumParams> (target).data());
    reset();
}

void Engine::reset()
{
    for (auto& v : voices) v.reset();
    decimator.reset();
    distortion.reset();
    phaser.reset();
    chorus.reset();
    equalizer.reset();
    reverb.reset();
    delay.reset();
    compressor.reset();
    arp.reset();
    numKeys = 0;
    sustained.fill (false);
    sustainDown = false;
    lastNotePitch = -1.0f;
    lastSources.fill (0.0f);
    globalMods.v.fill (0.0f);
    global.stepVelocity = global.stepHold = 0.0f;
    snapParams = true;
    cut.snap (0.0f);
    lastOutput = {};
}

double Engine::tailSeconds() const
{
    float release = 0.0f;
    for (int i = 0; i < kNumParts; ++i) release = std::max (release, p[(size_t) ampEnvParam (i, AmpRelease)]);
    double tail = 0.001 * release;

    if (p[(size_t) chorusParam (ChoOn)] >= 0.5f)
    {
        // The longest way through the lines, and as many rounds as it takes to lose 60 dB
        const double ms = p[(size_t) chorusParam (ChoDelay)], tap = p[(size_t) chorusParam (ChoDual)] >= 0.5f ? Chorus::kSecondTap : 1.0;
        const double longest = 0.001 * (tap * ms + Chorus::swingMs (ms, p[(size_t) chorusParam (ChoRate)], 0.01 * p[(size_t) chorusParam (ChoDepth)]));
        const double feedback = std::max (0.001, 0.01 * (double) Chorus::kMaxLoopGain * p[(size_t) chorusParam (ChoFeedback)]);
        tail += longest * (1.0 - 3.0 / std::log10 (feedback));
    }
    if (p[(size_t) reverbParam (RevOn)] >= 0.5f)
        tail += std::min (120.0, 0.4 + (double) Reverb::decaySeconds (0.01f * p[(size_t) reverbParam (RevSize)]));
    if (p[(size_t) delayParam (DlyOn)] >= 0.5f)
    {
        // The first echo and as many repeats as it takes to lose 60 dB
        const double longest = 0.001 * (double) std::max (delayTimeMs (DlyDivL, DlyMsL), delayTimeMs (DlyDivR, DlyMsR));
        const double feedback = std::clamp (0.01 * (double) p[(size_t) delayParam (DlyFeedback)], 0.001, 0.999);
        tail += std::min (120.0, longest * (1.0 - 3.0 / std::log10 (feedback)));
    }
    return tail;
}

//==============================================================================
void Engine::setParams (const float* values, int samplesToNext)
{
    bool anySounding = false;
    for (const auto& v : voices) anySounding = anySounding || v.isActive();
    const bool isFirst = std::exchange (snapParams, false);

    const uint32_t toCome = connectionsToCome.load();
    const auto isMade = [this] (const Connection& c) { return (c.source < 0 || p[(size_t) c.source] > 0.0f) && p[(size_t) c.dest] > 0.0f; };
    std::array<bool, kConnections.size()> wasMade {};
    if (toCome != 0) std::transform (kConnections.begin(), kConnections.end(), wasMade.begin(), isMade);

    bool changed = false;
    for (int i = 0; i < kNumParams; ++i)
    {
        const auto k = (size_t) i;
        const float value = values[sourceOf (i, values)];
        const bool moves = value != target[k], goesOn = moved[k], snap = isFirst || ! (anySounding || goesOn || (lineLeft[k] > 0 && ! moves));
        if (samplesToNext > 0) moved[k] = moves;
        if (! moves && ! (snap && p[k] != target[k])) continue;
        const auto& info = paramInfo (i);
        if (const float goal = sanitiseValue (info, value); std::exchange (target[k], goal) != goal)
        {
            glideLeft[k] = std::max (kGlideSeconds * (float) sampleRate, goesOn ? (float) samplesToNext : 0.0f);
            lineLeft[k] = 0;
        }

        if (snap || info.type != ParamType::Float)
        {
            changed = changed || p[k] != target[k];
            p[k] = target[k];
        }
        else if (p[k] != target[k])
            startGliding (i);
    }
    for (uint32_t c = 0; toCome != 0 && c < kConnections.size(); ++c)
    {
        const uint32_t bit = 1u << c;
        if ((toCome & bit) == 0 || ! isMade (kConnections[c])) continue;
        const auto k = (size_t) kConnections[c].amount;
        if (! wasMade[c] && p[k] != target[k] && lineLeft[k] == 0) p[k] = 0.0f;
        connectionsToCome.fetch_and (~bit);
    }
    if (isFirst) { numGliding = 0; lineLeft.fill (0); }
    if (isFirst) mainVolume.snap (mainGain (p[(size_t) mixerParam (MixMain)])); // later there may be tails, which must not jump
    if (changed || patch.revision == 0) decodeParams();
    const int quality = alwaysUltra ? (int) Quality::Ultra : (int) p[(size_t) globalParam (GloQuality)];
    if (activeQuality != quality) applyQuality (quality);
}

void Engine::bringIn (int amountParam) noexcept
{
    for (uint32_t c = 0; c < kConnections.size(); ++c)
        if (kConnections[c].amount == amountParam) connectionsToCome.fetch_or (1u << c);
}

void Engine::moveParam (const float* values, int index, int samples)
{
    bool isLine = paramInfo (index).type == ParamType::Float;
    for (const int i : { index, index + kAmpStride }) // while the amp envelopes are linked, that of part B as well
        if (isLine && i < kNumParams && sourceOf (i, values) == index) isLine = startLine (i, values[index], samples);
    if (! isLine) setParams (values);
}

/** False if that is a jump. */
bool Engine::startLine (int index, float value, int samples)
{
    const auto k = (size_t) index;
    const auto& info = paramInfo (index);
    const float goal = sanitiseValue (info, value), glide = kGlideSeconds * (float) sampleRate;
    const float from = valueToNormalised (info, target[k]), to = valueToNormalised (info, goal);
    moved[k] = false; // that is for values without times of their own
    if (std::fabs (to - from) * glide > (float) samples) return false;

    if (lineLeft[k] == 0) line[k] = from;
    lineLeft[k] = std::max (samples, (int) std::ceil (std::fabs (to - line[k]) * glide)); // what is left of the line before takes its time, too
    target[k] = goal;
    startGliding (index);
    return true;
}

void Engine::startGliding (int index)
{
    const auto end = gliding.begin() + numGliding;
    if (std::find (gliding.begin(), end, index) == end) gliding[(size_t) numGliding++] = index;
}

/** Moves the values that are on their way by n samples, in knob space so every curve feels even. */
void Engine::smoothParams (int n)
{
    if (numGliding == 0) return;
    int kept = 0;
    for (int g = 0; g < numGliding; ++g)
    {
        const int i = gliding[(size_t) g];
        const auto k = (size_t) i;
        const auto& info = paramInfo (i);
        const float goal = valueToNormalised (info, target[k]);
        const float from = lineLeft[k] > 0 ? line[k] : goal, to = lineLeft[k] > n ? lerp (from, goal, (float) n / (float) lineLeft[k]) : goal;
        line[k] = to;
        lineLeft[k] = std::max (0, lineLeft[k] - n);

        // What a glide still has to go is the distance from the line, also while that moves on
        const float part = glideLeft[k] > (float) n ? (float) n / glideLeft[k] : 1.0f;
        glideLeft[k] -= (float) n;
        if (lineLeft[k] == 0 && (part >= 1.0f || p[k] == target[k]))
            p[k] = target[k];
        else
        {
            // A line that comes back right after a jump does not take the value along, away from both
            const float before = valueToNormalised (info, p[k]), next = part < 1.0f ? lerp (before, from, part) + (to - from) : to;
            p[k] = normalisedToValue (info, std::clamp (next, std::min (before, to), std::max (before, to)));
            gliding[(size_t) kept++] = i;
        }
    }
    numGliding = kept;
    decodeParams();
}

void Engine::decodeParams()
{
    const bool wasMono = patch.monoLegato, wasOn = arpSettings.on;
    const std::array<LfoTrigger, 2> before { patch.lfo[0].trigger, patch.lfo[1].trigger };
    patch.decode (p.data());
    for (uint32_t l = 0; l < 2; ++l) // the same random sequence as after prepare(), whatever Mono notes have left behind
        if (patch.lfo[l].trigger == LfoTrigger::Free && before[l] != LfoTrigger::Free) sharedLfo[l].reset (0.0, l + 1);
    if (patch.monoLegato && ! wasMono) // from now on there is one voice, so nobody would release the others
    {
        const Voice* newest = nullptr;
        for (const auto& v : voices)
            if (v.isHeld() && (newest == nullptr || v.getOrder() > newest->getOrder())) newest = &v;
        for (auto& v : voices)
            if (v.isHeld() && &v != newest) v.release();
    }

    auto at = [this] (int q) { return p[(size_t) arpParam (q)]; };
    arpSettings.on = at (ArpOn) >= 0.5f;
    arpSettings.modulates = std::any_of (patch.routes.begin(), patch.routes.begin() + patch.numRoutes, [] (const PatchSettings::Route& r)
                                         { return r.source == ModSource::StepVelocity || r.source == ModSource::StepHold; });
    arpSettings.mode = (ArpMode) (int) at (ArpModeSel);
    arpSettings.sync = at (ArpSync) >= 0.5f;
    arpSettings.division = arpDivision ((int) at (ArpDivision));
    arpSettings.timeMs = at (ArpTimeMs);
    arpSettings.gate = 0.01f * at (ArpGate);
    arpSettings.swing = 0.01f * p[(size_t) kArpSwingParam];
    arpSettings.octaves = (int) at (ArpOctaves);
    arpSettings.wrap = (int) at (ArpWrap);
    arpSettings.velocityMode = (ArpVelocity) (int) at (ArpVelocityMode);
    for (int s = 0; s < kNumArpSteps; ++s)
    {
        auto& step = arpSettings.steps[s];
        step.velocity = (int) p[(size_t) arpStepParam (s, StepVelocity)];
        step.transpose = (int) p[(size_t) arpStepParam (s, StepTranspose)];
        step.hold = p[(size_t) arpStepParam (s, StepHold)] >= 0.5f;
    }
    if (arpSettings.on && ! wasOn) releaseAllNotes(); // the arpeggiator takes over the held keys
    if (! arpSettings.on && wasOn) // its last notes end now, before any new key
    {
        const int count = arp.process (arpSettings, transportNow(), 0, arpEvents.data(), Arpeggiator::kMaxEvents);
        for (int e = 0; e < count; ++e) stopNote (arpEvents[(size_t) e].note);
    }
}

void Engine::applyQuality (int quality)
{
    const bool prepared = std::exchange (activeQuality, quality) >= 0;
    const int wanted = 1 << std::clamp (quality, 0, 2);
    // At high host rates the voices already have all the headroom they need
    const int factor = sampleRate >= 176000.0 ? 1 : sampleRate >= 88000.0 ? std::max (1, wanted / 2) : wanted;
    if (prepared && factor == oversampling) return; // what sounds goes on

    oversampling = factor;
    for (auto& v : voices) v.prepare (sampleRate, oversampling, std::min (0.5 * sampleRate, 22000.0));
    decimator.prepare (oversampling);
}

//==============================================================================
void Engine::setTransport (const Transport& t)
{
    transport = t;
    samplesSinceTransport = 0.0;
}

Transport Engine::transportNow() const
{
    auto t = transport;
    if (t.playing) t.ppq += samplesSinceTransport * t.bpm / (60.0 * sampleRate);
    return t;
}

//==============================================================================
void Engine::noteOn (int note, float velocity)
{
    if (note < 0 || note > 127) return;
    if (velocity <= 0.0f) { noteOff (note); return; }
    velocity = std::min (velocity, 1.0f);

    sustained[(size_t) note] = false;
    arp.keyDown (note, velocity);
    if (! arpSettings.on) startNote (note, velocity);
}

void Engine::noteOff (int note)
{
    if (note < 0 || note > 127) return;
    arp.keyUp (note);
    if (arpSettings.on) return;

    if (sustainDown) sustained[(size_t) note] = true;
    else             stopNote (note);
}

void Engine::sustainPedal (bool down)
{
    sustainDown = down;
    arp.setSustain (down);
    if (down) return;
    const auto released = std::exchange (sustained, {});
    const auto stack = keys; // oldest first, so that Mono Legato does not fall back to a key that ends as well
    for (int k = 0, count = numKeys; k < count; ++k)
        if (const int note = stack[(size_t) k].note; released[(size_t) note]) stopNote (note);
}

void Engine::pitchBend (float v)  { global.pitchBend = std::clamp (v, -1.0f, 1.0f); }
void Engine::aftertouch (float v) { global.aftertouch = std::clamp (v, 0.0f, 1.0f); }
void Engine::expression (float v) { global.expression = std::clamp (v, 0.0f, 1.0f); }

void Engine::modWheel (float v)
{
    global.modWheel = std::clamp (v, 0.0f, 1.0f);
    telem.modWheel.store (global.modWheel, std::memory_order_relaxed); // not with the others: the session saves it, which may be before anything is rendered
}

void Engine::allNotesOff()
{
    arp.allKeysUp();
    releaseAllNotes();
}

void Engine::allSoundOff()
{
    // At once, so that a note at the same position finds everything clean; only the step that this leaves in the output
    // is rounded off. The pedal is no sound: it stays where the foot is. Values that were on their way have arrived.
    const auto stood = lastOutput;
    const bool pedal = sustainDown;
    reset();
    setParams (std::array<float, (size_t) kNumParams> (target).data());
    sustainPedal (pedal);
    lastOutput = cutFrom = stood; // hosts send this on all 16 channels in a row
    cut.snap (1.0f);
    cut.setTarget (0.0f);
}

void Engine::releaseAllNotes()
{
    numKeys = 0;
    sustained.fill (false);
    for (auto& v : voices)
        if (v.isHeld()) v.release();
}

//==============================================================================
Voice* Engine::newestVoice()
{
    Voice* newest = nullptr;
    for (auto& v : voices)
        if (v.isActive() && ! v.isDying() && (newest == nullptr || v.getOrder() > newest->getOrder()))
            newest = &v;
    return newest;
}

/** Frees a slot within the polyphony limit. Quiet released notes go first, then the oldest held one. */
Voice& Engine::allocateVoice (int polyphony)
{
    for (;;)
    {
        int sounding = 0;
        Voice* victim = nullptr;
        for (auto& v : voices)
        {
            if (! v.isActive() || v.isDying()) continue;
            ++sounding;
            if (victim == nullptr
                || (v.isHeld() == victim->isHeld() ? (v.isHeld() ? v.getOrder() < victim->getOrder() : v.getLevel() < victim->getLevel())
                                                   : ! v.isHeld()))
                victim = &v;
        }
        if (sounding < polyphony) break;
        victim->kill();
    }

    Voice* slot = nullptr;
    for (auto& v : voices)
    {
        if (! v.isActive()) return v;
        if (v.isDying() && (slot == nullptr || v.getLevel() < slot->getLevel())) slot = &v;
    }
    return *slot; // every slot busy: reuse the quietest one that was already fading out
}

void Engine::startNote (int note, float velocity)
{
    const bool overlapping = numKeys > 0;
    auto* newest = newestVoice();

    // Key stack, newest last
    const auto end = keys.begin() + numKeys;
    const auto same = std::find_if (keys.begin(), end, [note] (const Key& k) { return k.note == note; });
    if (same != end) { std::rotate (same, same + 1, end); --numKeys; }
    keys[(size_t) numKeys++] = { note, velocity };

    const float from = newest != nullptr ? newest->getPitch() : lastNotePitch;
    lastNotePitch = (float) note;

    telem.noteOnCount.fetch_add (1, std::memory_order_relaxed);
    telem.lastNote.store (note, std::memory_order_relaxed);
    telem.lastVelocity.store (velocity, std::memory_order_relaxed);

    if (patch.monoLegato && newest != nullptr && newest->isHeld() && overlapping)
    {
        newest->glideTo (note, velocity, patch);
        return;
    }

    // The same key again without a note-off in between: do not leave the first one hanging
    for (auto& v : voices)
        if (v.isHeld() && v.getNote() == note) v.release();

    const bool glide = patch.portaMs > 0.0f && from >= 0.0f && (patch.portaMode == PortaMode::Slide || overlapping);
    for (size_t l = 0; l < 2; ++l)
        if (patch.lfo[l].trigger == LfoTrigger::Mono)
        {
            sharedLfo[l].reset (0.0, rng.nextU32());
            ++global.lfoRestarts[l];
        }

    auto& voice = allocateVoice (patch.monoLegato ? 1 : patch.polyphony);
    voice.start (note, velocity, glide ? from : -1.0f, ++noteCounter, patch, global, rng);
}

void Engine::stopNote (int note)
{
    const auto end = keys.begin() + numKeys;
    const auto it = std::find_if (keys.begin(), end, [note] (const Key& k) { return k.note == note; });
    if (it != end) { std::rotate (it, it + 1, end); --numKeys; }

    if (patch.monoLegato && numKeys > 0)
    {
        auto* v = newestVoice();
        if (v != nullptr && v->isHeld())
        {
            const auto& back = keys[(size_t) numKeys - 1]; // fall back to the key still held
            if (v->getNote() != back.note) v->glideTo (back.note, back.velocity, patch);
            lastNotePitch = (float) back.note;
            return;
        }
    }
    for (auto& v : voices)
        if (v.isHeld() && v.getNote() == note) v.release();
}

//==============================================================================
void Engine::process (float* left, float* right, int n)
{
    const ScopedFlushDenormals noDenormals;
    while (n > 0)
    {
        const int chunk = std::min (n, kChunk);
        renderNotes (left, right, chunk);
        processEffects (left, right, chunk);
        publishTelemetry (left, right, chunk);
        left += chunk;
        right += chunk;
        n -= chunk;
    }
}

void Engine::renderNotes (float* left, float* right, int n)
{
    while (n > 0)
    {
        const int block = std::min (n, kControlBlock);
        const int numEvents = arp.process (arpSettings, transportNow(), block, arpEvents.data(), Arpeggiator::kMaxEvents);
        int pos = 0;
        for (int e = 0; e < numEvents; ++e)
        {
            const auto& ev = arpEvents[(size_t) e];
            const int offset = std::clamp (ev.offset, pos, block);
            if (offset > pos)
            {
                renderControlBlock (left + pos, right + pos, offset - pos);
                pos = offset;
            }
            if (ev.on)
            {
                global.stepVelocity = arp.currentStepVelocity();
                global.stepHold = arp.currentStepHold() ? 1.0f : 0.0f;
                startNote (ev.note, ev.velocity);
            }
            else
                stopNote (ev.note);
        }
        global.stepVelocity = arp.currentStepVelocity();
        global.stepHold = arp.currentStepHold() ? 1.0f : 0.0f;
        if (pos < block) renderControlBlock (left + pos, right + pos, block - pos);

        left += block;
        right += block;
        n -= block;
    }
}

/** Shared LFOs, and the modulation of everything that exists once per instance (effects, shared LFO
    rates), which follows the newest note. */
void Engine::updateGlobalModulation (int n)
{
    const auto now = transportNow();
    global.bpm = now.bpm;
    for (size_t l = 0; l < 2; ++l)
    {
        const auto& s = patch.lfo[l];
        if (s.trigger == LfoTrigger::Poly) continue;

        const float modulation = globalMods[l == 0 ? ModDest::Lfo1Rate : ModDest::Lfo2Rate];
        if (s.trigger == LfoTrigger::Free && s.sync && now.playing && modulation == 0.0f)
            sharedLfo[l].setPosition (now.ppq / kTempoDivisions[s.division].quarterNotes);
        global.sharedLfo[l] = s.output (sharedLfo[l].process (s.wave, s.modulatedRate (now.bpm, modulation), n), globalMods[l == 0 ? ModDest::Lfo1Gain : ModDest::Lfo2Gain]);
    }
}

void Engine::renderControlBlock (float* left, float* right, int n)
{
    smoothParams (n);
    updateGlobalModulation (n);

    const int ni = n * oversampling;
    std::fill (busL.begin(), busL.begin() + ni, 0.0f);
    std::fill (busR.begin(), busR.begin() + ni, 0.0f);

    for (auto& v : voices)
        if (v.isActive()) v.render (patch, global, busL.data(), busR.data(), n);
    decimator.process (busL.data(), busR.data(), left, right, n);

    if (auto* newest = newestVoice())
    {
        lastSources = newest->getSources();
        for (size_t l = 0; l < 2; ++l) telem.lfo[l].store (newest->getLfoValues()[l], std::memory_order_relaxed);
    }
    else
    {
        auto src = [this] (ModSource m) -> float& { return lastSources[(size_t) m]; };
        src (ModSource::ModWheel) = global.modWheel;
        src (ModSource::Aftertouch) = global.aftertouch;
        src (ModSource::PitchBend) = global.pitchBend;
        src (ModSource::Expression) = global.expression;
        src (ModSource::AmpEnvA) = src (ModSource::AmpEnvB) = src (ModSource::ModEnv1) = src (ModSource::ModEnv2) = 0.0f;
        for (size_t l = 0; l < 2; ++l)
            if (patch.lfo[l].trigger != LfoTrigger::Poly)
            {
                lastSources[(size_t) ModSource::Lfo1 + l] = global.sharedLfo[l];
                telem.lfo[l].store (global.sharedLfo[l], std::memory_order_relaxed);
            }
    }
    globalMods.evaluate (patch, lastSources);
    samplesSinceTransport += n;
}

//==============================================================================
/** Time of one side of the delay, synced to the tempo or free. */
float Engine::delayTimeMs (DelayParam division, DelayParam ms) const
{
    if (p[(size_t) delayParam (DlySync)] < 0.5f) return p[(size_t) delayParam (ms)];
    return std::min (kMaxDelayMs, (float) (1000.0 * divisionToSeconds (delayDivision ((int) p[(size_t) delayParam (division)]), transport.bpm)));
}

void Engine::processEffects (float* left, float* right, int n)
{
    auto on = [this] (int i) { return p[(size_t) i] >= 0.5f; };
    auto percent = [this] (int i) { return 0.01f * p[(size_t) i]; };
    auto modulated = [&] (int i, ModDest d) { return std::clamp (percent (i) + globalMods[d], 0.0f, 1.0f); };

    DistortionSettings di;
    di.on = on (distParam (DistOn));
    di.type = (DistType) (int) p[(size_t) distParam (DistTypeSel)];
    di.amount = modulated (distParam (DistAmount), ModDest::DistAmount);
    di.mix = percent (distParam (DistMix));
    distortion.process (left, right, n, di);

    PhaserSettings ph;
    ph.on = on (phaserParam (PhsOn));
    ph.centerHz = p[(size_t) phaserParam (PhsFreq)] * std::exp2 (kPhaserModOctaves * globalMods[ModDest::PhaserFreq]);
    ph.spread = percent (phaserParam (PhsSpread));
    ph.lrOffset = percent (phaserParam (PhsOffset));
    ph.width = percent (phaserParam (PhsWidth));
    ph.rateHz = on (phaserParam (PhsSync)) ? (float) (1.0 / divisionToSeconds ((int) p[(size_t) phaserParam (PhsDivision)], transport.bpm))
                                           : p[(size_t) phaserParam (PhsRate)];
    ph.lfoGain = percent (phaserParam (PhsGain));
    ph.feedback = percent (phaserParam (PhsFeedback));
    ph.mix = percent (phaserParam (PhsMix));
    phaser.process (left, right, n, ph);

    ChorusSettings ch;
    ch.on = on (chorusParam (ChoOn));
    ch.delayMs = p[(size_t) chorusParam (ChoDelay)];
    ch.rateHz = p[(size_t) chorusParam (ChoRate)];
    ch.depth = percent (chorusParam (ChoDepth));
    ch.feedback = percent (chorusParam (ChoFeedback));
    ch.width = percent (chorusParam (ChoWidth));
    ch.dual = on (chorusParam (ChoDual));
    ch.mix = percent (chorusParam (ChoMix));
    chorus.process (left, right, n, ch);

    EqSettings eq;
    eq.on = on (eqParam (EqOn));
    eq.twoPole = on (eqParam (EqModeSel));
    eq.bassDb = p[(size_t) eqParam (EqBass)];
    eq.bassHz = p[(size_t) eqParam (EqBassFreq)];
    eq.trebleDb = p[(size_t) eqParam (EqTreble)];
    eq.trebleHz = p[(size_t) eqParam (EqTrebleFreq)];
    equalizer.process (left, right, n, eq);

    ReverbSettings rv;
    rv.on = on (reverbParam (RevOn));
    rv.predelayMs = p[(size_t) reverbParam (RevPredelay)];
    rv.damp = percent (reverbParam (RevDamp));
    rv.size = percent (reverbParam (RevSize));
    rv.width = percent (reverbParam (RevWidth));
    rv.mix = modulated (reverbParam (RevMix), ModDest::ReverbMix);
    reverb.process (left, right, n, rv);

    DelaySettings dl;
    dl.on = on (delayParam (DlyOn));
    dl.timeLeftMs = delayTimeMs (DlyDivL, DlyMsL);
    dl.timeRightMs = delayTimeMs (DlyDivR, DlyMsR);
    dl.feedback = percent (delayParam (DlyFeedback));
    dl.pingPong = on (delayParam (DlyPingPong));
    dl.spread = percent (delayParam (DlySpread));
    dl.width = percent (delayParam (DlyWidth));
    dl.lowCutHz = p[(size_t) delayParam (DlyLowCut)];
    dl.highCutHz = p[(size_t) delayParam (DlyHighCut)];
    dl.smear = percent (delayParam (DlySmear));
    dl.mix = modulated (delayParam (DlyMix), ModDest::DelayMix);
    delay.process (left, right, n, dl);

    CompressorSettings co;
    co.on = on (compParam (CmpOn));
    co.thresholdDb = p[(size_t) compParam (CmpThreshold)];
    co.ratio = p[(size_t) compParam (CmpRatio)];
    co.attackMs = p[(size_t) compParam (CmpAttack)];
    co.releaseMs = p[(size_t) compParam (CmpRelease)];
    co.gainDb = p[(size_t) compParam (CmpGain)];
    compressor.process (left, right, n, co);

    mainVolume.setTarget (mainGain (p[(size_t) mixerParam (MixMain)]));
    float check = 0.0f;
    for (int i = 0; i < n; ++i)
    {
        const float g = mainVolume.next(), c = cut.next();
        left[i] = g * left[i] + c * cutFrom[0];
        right[i] = g * right[i] + c * cutFrom[1];
        check += left[i] * 0.0f + right[i] * 0.0f; // stays 0 unless something is infinite or NaN
    }

    if (check != 0.0f || check != check)
    {
        // Never let a numerical accident reach the speakers or poison the effect tails
        reset();
        std::fill (left, left + n, 0.0f);
        std::fill (right, right + n, 0.0f);
    }
    lastOutput = { left[n - 1], right[n - 1] };
}

//==============================================================================
void Engine::publishTelemetry (const float* left, const float* right, int n)
{
    constexpr auto relaxed = std::memory_order_relaxed;
    telem.pushAudio (left, right, n);

    int active = 0, held = 0, perNote = 0;
    uint64_t down[2] {};
    for (const auto& v : voices)
    {
        if (! v.isActive() || v.isDying()) continue;
        ++active;
        if (v.isHeld())
        {
            ++held;
            down[v.getNote() / 64] |= 1ull << (v.getNote() % 64);
        }
    }
    for (const auto& o : patch.osc) perNote += o.voices;

    telem.activeNotes.store (active, relaxed);
    telem.heldNotes.store (held, relaxed);
    telem.activeUnisonVoices.store (active * perNote, relaxed);
    telem.maxUnisonVoices.store ((patch.monoLegato ? 1 : patch.polyphony) * perNote, relaxed);
    telem.soundingKeys[0].store (down[0], relaxed);
    telem.soundingKeys[1].store (down[1], relaxed);
    telem.pitchBend.store (global.pitchBend, relaxed);
    telem.aftertouch.store (global.aftertouch, relaxed);
    telem.arpStep.store (arpSettings.on ? arp.currentStep() : -1, relaxed);
    for (size_t d = 0; d < telem.modulation.size(); ++d) telem.modulation[d].store (globalMods.v[d], relaxed);
    telem.bpm.store ((float) transport.bpm, relaxed);
}

} // namespace miguelo
