// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt
// Miguelo Synth — control-rate LFO with 11 shapes.
//
// All shapes but Lorenz are pure functions of the position in cycles, random values included (they are
// hashed from the cycle number), so the LFO can follow the song position anywhere without glitches.
//
//   Sine, Triangle   start at 0 going up
//   Ramp             the same, but goes on to +1 and drops to -1 in the middle of the cycle
//   Saw              falls from +1
//   TriSaw           falls from +1 in 7/8 of the cycle and rises in 1/8
//   Pulse            +1 for the first half (Half Pulse: quarter, Quarter Pulse: eighth), then -1
//   Lorenz           chaotic attractor starting at 0, about one orbit per cycle; ignores the phase
//   Random           a new random value every half cycle, joined by straight lines; starts at 0
//   SampleHold       a new random value every half cycle, in steps
#pragma once

#include "Types.h"

namespace miguelo
{

class Lfo
{
public:
    void prepare (double sampleRate);

    /** Restart at phase (cycles). seed makes Random / S&H / Lorenz differ between voices. The next
        output is the plain start value of the waveform, whatever came before. */
    void reset (double phase, uint32_t seed);

    /** Locks the phase to an absolute position in cycles (synced + host playing). Continuous for a
        steadily advancing position, also across cycle boundaries. The same position gives the same
        output as long as the seed is the same; only Lorenz just runs on. */
    void setPosition (double cycles);

    /** Advances n samples at rateHz and returns the output at the END of them, -1..1.
        Steps (pulse, saw edge, S&H) are slewed over 1 ms so they do not click (less above 62.5 Hz:
        1/16 of the cycle). */
    float process (LfoWave wave, float rateHz, int n);

    float value() const;              // the last output, 0 after reset
    double phase() const;             // 0..1

private:
    struct Point { double x = 0.0, y = 0.0, z = 0.0; };

    float shape (LfoWave, double slewCycles) const;
    float randomValue (double halfCycle) const;
    void  advanceLorenz (double cycles);
    static Point lorenzFlow (Point);

    double rate = 44100.0;
    double position = 0.0;            // cycles; the whole part selects the random values
    double origin = 0.0;              // steps up to this position are history: complete, not slewed
    uint32_t seed = 1;
    Point  lorenz;
    float  output = 0.0f;
};

} // namespace miguelo
