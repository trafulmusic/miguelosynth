// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt
// Miguelo Synth — the automation of VST3 and CLAP hosts with its times.
#pragma once

#include "engine/Params.h"

#include <array>
#include <cstdint>
#include <vector>

namespace miguelo
{

/** The wrapper adds the host's points before each block, and makeMoves() turns them into what Engine::moveParam() takes. What does not
    become a move stays with the parameters, which have only one value per block. Audio thread only, and no memory is allocated there. */
class HostAutomation
{
public:
    /** The parameter goes to its position in a line from one sample to another, which may be one of the next block. If they are the same, it
        jumps. The host's point was at the time. Whoever plays the moves may cross one out. It is hidden if a controller has done that,
        though the host is moving the parameter there. */
    struct Move { int start, end, param; float position; int number, time; bool isCrossedOut = false, isHidden = false; };

    HostAutomation();
    /** Starts afresh. The engine takes so many samples for a jump. */
    void prepare (int glide) noexcept;
    /** After a reset the song goes on somewhere else: the next points have nothing to do with those before. */
    void forgetPast() noexcept;
    /** In the host's order, with a position from 0 to 1. For VST3 hosts it is the corner of a straight line, for CLAP hosts a step. */
    void add (int param, int time, float position, bool isStep) noexcept;
    void makeMoves (int numSamples) noexcept;
    /** In the order of their start. */
    std::vector<Move>& getMoves() noexcept { return moves; }
    /** The position of the parameter's last point, if the host has sent one for this block. Otherwise a negative number. */
    float getLatest (int param) const noexcept { return last[(size_t) param].time >= blockStart ? last[(size_t) param].position : -1.0f; }

private:
    struct Point { int param, time; float position; bool isStep; };
    struct Last { int64_t time; int distance; float position; bool wasAtStart; };

    std::vector<Point> points;
    std::vector<Move> moves;
    bool hasTooMany = false;
    std::array<Last, (size_t) kNumParams> last {}; // the latest point of each parameter
    int64_t blockStart = 0, blockEnd = 0;
    int glideSamples = 0;
};

} // namespace miguelo
