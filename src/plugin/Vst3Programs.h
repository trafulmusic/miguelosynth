// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt
// Miguelo Synth — what JUCE's wrapper leaves out for VST3 hosts: new names of the programs, and the times of the automation.
#pragma once

#include "HostAutomation.h"

#include <juce_audio_processors/juce_audio_processors.h>

namespace miguelo
{

/** A host reads the names of the programs when it loads the plugin, and again when it hears that they have
    changed. JUCE's wrapper does not tell it. Message thread only, except for parameterPoint(). */
class Vst3Programs final : public juce::VST3ClientExtensions
{
public:
    explicit Vst3Programs (HostAutomation& a) : automation (a) {}

    /** To be called whenever the names may have changed, and once before the host reads them. */
    void setNames (const juce::StringArray&);

    void setIComponentHandler (Steinberg::FUnknown* h) override { handler = h; }
    /** Without cmake/patch-juce.cmake nobody calls this, and there is only the last point of a block, through the parameter. */
    void parameterPoint (int index, int time, float position)
       #if JUCE_VST3_PARAMETER_POINTS
        override
       #endif
    {
        automation.add (index, time, position, false);
    }

private:
    HostAutomation& automation;
    Steinberg::FUnknown* handler = nullptr; // the wrapper keeps it alive
    juce::StringArray names;
};

} // namespace miguelo
