// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt
// Miguelo Synth — the modules of the window, one class per kind.
#pragma once

#include "components/Displays.h"

namespace miguelo
{

/** Lies on the title of a source of modulation: drag it onto a control to connect the two. */
class SourceHandle : public juce::Component, public juce::SettableTooltipClient
{
public:
    SourceHandle (GuiContext&, ModSource, juce::Colour);
    /** The title, whose size it takes. */
    void setText (const juce::String&, juce::Point<float> topLeft);
    void paint (juce::Graphics&) override;
    void mouseDrag (const juce::MouseEvent& e) override { if (context.onSourceDragged) context.onSourceDragged (source, e, true); }
    void mouseUp (const juce::MouseEvent& e) override   { if (context.onSourceDragged) context.onSourceDragged (source, e, false); }

private:
    GuiContext& context;
    const ModSource source;
    const juce::Colour colour;
    juce::String text;
};

/** Dark module with a title pill. Owns its controls; bounds are given in the unscaled layout. */
class Panel : public juce::Component
{
public:
    Panel (GuiContext&, const juce::String& title, juce::Colour accent);
    void paint (juce::Graphics&) override;

protected:
    template <typename Control, typename... Args>
    Control& add (juce::Rectangle<int> bounds, int paramIndex, Args&&... args)
    {
        auto control = std::make_unique<Control> (context, paramIndex, std::forward<Args> (args)...);
        auto& ref = *control;
        own (std::move (control), bounds);
        return ref;
    }
    void own (std::unique_ptr<juce::Component>, juce::Rectangle<int> bounds);

    /** C and P buttons in the top right corner for parameters that belong together: some in a row, and one more.
        Those of the same kind can be pasted into each other, also across presets and plugin instances. */
    void addCopyPaste (const juce::String& kind, int firstParam, int numParams, juce::Point<int> topRight, juce::String name = {}, int oneMore = -1);
    void setTitle (const juce::String&);
    /** The title can be dragged onto controls. */
    void makeSource (ModSource);

    GuiContext& context;
    const juce::Colour accent;

private:
    juce::String title;
    std::unique_ptr<SourceHandle> handle;
    std::vector<std::unique_ptr<juce::Component>> children;
};

class OscPanel : public Panel
{
public:
    OscPanel (GuiContext&, int osc); // 0..3

private:
    void dimWidth (int osc);
    Knob& width;
    ParamWatcher watcher;
};

class FilterPanel : public Panel
{
public:
    FilterPanel (GuiContext&, int part);
};

class AmpEnvPanel : public Panel
{
public:
    AmpEnvPanel (GuiContext&, int part);
    /** While they are linked, the envelope of part A is that of both. */
    void showAsLinked (bool);

private:
    const int part;
};

class ModEnvPanel : public Panel
{
public:
    ModEnvPanel (GuiContext&, int env);
};

class LfoPanel : public Panel
{
public:
    LfoPanel (GuiContext&, int lfo);

private:
    Knob& rate;
    ValueBox& division;
    ParamWatcher watcher;
};

class MiscPanel : public Panel
{
public:
    explicit MiscPanel (GuiContext&);
    void paint (juce::Graphics&) override;
};

class FilterCtrlPanel : public Panel
{
public:
    explicit FilterCtrlPanel (GuiContext&);
};

class MixerPanel : public Panel
{
public:
    explicit MixerPanel (GuiContext&);
    LevelMeter meter;
};

//==============================================================================
/** Pitch bend (springs back) or modulation wheel. */
class Wheel : public juce::Component
{
public:
    Wheel (const juce::String& name, bool springsBack, std::function<void (float)> onMove);
    ~Wheel() override { if (dragging && spring) moved (0.0f); } // the window was closed in mid-drag
    void setPosition (float); // -1..1 for the spring-loaded one, else 0..1; ignored while dragged
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

private:
    void moveTo (float);
    const juce::String name;
    const bool spring;
    std::function<void (float)> moved;
    float position = 0.0f, dragStart = 0.0f;
    bool dragging = false;
};

/** Five octaves of cream and ink keys; also shows the notes the arpeggiator plays. */
class Keyboard : public juce::MidiKeyboardComponent
{
public:
    explicit Keyboard (juce::MidiKeyboardState&);
    ~Keyboard() override { clearKeyMappings(); } // lets go of the keys that are down
    void setSoundingKeys (uint64_t low, uint64_t high);

    void drawWhiteNote (int note, juce::Graphics&, juce::Rectangle<float>, bool isDown, bool isOver, juce::Colour, juce::Colour) override;
    void drawBlackNote (int note, juce::Graphics&, juce::Rectangle<float>, bool isDown, bool isOver, juce::Colour) override;

private:
    bool sounds (int note) const { return (sounding[(size_t) note / 64] >> (note % 64)) & 1u; }
    std::array<uint64_t, 2> sounding {};
};

class PerformancePanel : public Panel
{
public:
    explicit PerformancePanel (GuiContext&);
    void advance (const Telemetry&);
    Keyboard& getKeyboard() { return keyboard; }

private:
    Wheel pitch, mod;
    Keyboard keyboard;
};

} // namespace miguelo
