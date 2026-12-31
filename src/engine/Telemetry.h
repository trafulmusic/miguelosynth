// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt
// Miguelo Synth — lock-free snapshot of what the engine is doing, for the GUI and for Miguelo's face.
//
// Written by the audio thread, read by the message thread. Everything is a relaxed atomic:
// the reader may see values from two adjacent blocks mixed, which is harmless for drawing.
#pragma once

#include "Types.h"

#include <array>
#include <atomic>

namespace miguelo
{

struct Telemetry
{
    //==== Output audio (after all effects), for the scope and the spectrum
    static constexpr int kRingSize = 8192; // power of two
    std::array<std::atomic<float>, kRingSize> ringL {}, ringR {};
    std::atomic<uint32_t> ringWrite { 0 }; // total samples written, wraps

    void pushAudio (const float* l, const float* r, int n)
    {
        uint32_t w = ringWrite.load (std::memory_order_relaxed);
        float pl = 0.0f, pr = 0.0f;
        for (int i = 0; i < n; ++i)
        {
            ringL[w & (kRingSize - 1)].store (l[i], std::memory_order_relaxed);
            ringR[w & (kRingSize - 1)].store (r[i], std::memory_order_relaxed);
            ++w;
            pl = std::max (pl, std::fabs (l[i]));
            pr = std::max (pr, std::fabs (r[i]));
        }
        ringWrite.store (w, std::memory_order_release);
        raise (peakL, pl);
        raise (peakR, pr);
    }

    /** Copies the most recent n samples (n <= kRingSize / 2), mixed to mono. */
    void readLatestMono (float* dest, int n) const
    {
        const uint32_t w = ringWrite.load (std::memory_order_acquire);
        for (int i = 0; i < n; ++i)
        {
            const uint32_t p = (w - (uint32_t) n + (uint32_t) i) & (kRingSize - 1);
            dest[i] = 0.5f * (ringL[p].load (std::memory_order_relaxed) + ringR[p].load (std::memory_order_relaxed));
        }
    }

    //==== Meters: highest peak since the GUI last took it
    std::atomic<float> peakL { 0.0f }, peakR { 0.0f };
    float takePeakL() { return peakL.exchange (0.0f, std::memory_order_relaxed); }
    float takePeakR() { return peakR.exchange (0.0f, std::memory_order_relaxed); }

    //==== Playing state
    std::atomic<int>      activeNotes { 0 };       // sounding notes, release tails included
    std::atomic<int>      heldNotes { 0 };         // keys (or arp notes) currently down
    std::atomic<int>      activeUnisonVoices { 0 };
    std::atomic<int>      maxUnisonVoices { 0 };
    std::atomic<uint32_t> noteOnCount { 0 };       // increments with every sounding note-on
    std::atomic<int>      lastNote { 60 };
    std::atomic<float>    lastVelocity { 0.0f };   // 0..1
    std::array<std::atomic<uint64_t>, 2> soundingKeys {}; // bit n = MIDI note n is down, for the keyboard

    std::atomic<float> pitchBend { 0.0f };         // -1..1
    std::atomic<float> modWheel { 0.0f };          // 0..1
    std::atomic<float> aftertouch { 0.0f };        // 0..1
    std::atomic<int>   arpStep { -1 };             // 0..15, -1 idle
    std::atomic<float> lfo[2] { 0.0f, 0.0f };      // as a source: -0.5..0.5 at full gain, more with modulation or an offset; newest note
    std::array<std::atomic<float>, (size_t) ModDest::Count> modulation {}; // what the newest note adds to each destination, in the units of ModFrame
    std::atomic<float> bpm { 120.0f };
    std::atomic<float> cpuLoad { 0.0f };           // 0..1 of the block's real-time budget, smoothed

private:
    static void raise (std::atomic<float>& a, float v)
    {
        float cur = a.load (std::memory_order_relaxed);
        while (v > cur && ! a.compare_exchange_weak (cur, v, std::memory_order_relaxed)) {}
    }
};

} // namespace miguelo
