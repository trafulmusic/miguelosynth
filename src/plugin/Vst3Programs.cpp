// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt

#include "Vst3Programs.h"

JUCE_BEGIN_IGNORE_WARNINGS_GCC_LIKE ("-Weverything", "-Wshadow")
JUCE_BEGIN_IGNORE_WARNINGS_MSVC (4996)
#include <pluginterfaces/vst/ivstunits.h>
JUCE_END_IGNORE_WARNINGS_MSVC
JUCE_END_IGNORE_WARNINGS_GCC_LIKE

namespace miguelo
{

void Vst3Programs::setNames (const juce::StringArray& latest)
{
    if (std::exchange (names, latest) == latest || handler == nullptr) return;

    constexpr Steinberg::Vst::ProgramListID list = 0x70727374; // "prst", the one that JUCE's wrapper has
    void* found = nullptr;
    if (handler->queryInterface (Steinberg::Vst::IUnitHandler_iid, &found) != Steinberg::kResultOk || found == nullptr) return;
    auto* units = static_cast<Steinberg::Vst::IUnitHandler*> (found);
    units->notifyProgramListChange (list, Steinberg::Vst::kAllProgramInvalid);
    units->release();
}

} // namespace miguelo
