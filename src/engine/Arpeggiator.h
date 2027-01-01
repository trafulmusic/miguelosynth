// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt
// Miguelo Synth — arpeggiator with 16-step sequencer (sample accurate, host synced).
//
// Musical rules
//  - Every step takes the next note of the pattern (Up, Down, ..., Ordered), the last pressed key plus
//    the step's transpose (Step Seq) or all held keys plus transpose (Step Chord). Transpose only
//    applies to the two Step modes; rests and Hold apply to every mode.
//  - Octaves: the melodic modes play the held keys, then the same keys an octave up, and so on, before
//    the pattern repeats or turns round. Step Seq and Step Chord move up one octave with every pass of
//    the steps and start again from the bottom after the last one. Notes above 127 do not exist.
//  - velocity 0 is a rest: nothing starts, the pattern still advances.
//  - gate shortens the notes (to one sample at least; 1 = up to the next step). Hold ignores the gate
//    and ties the note to the next step: its note-off comes right AFTER the next step's note-ons (same
//    offset), so that Mono Legato slides. If the next step repeats the same note number, the note simply
//    keeps sounding: neither off nor on is sent. If the next step is a rest the held note ends there.
//  - Swing: every second step comes late, by up to half a step (at 2/3 the two are 2:1, as in triplets), and makes
//    up for it. On the song's grid the pairs count from its beginning, otherwise the first step is a long one.
//    The gate is a share of the real length.
//  - Wrap restarts both the steps and the note pattern every `wrap` steps. When it is off the steps go
//    round all 16 and the note pattern runs on without regard to them.
//  - The first key after silence starts the pattern at step 1. Host stopped (or sync off): at once.
//    Host playing and sync on: steps sit on the song's grid; a key pressed in the first half of a grid
//    step plays at once, a later one waits for the next line. Letting go of all keys counts as silence
//    even when new ones follow at the same sample.
//  - Keys added or removed while playing change the pattern from the next step on, and so does every
//    setting except the gate and switching off: these act immediately.
//  - When the song position jumps, the current step ends on the grid line nearest to its natural end.
//  - The steps are a source of modulation, too. For that they run even while the arpeggiator is off, without
//    making notes; the first key starts step 1 at once.
#pragma once

#include "Types.h"

#include <array>
#include <bitset>

namespace miguelo
{

struct ArpStep { int velocity = 100; int transpose = 0; bool hold = false; }; // velocity 0 = rest

struct ArpSettings
{
    bool        on = false;
    bool        modulates = false;      // something follows the steps, so they run while it is off, too
    ArpMode     mode = ArpMode::Up;
    bool        sync = true;
    int         division = 22;          // index into kTempoDivisions
    float       timeMs = 125.0f;        // step length when sync is off
    float       gate = 0.5f;            // 0..1 of the step length
    float       swing = 0.0f;           // 0..1: every second step is up to half a step late
    int         octaves = 1;            // 1..4
    int         wrap = 0;               // 1..16 steps before the pattern restarts, 0 = off
    ArpVelocity velocityMode = ArpVelocity::Key;
    ArpStep     steps[kNumArpSteps];
};

/** One generated note event. offset is relative to the start of the process() call. */
struct ArpEvent
{
    int   offset = 0;
    bool  on = false;
    int   note = 60;
    float velocity = 0.8f;   // 0..1, note-ons only
};

class Arpeggiator
{
public:
    static constexpr int kMaxEvents = 256;

    void prepare (double sampleRate);
    void reset();                                 // forget keys and generated notes

    /** Keys as played by the user. The arpeggiator tracks them even while it is off. */
    void keyDown (int note, float velocity);
    void keyUp (int note);
    void allKeysUp();
    void setSustain (bool down);                  // hold pedal keeps released keys in the pattern
    bool hasKeys() const;

    /** Generates the events for the next n samples into out, ordered by offset. At equal offsets
        note-offs come before note-ons, except those of a held step (see above). Always balanced:
        every on is followed by its off, also when the arpeggiator is switched off or all keys are
        released (then immediately). Returns how many were written. Called every 1..64 samples.
        If out is too small, note-offs wait for the next call and note-ons are dropped. */
    int process (const ArpSettings&, const Transport&, int n, ArpEvent* out, int maxEvents);

    int   currentStep() const;                    // 0..15, -1 when idle (for the GUI)
    float currentStepVelocity() const;            // 0..1, modulation source: 0 on a rest, 1 when idle
    bool  currentStepHold() const;                // modulation source, false when idle

private:
    static constexpr int kMaxOctaves = 4;

    struct Key { int note = 0; float velocity = 0.0f; bool down = true; }; // down false: only the pedal holds it
    using Velocities = std::array<float, 128>;    // per note, 0 = none

    struct Output
    {
        ArpEvent* events;
        int capacity, count = 0;
        bool add (const ArpEvent& e);             // false if there is no room left
    };

    struct StepLength
    {
        bool   synced = true;
        double straight = 1.0;                    // without swing: quarter notes, or seconds when not synced
        double swing = 0.0;                       // what the first step of a pair takes from the second, as a share of one: 0..0.5
        bool   isSecond = false;
        double real() const { return straight * (isSecond ? 1.0 - swing : 1.0 + swing); }
    };

    /** Everything about time that stays constant during one process() call. */
    struct Clock
    {
        double sampleRate, quartersPerSample;
        double ppq;                               // at the first sample
        bool   onGrid;                            // steps start on multiples of their length in the song
        StepLength nextStep;                      // by the current settings
        double samples (const StepLength& l) const { return l.synced ? l.real() / quartersPerSample : l.real() * sampleRate; }
        double position (int pos) const { return ppq + pos * quartersPerSample; }
        double straightSteps (const StepLength& l, int pos) const; // since the song's beginning
    };
    struct NextStep { double samples; bool isSecond; }; // zero or less means now

    void removeKeys (bool onlyReleased);
    Clock makeClock (const ArpSettings&, const Transport&) const;
    void begin (const Clock&);
    void stop();
    NextStep findNextStep (const Clock&, int pos) const;
    void startStep (const ArpSettings&, Output&, int offset);
    void chooseNotes (const ArpSettings&, Velocities& chosen);
    int  randomIndex (const Key* pattern, int count);
    void sendNoteOffs (Output&, int offset);

    double rate = 44100.0;

    std::array<Key, 128> keys;                    // in the order they were pressed
    int   numKeys = 0;
    float lastVelocity = 1.0f;                    // of the last key pressed
    bool  pedal = false;
    bool  silence = false;                        // there was a moment without keys since the last process()

    bool   running = false;
    bool   wasOn = false;                         // the setting, at the last process()
    int    step = -1;                             // -1: waiting for the first grid line
    int    position = -1;                         // in the note pattern
    int    pass = 0;                              // how often the steps have wrapped round
    float  stepVelocity = 1.0f;
    bool   stepHold = false;
    StepLength length;                            // of the current step
    double progress = 0.0;                        // of the current step, 0..1
    bool   gateOpen = false;                      // the notes of this step still have to be ended by the gate

    std::bitset<128> sounding;                    // note-on sent, note-off not yet
    std::bitset<128> ending;                      // the part of them whose note-off is due
    int lastNote = -1;                            // of the melodic modes, for Random
    Rng rng;
};

} // namespace miguelo
