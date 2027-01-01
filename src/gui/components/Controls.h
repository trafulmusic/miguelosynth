// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt
// Miguelo Synth — the controls bound to synth parameters: knob, slider, number, choice, switch.
//
// They all behave alike, as the manual of any good synth describes:
//   drag up / down          change            shift + drag     fine
//   alt + drag              turn in circles   mouse wheel      steps
//   double / ctrl-click     default value     right click      menu (MIDI learn, type a value, ...)
// Touching a control tells the GuiContext, which shows its name and value on the display.
#pragma once

#include "gui/Theme.h"
#include "plugin/Modulation.h"
#include "plugin/PluginProcessor.h"

namespace miguelo
{

class ParamControl;

/** What the controls share with the editor that hosts them. */
struct GuiContext
{
    explicit GuiContext (MigueloProcessor& p) : processor (p) {}

    MigueloProcessor& processor;
    juce::Component* menuParent = nullptr; // menus inside the scaled window grow and shrink with it
    std::vector<ParamControl*> controls;   // all that there are

    /** The mouse has come over a control. */
    std::function<void (const ParamControl&)> onHover;
    /** A control was clicked, dragged or changed otherwise (editing true while the mouse button is down). */
    std::function<void (const ParamControl&, bool editing)> onTouch;
    /** Both for what is not a control of its own, like a handle in a picture. */
    std::function<void (const juce::String& name, const juce::String& value, bool editing)> onValue;
    /** A short message for the user ("Filter A copied"). */
    std::function<void (const juce::String&)> onMessage;
    /** Connects a source of modulation to a destination, and tells the user. */
    std::function<void (ModSource, ModDest)> connect;
    /** The title of a source of modulation is dragged, and let go in the end (isDown false). */
    std::function<void (ModSource, const juce::MouseEvent&, bool isDown)> onSourceDragged;

    ParamValues getValues() const;
};

//==============================================================================
/** Base: owns the parameter link and every gesture. Subclasses only paint. */
class ParamControl : public juce::Component,
                     public juce::SettableTooltipClient
{
public:
    ParamControl (GuiContext&, int paramIndex, juce::Colour accent = colours::banana);
    ~ParamControl() override;

    int getParamIndex() const                 { return index; }
    const ParamInfo& getInfo() const          { return paramInfo (index); }
    float getValue() const                    { return value; }                       // real units
    float getPosition() const                 { return valueToNormalised (getInfo(), value); }
    juce::String getValueText() const         { return juce::String::fromUTF8 (valueToText (getInfo(), value).c_str()); }
    bool isBeingEdited() const                { return dragging; }

    /** Replaces the caption from the parameter table; an empty string hides it. */
    void setCaption (const juce::String& text) { caption = text; repaint(); }
    const juce::String& getCaption() const    { return caption; }
    /** A small padlock on it: loading another sound leaves it alone. */
    void showLock (bool);
    /** What the right mouse button offers. */
    juce::PopupMenu makeMenu();
    /** Opens a field for a value, over the control itself or over another one. In the end the value counts only if it is still wanted. */
    void typeValue (juce::Component* over = nullptr, std::function<bool()> isWanted = {});

    /** What modulation adds, as shares of the control's whole way: the least, the most, and what it is right now if a note is there to hear it. */
    struct Modulation { float low = 0.0f, high = 0.0f, now = 0.0f; bool isHeard = false; };
    /** Only knobs and boxes show it. Repaints what has moved so far that it can be seen. */
    void showModulation (const Modulation&);
    const Modulation& getModulation() const   { return modulation; }
    /** The shape to light up, a little larger than what is drawn. */
    virtual juce::Path getOutline() const;

    void mouseEnter (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void paintOverChildren (juce::Graphics&) override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

protected:
    /** Called whenever the value changed, from the GUI or the host. */
    virtual void valueChanged() { repaint(); }
    /** Plain click without dragging. Default: nothing. */
    virtual void clicked (const juce::MouseEvent&) {}
    /** A square. Default: in the top right corner. */
    virtual juce::Rectangle<float> placeForLock() const;
    /** Where the dot is that moves with the modulation, and how long its whole way is. */
    virtual juce::Rectangle<float> placeForDot() const { return {}; }
    virtual float lengthOfWay() const { return 0.0f; }
    bool isModulated() const { return modulation.low < modulation.high; }
    juce::Colour modulationColour() const { return accent == colours::mod ? colours::cream : colours::mod; }
    void drawDot (juce::Graphics&) const;

    void setPosition (float normalised);      // one step of a drag, call between begin and end
    void setValueAsGesture (float realValue); // a complete, undoable change
    void beginEdit();
    void endEdit();
    void showMenu();
    void step (int direction);                // next / previous whole step

    GuiContext& context;
    const int index;
    const juce::Colour accent;
    juce::String caption;
    float pixelsForFullRange = 180.0f;

private:
    void addModulation (juce::PopupMenu&, ModDest);
    void removeConnection (const ModConnection&);

    float value = 0.0f;
    float dragPosition = 0.0f, lastAngle = 0.0f;
    float wheelTravel = 0.0f;
    juce::uint32 lastWheelTime = 0;
    juce::Point<float> lastDrag;
    bool dragging = false, locked = false;
    Modulation modulation;
    float pixels = 1.0f; // of the screen, per unit of the layout
    std::unique_ptr<juce::TextEditor> valueEditor;
    juce::ParameterAttachment attachment;
};

//==============================================================================
/** Banana-slice knob with value arc and caption. The slice takes the width of the component, the
    caption the 15 points below it. While hovered or turned the caption shows the value.
    What can be modulated has a second arc inside the first, for how far that goes, with a dot where it is. */
class Knob : public ParamControl
{
public:
    Knob (GuiContext&, int paramIndex, juce::Colour accent = colours::banana);
    void paint (juce::Graphics&) override;
    juce::Path getOutline() const override;
    static constexpr int kCaptionHeight = 15;

protected:
    juce::Rectangle<float> placeForLock() const override;
    juce::Rectangle<float> placeForDot() const override;
    float lengthOfWay() const override;

private:
    struct Arc { float radius, width; };
    juce::Rectangle<float> getRing() const;  // the square around it
    Arc getValueArc() const;
    Arc getModulationArc() const;
    const bool hasModulationArc, goesRound;
};

/** Vertical fader with a thin track, for envelopes and steps. Caption underneath. */
class Fader : public ParamControl
{
public:
    Fader (GuiContext&, int paramIndex, juce::Colour accent = colours::banana);
    void paint (juce::Graphics&) override;
};

/** A number or a choice in a small dark box: drag, wheel, or click for the list (choices). */
class ValueBox : public ParamControl
{
public:
    ValueBox (GuiContext&, int paramIndex, juce::Colour accent = colours::banana);
    void paint (juce::Graphics&) override;
    juce::Path getOutline() const override;
    /** Caption to the left (true) or above the box (false). */
    void setCaptionOnLeft (bool shouldBeOnLeft, int captionWidth) { captionOnLeft = shouldBeOnLeft; captionSize = captionWidth; repaint(); }

protected:
    void clicked (const juce::MouseEvent&) override;
    juce::Rectangle<float> placeForDot() const override;
    float lengthOfWay() const override;

private:
    juce::Rectangle<float> getBox() const;                   // without the caption
    juce::Point<float> placeOnLine (float modulation) const; // along the lower edge, 0 in the middle
    bool captionOnLeft = false;
    int captionSize = 13;
};

/** On/off: a small lamp with its caption to the right, or a filled pill (asPill). */
class Switch : public ParamControl
{
public:
    Switch (GuiContext&, int paramIndex, juce::Colour accent = colours::banana, bool asPill = false);
    void paint (juce::Graphics&) override;

protected:
    void clicked (const juce::MouseEvent&) override;
    juce::Rectangle<float> placeForLock() const override;

private:
    juce::Rectangle<float> getLamp() const;
    const bool pill;
};

/** A row of exclusive segments for short choices (filter type, slope, trigger mode...). */
class Segments : public ParamControl
{
public:
    Segments (GuiContext&, int paramIndex, juce::StringArray shortNames, juce::Colour accent = colours::banana);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override { repaint(); } // the highlighted cell follows the mouse

private:
    juce::StringArray names;
};

//==============================================================================
/** Small momentary button that is not a parameter (C, P, arrows...). */
class TinyButton : public juce::Button
{
public:
    explicit TinyButton (const juce::String& text, const juce::String& tooltip = {});
    std::function<void()> onRightClick;
    void paintButton (juce::Graphics&, bool isOver, bool isDown) override;
    void mouseDown (const juce::MouseEvent&) override;
};

} // namespace miguelo
