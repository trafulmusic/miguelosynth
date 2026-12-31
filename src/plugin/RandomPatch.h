// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt
// Miguelo Synth — patches by chance.
#pragma once

#include "engine/Params.h"

#include <array>

namespace miguelo
{

using PatchValues = std::array<float, (size_t) kNumParams>;

/** The Randomise button: a patch that makes musical sense, never silent and never ear-splitting. */
PatchValues randomPatch (Rng&);

/** Every knob anywhere, for the brave. Only what belongs to the way of playing stays: polyphony, bend range and tuning. */
PatchValues wildPatch (Rng&, const PatchValues& current);

} // namespace miguelo
