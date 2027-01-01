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
        auto& value = get (end.fetch_add (1));
        value.param.store (param);
        value.position.store (position);
        value.block.store (block.load());
    }

    //==== Audio thread
    /** Whether this point of the host is one of these values. */
    bool contains (int param, int time, float position) noexcept
    {
        const bool hasCurve = automated.test ((size_t) param);
        if (time <= 0 || ! hasCurve) // at the first sample hosts give back what they have heard. Any other point of a curve is the curve's
        {
            const auto last = end.load();
            for (auto i = juce::jmax (start, oldest (last)); i < last; ++i)
            {
                auto& value = get (i);
                if (value.param.load() != param || std::fabs (value.position.load() - position) > 1.0e-4f) continue;
                value.position.store (kHasComeBack); // it does so once
                if (! hasCurve) heard = juce::jmax (heard, i + 1);
                return givesBack;
            }
        }
        automated.set ((size_t) param);
        return false;
    }

    /** After every block of an export. */
    void blockIsOver() noexcept
    {
        // Once a value has come back, the older ones do not come any more: hosts may join several moves of a parameter, or keep to their
        // own automation. But if most of those before it are missing, or most of those that the host has heard in the same block, it was
        // the first point of a curve, and they are still to come
        Count between, together;
        const auto last = end.load(), first = juce::jmax (start, oldest (last));
        for (auto i = first; i < heard; ++i)
        {
            if (const int told = get (i).block.load(); i == first || told != get (i - 1).block.load())
            {
                together = {};
                for (auto k = i; k < last && get (k).block.load() == told; ++k) count (k, together);
            }
            if (count (i, between) && between.areMostBack() && together.areMostBack())
            {
                start = i + 1;
                between = {};
            }
        }
        heard = start;
        ++block;

        // Nor does one come after a long time. And if most of them have not, this host keeps them to itself, and all points are its own. But
        // one alone may belong to a curve that stands still
        const auto now = juce::Time::getMillisecondCounter();
        if (++numBlocks < 3 || now - since < 100) return;
        Count all;
        for (auto i = juce::jmax (judged, oldest (end.load())); i < mark; ++i) count (i, all);
        if (all.cameBack.any() || all.told.count() > 1) givesBack = all.areMostBack();
        start = juce::jmax (start, mark);
        judged = std::exchange (mark, end.load());
        numBlocks = 0;
        since = now;
    }

    /** Where an export may start: nothing has happened yet since these values. */
    void clear() noexcept
    {
        start = heard = judged = mark = end.load();
        givesBack = true;
        automated.reset();
        numBlocks = 0;
        since = juce::Time::getMillisecondCounter();
    }

private:
    static constexpr float kHasComeBack = -1.0f;
    struct Value
    {
        std::atomic<int> param { 0 };
        std::atomic<float> position { 0.0f };
        std::atomic<int> block { 0 };
    };
    std::array<Value, 2048> values; // several programs fit in
    std::atomic<std::uint64_t> end { 0 };
    std::atomic<int> block { 0 }; // the number of the one that an export plays
    Value& get (std::uint64_t i) noexcept                        { return values[(size_t) (i % values.size())]; }
    std::uint64_t oldest (std::uint64_t last) const noexcept     { return last - juce::jmin (last, (std::uint64_t) values.size()); }

    /** The parameters that some of these values are for, and those of which one has come back. */
    struct Count
    {
        std::bitset<(size_t) kNumParams> told, cameBack;
        bool areMostBack() const noexcept { return 2 * cameBack.count() >= told.count(); }
    };
    /** Adds a value, and returns whether that has come back. */
    bool count (std::uint64_t i, Count& sum) noexcept
    {
        const auto param = (size_t) get (i).param.load();
        if (automated.test (param)) return false; // its own points may have been the same
        sum.told.set (param);
        const bool isBack = juce::exactlyEqual (get (i).position.load(), kHasComeBack);
        if (isBack) sum.cameBack.set (param);
        return isBack;
    }

    std::uint64_t start = 0, heard = 0, judged = 0, mark = 0;
    std::bitset<(size_t) kNumParams> automated; // what the host has moved by itself
    bool givesBack = true;
    juce::uint32 since = 0;
    int numBlocks = 0;
};

} // namespace miguelo
