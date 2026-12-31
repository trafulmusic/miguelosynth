// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt
// Miguelo Synth — the star of the show: Miguelo on his stage, reacting to what he hears.
#pragma once

#include "MoodEngine.h"
#include "ParticleCloud.h"
#include "SoundFeatures.h"
#include "SpeechBubble.h"
#include "StageSet.h"
#include "gui/Theme.h"

#include <juce_gui_basics/juce_gui_basics.h>

namespace miguelo
{

class MigueloStage : public juce::Component
{
public:
    MigueloStage();
    ~MigueloStage() override;

    /** One animation frame, dt in seconds (any frame rate). Repaints itself when something moved. */
    void advance (const SoundFeatures&, float dt);

    /** Something interesting happens here (mouse, the knob being turned): he glances at it for a moment.
        Coordinates local to this component, may lie outside. */
    void lookAt (juce::Point<float>);

    /** Speech bubble, a few words. */
    void say (const juce::String& text);

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;   // tickling

    Mood getMood() const    { return engine.mood(); }

private:
    void watchMouse();
    bool isOnHim (juce::Point<float>) const;
    bool needsPainting() const;
    bool hasMoved() const;

    MoodEngine engine { (uint32_t) juce::Random::getSystemRandom().nextInt() };
    ParticleCloud particles;
    SpeechBubble bubble;
    StageLayout layout;

    std::array<float, SoundFeatures::kScopeSize> wave {};
    float level = 0.0f;

    StageBackdrop backdrop;
    MigueloPose drawn;              // the pose on screen
    bool isDrawn = false;
    float sinceDrawn = 0.0f;
    juce::Point<int> lastMouse;
};

} // namespace miguelo
