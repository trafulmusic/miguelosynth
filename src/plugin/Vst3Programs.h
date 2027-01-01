// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt
// Miguelo Synth — what JUCE's wrapper leaves out for VST3 hosts: new names of the programs, the times of the automation, and the places of
// the parameters.
#pragma once

#include "engine/Params.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <functional>

namespace miguelo
{

/** A host reads the names of the programs when it loads the plugin, and again when it hears that they have
    changed. JUCE's wrapper does not tell it. Message thread only, except for parameterPoint(). */
class Vst3Programs final : public juce::VST3ClientExtensions
{
public:
    explicit Vst3Programs (std::function<bool (int index, int time, float position)> f) : addPoint (std::move (f)) {}

    /** To be called whenever the names may have changed, and once before the host reads them. */
    void setNames (const juce::StringArray&);

    void setIComponentHandler (Steinberg::FUnknown* h) override { handler = h; }
    /** Without cmake/patch-juce.cmake nobody calls this, and there is only the last point of a block, through the parameter. */
    bool parameterPoint (int index, int time, float position)
       #if JUCE_VST3_PARAMETER_POINTS
        override
       #endif
    {
        return addPoint (index, time, position);
    }
    /** Hosts such as Ardour know a parameter by its place in the list. Bypass and the program are where version 1.0 had them, right after its
        own parameters, and the later ones follow. This, too, needs cmake/patch-juce.cmake. */
    int getNumFirstParameters() const
       #if JUCE_VST3_FIRST_PARAMETERS
        override
       #endif
    {
        return kNumFirstParams;
    }

private:
    std::function<bool (int, int, float)> addPoint;
    Steinberg::FUnknown* handler = nullptr; // the wrapper keeps it alive
    juce::StringArray names;
};

} // namespace miguelo
