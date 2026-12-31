// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt
// Miguelo Synth — comic speech bubble that pops up next to Miguelo's head.
#pragma once

#include "MigueloPainter.h"
#include "StageSet.h"

namespace miguelo
{

class SpeechBubble
{
public:
    void show (const juce::String& words, float seconds);
    void advance (float dt);
    void draw (juce::Graphics&, const StageLayout&, const MigueloAnchors&) const;
    bool isVisible() const  { return remaining > 0.0f || size > 0.15f; }

private:
    juce::String text;
    float remaining = 0.0f;
    float size = 0.0f, velocity = 0.0f; // bounces in like a spring
};

} // namespace miguelo
