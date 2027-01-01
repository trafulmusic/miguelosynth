// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt
// Miguelo Synth — the modulation as the window shows it: how far it moves the controls, and where connections are made.
//
// There are sixteen places for a connection. The modulation envelopes and the LFOs have two each, which nobody else can
// use, and every row of the matrix has two for a source of its own. A destination for both parts, like Volume AB, is
// felt in A and in B; so a control can move because of a connection that does not have its own name.
#pragma once

#include "engine/Voice.h"

#include <string>
#include <utility>
#include <vector>

namespace miguelo
{

/** All parameters in real units, as the engine takes them. */
using ParamValues = std::array<float, (size_t) kNumParams>;

//==============================================================================
struct ModRange { float low = 0.0f, high = 0.0f; };

/** The least and the most that all sources together can add to each destination, in the units of Telemetry::modulation. As there,
    the entries for both parts stay empty: they count in A and in B. It can be more than the knob has left, since only the sum is
    limited. An LFO takes its gain from the block before, so a source that jumps can lead further for a moment; and after the last
    note a Poly LFO stands still with the gain that it had, so the wheels can lead an effect further until the next one. Never
    allocates, and takes about a microsecond, or some tens at most if an LFO moves a gain. */
std::array<ModRange, (size_t) ModDest::Count> modulationRanges (const PatchSettings&);

/** How far a modulation of 1 turns the knob of a destination, as a share of its whole way. 0 for Pitch, which has no knob.
    The destinations for both parts have the knobs of A and of B, not those of Filter Control. */
float knobTravel (ModDest);

//==============================================================================
/** What a control shows and takes: Volume A for the volume of A1 and of A2, Cutoff AB for the cutoff of Filter Control, or None.
    Octave, Note and Fine are Pitch; Rate and Division of an LFO are its Rate. */
ModDest destinationOf (int param);

/** The one for both parts (Volume AB for Volume A, Volume B and itself), or None if there is none. */
ModDest forBothParts (ModDest);

/** Is what goes to `set` felt at `dest`? The same one, or that for both parts. */
bool reaches (ModDest set, ModDest dest);

/** The names in the lists. */
const std::string& nameOf (ModSource);
const std::string& nameOf (ModDest);

/** "Volume A (A1 and A2)": the name in the lists, and whom it moves where that is not plain to see. */
std::string describe (ModDest);

//==============================================================================
struct ModConnection
{
    ModSource source = ModSource::None;
    ModDest dest = ModDest::None;           // as it is set, so perhaps the one for both parts
    float amount = 0.0f;                    // %
    int sourceParam = -1;                   // of a row of the matrix; an LFO and an envelope have places of their own
    int destParam = -1, amountParam = -1;
};

/** "LFO 1 > Cutoff AB, +25.0 %" */
std::string describe (const ModConnection&);

/** Everything with a source that is felt at a destination, amounts of 0 included, in the order of the parameter table. */
std::vector<ModConnection> connectionsTo (ModDest, const ParamValues&);

/** The amount in % that a new connection starts with: enough to hear it, and still in tune. */
float defaultAmount (ModSource, ModDest);

/** What connecting a source to a destination would do. */
struct ModOffer
{
    enum Kind { New, Existing, NoPlace };
    Kind kind = NoPlace;
    ModConnection connection;                   // the new one, or the one that is there already; without parameters if there is no place
    std::vector<std::pair<int, float>> changes; // parameters and values, to be set in this order; only for a new one
};

/** Finds the place for a connection. Never touches one that is there, unless it is this one and its amount is 0. */
ModOffer offerConnection (ModSource, ModDest, const ParamValues&);

/** Takes a connection out again. Nothing if it is not there any more. */
std::vector<std::pair<int, float>> changesToRemove (const ModConnection&, const ParamValues&);

} // namespace miguelo
