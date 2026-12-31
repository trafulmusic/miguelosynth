// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt

#include "ParamLocks.h"

namespace miguelo
{

int ParamLocks::count() const noexcept
{
    int n = 0;
    for (const auto& l : locked) n += l.load (std::memory_order_relaxed) ? 1 : 0;
    return n;
}

void ParamLocks::set (int param, bool shouldBeLocked) noexcept
{
    locked[(size_t) param].store (shouldBeLocked && paramInfo (param).inPreset, std::memory_order_relaxed);
}

void ParamLocks::clear() noexcept
{
    for (auto& l : locked) l.store (false, std::memory_order_relaxed);
}

juce::String ParamLocks::toText() const
{
    juce::StringArray ids;
    for (int i = 0; i < kNumParams; ++i)
        if (isLocked (i)) ids.add (juce::String (paramInfo (i).id));
    return ids.joinIntoString (" ");
}

void ParamLocks::fromText (const juce::String& text)
{
    clear();
    for (const auto& id : juce::StringArray::fromTokens (text, false))
        if (const int i = findParam (id.toStdString()); i >= 0) set (i, true); // a later version may have more of them
}

} // namespace miguelo
