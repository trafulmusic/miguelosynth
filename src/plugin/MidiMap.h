// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt
// Miguelo Synth — MIDI CC -> parameter mapping with MIDI learn.
//
// Starts from the factory assignment in the parameter table (ParamInfo::defaultCC). The user's changes are
// kept in a file and count for every instance and session.
#pragma once

#include "ParamLocks.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <bitset>

namespace miguelo
{

/** Which parameter each controller moves, the same for all instances. A control with a Sync switch is two parameters,
    one in Hertz or milliseconds and one in note lengths. They share their controller; the free one stands for both. */
class MidiAssignment
{
public:
    MidiAssignment();

    int getParam (int cc) const noexcept    { return params[(size_t) cc].load (std::memory_order_relaxed); } // -1 = none. Any thread
    int getCc (int param) const;                                                                              // -1 = none

    //==== Message thread. Other processes may have changed the file, so every change starts from there.
    void assign (int param, int cc);        // steals the cc from any other parameter
    void clear (int param);
    void reset();
    void load();

private:
    void remove (int param);
    void use (const std::array<int, 128>&);
    void save();

    std::array<std::atomic<int>, 128> params {};
    juce::var root;         // the whole file: a later version may have more parameters
    bool isKnown = false;   // it has been read, so it may be replaced
    bool isUnsaved = false; // it could not be written
};

/** What one instance does with the controllers it receives. The sound follows them at once, on the audio thread; the
    parameters that host and window see follow a little later, on the message thread. */
class MidiMap
{
public:
    using Parameters = std::array<juce::RangedAudioParameter*, (size_t) kNumParams>;

    MidiMap();

    //==== Audio thread. The values are those of all parameters, in real units, as the engine takes them.
    /** A controller has moved. Puts the new value among the others and returns the index of the parameter, or -1.
        While learning, the controller is only noted. If the sound that the move is for is there for certain, as in an export, which plays
        a new program at once, it is for that parameter whatever happens to its Sync switch later. Otherwise that program may be still to come. */
    int handleController (int cc, int value0to127, float* values, bool isSoundThere) noexcept;

    /** Moves that have not reached the parameters yet: a position from 0 to 127 per controller, -1 for none.
        A move leaves this queue after it has reached its parameter. So who reads the queue first and the
        parameters second, and puts the moves on top, never gets an old value.
        Above the lowest seven bits is the parameter, if it is certain, and every move has a number of its own: after a
        program change, songs often send the same position again, and that one must not leave together with the one before. */
    using Moves = std::array<int, 128>;
    Moves getPendingMoves() const noexcept;
    /** Returns the parameters that they have put there. */
    std::bitset<(size_t) kNumParams> apply (const Moves&, float* values) const noexcept;
    void forgetPendingMoves() noexcept;
    /** The same for another sound: it does not touch what is locked, so moves of that still count. */
    void forgetPendingMoves (const ParamLocks&) noexcept;
    /** The same for one parameter that has been moved in another way, on any thread. What only the Sync switch tells, it tells now. */
    void forgetPendingMoves (int param, const Parameters&) noexcept;

    //==== Message thread
    /** Arms learning: the next CC received AND the next control touched become a pair, in either
        order (like turning a hardware knob and then clicking the on-screen one). */
    void startLearning();
    void cancelLearning();
    bool isLearning() const                 { return learning.load (std::memory_order_relaxed); }
    /** The GUI calls this when a control is clicked while learning. */
    void controlTouched (int paramIndex);

    int  getCcFor (int paramIndex) const    { return assignment->getCc (paramIndex); }
    void assign (int paramIndex, int cc)    { assignment->assign (paramIndex, cc); }
    void clear (int paramIndex)             { assignment->clear (paramIndex); }
    void resetToDefaults()                  { assignment->reset(); }

    /** Passes these moves from the queue on to the parameters. A timer calls this all the time. */
    void flushToParameters (const Moves&, const Parameters&);
    /** True on the thread that is doing so: this is not automation, either. */
    bool isFlushing() const noexcept        { return flushing.load (std::memory_order_relaxed) == juce::Thread::getCurrentThreadId(); }

private:
    const juce::SharedResourcePointer<MidiAssignment> assignment;
    std::array<std::atomic<int>, 128> pending {};
    std::atomic<juce::Thread::ThreadID> flushing { nullptr };
    std::atomic<int> learnedCc { -1 };
    std::atomic<bool> learning { false };
    int learnParam = -1;
    int moveNumber = 0; // audio thread
};

} // namespace miguelo
