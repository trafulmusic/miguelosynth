// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt
// Makes files in the format of Sylenth1 presets and banks, for the tests of the import.
#pragma once

#include "import/SylenthPreset.h"

#include <cstring>

namespace sylenthfiles
{
namespace sy = miguelo::sylenth;
using Bytes = std::vector<uint8_t>;

inline void little (Bytes& b, uint32_t v) { for (int i = 0; i < 4; ++i) b.push_back ((uint8_t) (v >> (8 * i))); }
inline void big (Bytes& b, uint32_t v)    { for (int i = 3; i >= 0; --i) b.push_back ((uint8_t) (v >> (8 * i))); }
inline void text (Bytes& b, const std::string& s, size_t length) { for (size_t i = 0; i < length; ++i) b.push_back (i < s.size() ? (uint8_t) s[i] : 0); }

/** A patch whose switches and lists are in legal positions, like in any real file. */
inline sy::Patch blank (const std::string& name)
{
    sy::Patch p;
    p.name = name;
    for (int o = 0; o < 4; ++o)
    {
        const int base = sy::OscA1 + sy::kNumOscValues * o;
        p.raw[(size_t) base + sy::OscOctaves] = p.raw[(size_t) base + sy::OscNotes] = 0.5f;
        p.raw[(size_t) base + sy::OscFines] = p.raw[(size_t) base + sy::OscPans] = 0.5f;
    }
    for (int i = sy::EnvLfoAmounts; i < sy::MiscSlots; ++i) p.raw[(size_t) i] = 0.5f;
    for (int i = 0; i < 16; ++i) p.raw[(size_t) (sy::StepTransposes + i)] = 0.5f;
    return p;
}

/** Values beyond those that we know are 0.7, which no switch and no list can be. */
inline Bytes chunkOf (const std::vector<sy::Patch>& patches, uint32_t version = 3031, size_t numValues = sy::kNumValues, size_t nameLength = 36)
{
    Bytes b;
    text (b, "1lys", 4);
    little (b, version);
    little (b, (uint32_t) patches.size());
    little (b, version >= 2202 ? (uint32_t) numValues : 0);
    little (b, 0);
    for (const auto& p : patches)
    {
        for (size_t i = 0; i < numValues; ++i)
        {
            const float value = i < p.raw.size() ? p.raw[i] : 0.7f;
            uint32_t bits;
            std::memcpy (&bits, &value, 4);
            little (b, bits);
        }
        text (b, p.name, nameLength);
    }
    return b;
}

inline Bytes fxp (const Bytes& chunk, const std::string& name = "From header", const char* id = "syl1", const char* magic = "FPCh")
{
    Bytes b;
    text (b, "CcnK", 4);
    big (b, (uint32_t) chunk.size() + 52);
    text (b, magic, 4);
    big (b, 1);
    text (b, id, 4);
    big (b, 1);
    big (b, 243);
    text (b, name, 28);
    big (b, (uint32_t) chunk.size());
    b.insert (b.end(), chunk.begin(), chunk.end());
    return b;
}

inline Bytes fxb (const Bytes& chunk, uint32_t count)
{
    Bytes b;
    text (b, "CcnK", 4);
    big (b, (uint32_t) chunk.size() + 152);
    text (b, "FBCh", 4);
    big (b, 1);
    text (b, "syl1", 4);
    big (b, 1);
    big (b, count);
    b.resize (156);
    big (b, (uint32_t) chunk.size());
    b.insert (b.end(), chunk.begin(), chunk.end());
    return b;
}
} // namespace sylenthfiles
