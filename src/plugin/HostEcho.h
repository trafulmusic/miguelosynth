// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt
// Miguelo Synth — what a VST3 host only gives back, told from its automation.
#pragma once

#include "engine/Params.h"

#include <juce_core/juce_core.h>

#include <array>
#include <atomic>
#include <bitset>
#include <cmath>
#include <cstdint>
#include <optional>
#include <utility>

namespace miguelo
{

/** What the message thread moves, for controllers and programs, a VST3 host hears from the plugin and gives to the processor with one of its
    next blocks, like a point of its automation. In an export, which is faster than the message thread, the song has gone on by then. */
class HostEcho
{
public:
    /** Before the host hears of it. Not on the audio thread. */
    void add (int param, float position) noexcept
    {
        auto& value = values[(size_t) (end.fetch_add (1) % values.size())];
        value.param.store (param);
        value.position.store (position);
    }

    //==== Audio thread
    /** Whether this point of the host is one of these values. */
    bool contains (int param, int time, float position) noexcept
    {
        const auto last = end.load();
        for (auto i = juce::jmax (start, oldest (last)); i < last; ++i)
        {
            const auto& value = values[(size_t) (i % values.size())];
            if (value.param.load() != param || std::fabs (value.position.load() - position) > 1.0e-5f) continue;
            heard = juce::jmax (heard, i + 1);
            cameBack.set ((size_t) param);
            return givesBack.value_or (time <= 0); // as long as nothing is known about the host: most of them do it at the first sample
        }
        return false;
    }

    /** After every block of an export. */
    void blockIsOver() noexcept
    {
        // Once a value has come back, the older ones do not come any more: hosts may join several moves of a parameter, or keep to their
        // own automation
        start = juce::jmax (start, std::exchange (heardBefore, heard));

        // Nor does one come after a long time. And if most of them have not, this host keeps them to itself, and all points are its own
        const auto now = juce::Time::getMillisecondCounter();
        if (++numBlocks < 3 || now - since < 100) return;
        std::bitset<(size_t) kNumParams> told;
        for (auto i = juce::jmax (judged, oldest (end.load())); i < mark; ++i) told.set ((size_t) values[(size_t) (i % values.size())].param.load());
        if (told.any()) givesBack = 2 * (told & (cameBack | cameBackBefore)).count() >= told.count();
        cameBackBefore = std::exchange (cameBack, {});
        start = juce::jmax (start, mark);
        judged = std::exchange (mark, end.load());
        numBlocks = 0;
        since = now;
    }

    /** Where an export may start: nothing has happened yet since these values. */
    void clear() noexcept
    {
        start = heard = heardBefore = judged = mark = end.load();
        givesBack.reset();
        cameBack.reset();
        cameBackBefore.reset();
        numBlocks = 0;
        since = juce::Time::getMillisecondCounter();
    }

private:
    struct Value
    {
        std::atomic<int> param { 0 };
        std::atomic<float> position { 0.0f };
    };
    std::array<Value, 2048> values; // several programs fit in
    std::atomic<std::uint64_t> end { 0 };
    std::uint64_t oldest (std::uint64_t last) const noexcept { return last - juce::jmin (last, (std::uint64_t) values.size()); }

    std::uint64_t start = 0, heard = 0, heardBefore = 0, judged = 0, mark = 0;
    std::optional<bool> givesBack;
    std::bitset<(size_t) kNumParams> cameBack, cameBackBefore;
    juce::uint32 since = 0;
    int numBlocks = 0;
};

} // namespace miguelo
