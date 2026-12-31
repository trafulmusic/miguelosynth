// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt

#include "Arpeggiator.h"

namespace miguelo
{
namespace
{
constexpr int kNumNotes = 128;
constexpr int kPatternLimit = 1 << 30;    // steps: weeks at any speed
constexpr double kMinStepSamples = 64.0;  // only absurd tempos get here: every 2nd, 4th, ... grid line then
constexpr double kMinStepProgress = 0.45; // a step may end early on its grid line, but no earlier than this

bool isNote (int note) { return note >= 0 && note < kNumNotes; }

/** First whole sample at or after t. Forgives rounding errors, so that it does not matter how the time
    is cut into calls. */
int wholeSamples (double t) { return (int) std::clamp (std::ceil (t - 1.0e-4), 0.0, 1.0e9); }

/** Which of the ascending notes a melodic mode plays at the given step. */
int patternIndex (ArpMode mode, int position, int count)
{
    const int last = count - 1;
    const bool down = mode == ArpMode::Down || mode == ArpMode::DownUp || mode == ArpMode::DownUp2;
    const bool repeatsEnds = mode == ArpMode::UpDown2 || mode == ArpMode::DownUp2;
    const bool turns = repeatsEnds || mode == ArpMode::UpDown || mode == ArpMode::DownUp;

    const int cycle = ! turns ? count : repeatsEnds ? 2 * count : std::max (1, 2 * count - 2);
    int i = position % cycle;
    if (i > last) i = cycle - i - (repeatsEnds ? 1 : 0);
    return down ? last - i : i;
}
} // namespace

//==============================================================================
void Arpeggiator::prepare (double sampleRate)
{
    rate = sampleRate;
    reset();
}

void Arpeggiator::reset()
{
    numKeys = 0;
    pedal = silence = false;
    sounding.reset();
    stop();
    lastNote = -1;
    rng = {};
}

//==============================================================================
void Arpeggiator::keyDown (int note, float velocity)
{
    if (! isNote (note)) return;
    const auto end = keys.begin() + numKeys;
    const auto same = std::find_if (keys.begin(), end, [note] (const Key& k) { return k.note == note; });
    if (same != end) { std::rotate (same, same + 1, end); --numKeys; }
    keys[(size_t) numKeys++] = { note, velocity, true };
    lastVelocity = velocity;
}

void Arpeggiator::keyUp (int note)
{
    for (int i = 0; i < numKeys; ++i)
        if (keys[(size_t) i].note == note) keys[(size_t) i].down = false;
    if (! pedal) removeKeys (true);
}

void Arpeggiator::allKeysUp()
{
    removeKeys (false);
}

void Arpeggiator::setSustain (bool down)
{
    pedal = down;
    if (! pedal) removeKeys (true);
}

void Arpeggiator::removeKeys (bool onlyReleased)
{
    if (numKeys == 0) return;
    const auto end = keys.begin() + numKeys;
    numKeys = (int) (std::remove_if (keys.begin(), end, [=] (const Key& k) { return ! (onlyReleased && k.down); }) - keys.begin());
    silence = silence || numKeys == 0;
}

bool Arpeggiator::hasKeys() const { return numKeys > 0; }

//==============================================================================
int Arpeggiator::currentStep() const           { return step; }
float Arpeggiator::currentStepVelocity() const { return stepVelocity; }
bool Arpeggiator::currentStepHold() const      { return stepHold; }

//==============================================================================
int Arpeggiator::process (const ArpSettings& settings, const Transport& transport, int n, ArpEvent* events, int maxEvents)
{
    Output out { events, maxEvents };
    const bool run = hasKeys() && (settings.on || settings.modulates);
    if (! run || silence || settings.on != wasOn) stop();
    silence = false;
    wasOn = settings.on;
    sendNoteOffs (out, 0);
    if (! run) return out.count;

    const Clock clock = makeClock (settings, transport);
    if (! running) begin (clock);

    for (int pos = 0;;)
    {
        const double perSample = 1.0 / clock.samples (length);
        const double toStep = samplesToNextStep (clock, pos);
        const double toGateEnd = (std::max ((double) settings.gate, perSample) - progress) / perSample;
        const int stepAt = pos + wholeSamples (toStep);
        const int offAt = gateOpen && settings.gate < 1.0f ? pos + wholeSamples (toGateEnd) : stepAt;

        const int next = std::min ({ stepAt, offAt, n });
        const int skipped = next - pos;
        progress += skipped * perSample;
        pos = next;
        if (pos >= n) return out.count;

        if (pos == stepAt)
        {
            startStep (settings, out, pos);
            length = clock.nextStep;
            const double late = skipped - toStep; // less than one sample, except after a jump or a late key
            progress = late < 1.0 ? std::max (late, 0.0) / clock.samples (length) : 0.0;
        }
        else
        {
            gateOpen = false;
            ending = sounding;
            sendNoteOffs (out, pos);
        }
    }
}

Arpeggiator::Clock Arpeggiator::makeClock (const ArpSettings& settings, const Transport& transport) const
{
    Clock c;
    const double bpm = transport.bpm >= 1.0 ? std::min (transport.bpm, 1.0e4) : 1.0; // NaN becomes 1
    c.sampleRate = rate;
    c.quartersPerSample = bpm / (60.0 * rate);
    c.ppq = transport.ppq;
    c.onGrid = settings.sync && transport.playing && std::fabs (transport.ppq) < 1.0e9; // false for NaN as well
    c.nextStep.synced = settings.sync;
    c.nextStep.length = settings.sync ? kTempoDivisions[std::clamp (settings.division, 0, kNumTempoDivisions - 1)].quarterNotes
                                      : 0.001 * settings.timeMs;
    c.nextStep.length = std::max (1.0e-4, c.nextStep.length);
    while (c.samples (c.nextStep) < kMinStepSamples) c.nextStep.length *= 2.0;
    return c;
}

/** A pattern starts with an imaginary step that is over by now, or by the next grid line if that is closer
    than the one before. */
void Arpeggiator::begin (const Clock& c)
{
    running = true;
    length = c.nextStep;
    const double lines = c.ppq / length.length, late = lines - std::floor (lines);
    progress = c.onGrid && late >= 0.5 ? late : 1.0;
}

/** Back to idle. The notes that are still on get their note-off with the next sendNoteOffs(). */
void Arpeggiator::stop()
{
    running = gateOpen = stepHold = false;
    step = position = -1;
    pass = 0;
    stepVelocity = 1.0f;
    ending = sounding;
}

/** Zero or less means now. */
double Arpeggiator::samplesToNextStep (const Clock& c, int pos) const
{
    if (step < 0 && ! wasOn) return 0.0; // the note that goes with it has started already
    const double toEnd = (1.0 - progress) * c.samples (length);
    if (! c.onGrid) return toEnd;

    const double now = c.ppq + pos * c.quartersPerSample;
    double end = now + toEnd * c.quartersPerSample;
    if (length.synced) // back to its own grid after a late start or a jump
        end = std::ceil (end / length.length - (1.0 - kMinStepProgress)) * length.length;
    const double line = std::ceil (end / c.nextStep.length - 1.0e-6) * c.nextStep.length;
    return (line - now) / c.quartersPerSample;
}

//==============================================================================
void Arpeggiator::startStep (const ArpSettings& settings, Output& out, int offset)
{
    if (! stepHold)
    {
        ending = sounding;
        sendNoteOffs (out, offset);
    }

    const bool wraps = settings.wrap > 0;
    position = (position + 1) % kPatternLimit;
    if (++step >= (wraps ? std::min (settings.wrap, kNumArpSteps) : kNumArpSteps))
    {
        step = 0;
        ++pass;
        if (wraps) position = 0;
    }
    stepVelocity = (float) settings.steps[step].velocity / 127.0f;
    stepHold = settings.steps[step].hold;

    Velocities chosen {};
    if (settings.on && stepVelocity > 0.0f) chooseNotes (settings, chosen);
    for (int note = 0; note < kNumNotes; ++note)
    {
        const auto i = (size_t) note;
        if (chosen[i] <= 0.0f) { ending[i] = sounding[i]; continue; }
        ending[i] = false; // tied to the previous step if it is still on
        if (! sounding[i]) sounding[i] = out.add ({ offset, true, note, chosen[i] });
    }
    sendNoteOffs (out, offset);
    gateOpen = ! stepHold && sounding.any();
}

void Arpeggiator::chooseNotes (const ArpSettings& settings, Velocities& chosen)
{
    auto choose = [&] (int note, float keyVelocity)
    {
        if (! isNote (note)) return;
        float v = keyVelocity;
        switch (settings.velocityMode)
        {
            case ArpVelocity::Hold:     v = lastVelocity; break;
            case ArpVelocity::Step:     v = stepVelocity; break;
            case ArpVelocity::StepKey:  v = stepVelocity * keyVelocity; break;
            case ArpVelocity::StepHold: v = stepVelocity * lastVelocity; break;
            default: break;
        }
        chosen[(size_t) note] = v;
    };
    const int octaves = std::clamp (settings.octaves, 1, kMaxOctaves);

    if (settings.mode == ArpMode::StepSeq || settings.mode == ArpMode::StepChord)
    {
        const int shift = settings.steps[step].transpose + 12 * (pass % octaves);
        for (int k = settings.mode == ArpMode::StepSeq ? numKeys - 1 : 0; k < numKeys; ++k)
            choose (keys[(size_t) k].note + shift, keys[(size_t) k].velocity);
        return;
    }

    auto ordered = keys;
    if (settings.mode != ArpMode::Ordered)
        std::sort (ordered.begin(), ordered.begin() + numKeys, [] (const Key& a, const Key& b) { return a.note < b.note; });

    std::array<Key, (size_t) (kNumNotes * kMaxOctaves)> pattern;
    int count = 0;
    for (int octave = 0; octave < octaves; ++octave)
        for (int k = 0; k < numKeys; ++k)
        {
            const auto& key = ordered[(size_t) k];
            if (isNote (key.note + 12 * octave)) pattern[(size_t) count++] = { key.note + 12 * octave, key.velocity };
        }

    const auto& next = pattern[(size_t) (settings.mode == ArpMode::Random ? randomIndex (pattern.data(), count)
                                                                         : patternIndex (settings.mode, position, count))];
    lastNote = next.note;
    choose (next.note, next.velocity);
}

/** Any note but the last one played, unless there is no other. */
int Arpeggiator::randomIndex (const Key* pattern, int count)
{
    auto isOther = [this] (const Key& k) { return k.note != lastNote; };
    const auto others = (uint32_t) std::count_if (pattern, pattern + count, isOther);
    if (others == 0) return 0;

    uint32_t skip = rng.nextU32() % others;
    for (int i = 0;; ++i)
        if (isOther (pattern[i]) && skip-- == 0) return i;
}

//==============================================================================
bool Arpeggiator::Output::add (const ArpEvent& e)
{
    if (count >= capacity) return false;
    events[count++] = e;
    return true;
}

void Arpeggiator::sendNoteOffs (Output& out, int offset)
{
    if (ending.none()) return;
    for (size_t note = 0; note < kNumNotes; ++note)
        if (ending[note] && out.add ({ offset, false, (int) note }))
            ending[note] = sounding[note] = false;
}

} // namespace miguelo
