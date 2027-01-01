// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt
// Miguelo Synth — which parameters keep their value when another sound is loaded.
#pragma once

#include "engine/Params.h"

#include <juce_core/juce_core.h>

#include <array>
#include <atomic>

namespace miguelo
{

/** Every instance has its own, and the session remembers them. For any thread: in an export the audio thread changes the sound. */
class ParamLocks
{
public:
    bool isLocked (int param) const noexcept { return locked[(size_t) param].load (std::memory_order_relaxed); }
    int count() const noexcept;
    /** A time that can follow the tempo is locked together with its Sync switch, for that decides which of its two values counts.
        So are the amp envelopes with their Link. What is not part of a preset stays as it is anyway, and has no lock. */
    void set (int param, bool shouldBeLocked) noexcept;
    void clear() noexcept;
    /** Puts what is locked into a sound that is going to take the place of the one of now. Both are the values of all parameters. */
    void keep (const float* now, float* sound) const noexcept;

    /** Ids and spaces, for the session. */
    juce::String toText() const;
    void fromText (const juce::String&);

private:
    std::array<std::atomic<bool>, (size_t) kNumParams> locked {};
};

} // namespace miguelo
