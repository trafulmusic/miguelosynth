// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt

#include "HostAutomation.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace miguelo
{
namespace
{
constexpr size_t kMaxPoints = 8192; // per block: some hosts send one for every sample. If there are more, they lose their times
constexpr int kLongAgo = 1 << 30;
} // namespace

HostAutomation::HostAutomation()
{
    points.reserve (kMaxPoints);
    moves.reserve (kMaxPoints);
    prepare (0);
}

void HostAutomation::prepare (int glide) noexcept
{
    glideSamples = glide;
    points.clear();
    moves.clear();
    hasTooMany = false;
    blockStart = blockEnd = 0;
    forgetPast();
}

void HostAutomation::forgetPast() noexcept { last.fill ({ -kLongAgo, 0, 0.0f, true }); }

void HostAutomation::add (int param, int time, float position, bool isStep) noexcept
{
    if (param < 0 || param >= kNumParams) return; // one of the wrapper's own
    if (points.size() < kMaxPoints) points.push_back ({ param, time, std::clamp (position, 0.0f, 1.0f), isStep });
    else                            hasTooMany = true;
}

void HostAutomation::makeMoves (int numSamples) noexcept
{
    blockStart = std::exchange (blockEnd, blockEnd + numSamples);
    moves.clear();
    if (std::exchange (hasTooMany, false) || numSamples == 0) points.clear(); // the parameters have the last ones
    if (points.empty()) return;

    struct PerParam
    {
        bool hasLater = false; // than the first sample
        bool isOncePerBlock = false, isSampled = false;
        int start = 0;         // of the move before
    };
    std::array<PerParam, (size_t) kNumParams> all {};
    for (const auto& p : points)
        if (p.time > 0) all[(size_t) p.param].hasLater = true;

    for (const auto& p : points)
    {
        auto& k = all[(size_t) p.param];
        auto& latest = last[(size_t) p.param];
        const int before = (int) std::max<int64_t> (latest.time - blockStart, -kLongAgo); // negative in an earlier block
        const int time = std::clamp (p.time, std::max (before, 0), numSamples - 1), distance = time - before;
        const bool isAtStart = numSamples == 1 ? latest.wasAtStart : time == 0; // a single sample is the first and the last
        const auto previous = std::exchange (latest, { blockStart + time, distance, p.position, isAtStart });
        const float way = std::fabs (p.position - previous.position);

        if (before < 0) // its first point in this block
        {
            // A host that sends one value per block, at the first sample, gets what the parameters do with it: a line across the block
            k.isOncePerBlock = previous.wasAtStart && ! k.hasLater;
            // A VST3 host says where a line is at the end of a block, unless it is flat until the next point. Otherwise its points are samples of
            // a curve, like the steps of a CLAP host. They come at equal distances also where that is flat, and are followed by lines, each as long
            // as the way between two samples. A step after a longer time is one.
            k.isSampled = before < -1 && distance <= glideSamples && (way > 0.0f || distance == previous.distance);
        }
        if (k.isOncePerBlock) continue;

        Move m { time, time, p.param, p.position, (int) moves.size(), time };
        if (paramInfo (p.param).type == ParamType::Float) // lists and switches always jump
        {
            if ((p.isStep || k.isSampled) && distance <= glideSamples) m.end = time + distance;
            else if (! p.isStep) { m.start = std::min (std::max (before, -1) + 1, time); m.end = time + 1; }

            // Lines start with a control block, so that the block is not cut into too many pieces. What is as steep as a jump, see
            // Engine::moveParam(), starts at its sample
            if (way * (float) glideSamples < (float) (m.end - m.start))
                m.start = std::max (k.start, m.start - m.start % kControlBlock);
            k.start = m.start;
        }
        moves.push_back (m);
    }
    points.clear();
    // By number at the same sample: a line comes after its jump. std::stable_sort() might allocate
    std::sort (moves.begin(), moves.end(), [] (const Move& a, const Move& b) { return a.start != b.start ? a.start < b.start : a.number < b.number; });
}

} // namespace miguelo
