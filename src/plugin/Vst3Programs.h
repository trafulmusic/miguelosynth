// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt
// Miguelo Synth — lets VST3 hosts know when the programs get other names.
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

namespace miguelo
{

/** A host reads the names of the programs when it loads the plugin, and again when it hears that they have
    changed. JUCE's wrapper does not tell it. Message thread only. */
class Vst3Programs final : public juce::VST3ClientExtensions
{
public:
    /** To be called whenever the names may have changed, and once before the host reads them. */
    void setNames (const juce::StringArray&);

    void setIComponentHandler (Steinberg::FUnknown* h) override { handler = h; }

private:
    Steinberg::FUnknown* handler = nullptr; // the wrapper keeps it alive
    juce::StringArray names;
};

} // namespace miguelo
