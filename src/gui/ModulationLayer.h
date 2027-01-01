// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt
// Miguelo Synth — modulation in the window: it shows on the controls that it moves, and the title of an LFO or an
// envelope can be dragged onto a control to connect the two.
#pragma once

#include "FxPanel.h"

namespace miguelo
{

/** Covers the whole window and lets every click through. Made after all the controls, and gone before them. */
class ModulationLayer : public juce::Component
{
public:
    /** say() shows a message for so many seconds. */
    ModulationLayer (GuiContext&, FxPanel&, std::function<void (const juce::String&, float seconds)> say);

    /** One frame, with the current values of all parameters. */
    void advance (const ParamValues&, const Telemetry&, float dt);
    void paint (juce::Graphics&) override;

private:
    /** What a source can be dropped on: a control, or the tab of an effect. */
    struct Target
    {
        juce::Component* component;
        ModDest dest;
        ParamControl* shows = nullptr; // the control, if modulation shows on it
        int page = -1;                 // of the effect
    };
    struct Drag
    {
        ModSource source = ModSource::None;
        int finger = 0;
        juce::Point<float> from, to;
        bool toBothParts = false;
        const Target* target = nullptr;
    };

    void connect (ModSource, ModDest);
    void sourceDragged (ModSource, const juce::MouseEvent&, bool isDown);
    void aim();
    const Target* findTarget (juce::Point<float>) const;
    bool isInView (const juce::Component&) const;
    ModDest getChosen() const;
    juce::String describe (const ModOffer&) const;
    juce::Path getOutline (const Target&) const;
    juce::Path getCable() const;
    void repaintTargets();
    bool updateOffers();
    void repaintFlash();

    GuiContext& context;
    FxPanel& fx;
    std::function<void (const juce::String&, float)> say;
    std::vector<Target> targets;
    PatchSettings patch;
    Drag drag;
    std::vector<int> offers; // during a drag: the ModOffer::Kind for every target, -1 for what is out of view
    struct { ParamControl* control = nullptr; float remaining = 0.0f; } flash; // where the amount of a new connection is

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ModulationLayer)
};

} // namespace miguelo
