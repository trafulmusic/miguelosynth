// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt

#include "Controls.h"

namespace miguelo
{
namespace
{
constexpr float kArcStart = -juce::MathConstants<float>::pi * 0.75f;
constexpr float kArcEnd = juce::MathConstants<float>::pi * 0.75f;
constexpr float kFineFactor = 0.1f;
constexpr float kBeyond = 0.05f; // so far an arc goes on where modulation goes past the end

/** Lets screen readers read and change a parameter. */
class ParamValueInterface : public juce::AccessibilityValueInterface
{
public:
    ParamValueInterface (const ParamControl& c, std::function<void (float)> setter) : control (c), set (std::move (setter)) {}

    bool isReadOnly() const override { return false; }
    double getCurrentValue() const override { return control.getValue(); }
    juce::String getCurrentValueAsString() const override { return control.getValueText(); }
    void setValue (double v) override { set ((float) v); }
    void setValueAsString (const juce::String& s) override { set (textToValue (control.getInfo(), s.toStdString())); }
    AccessibleValueRange getRange() const override
    {
        const auto& p = control.getInfo();
        const double step = p.type == ParamType::Float ? 0.01 * (p.max - p.min) : 1.0;
        return { { p.min, p.max }, step };
    }

private:
    const ParamControl& control;
    std::function<void (float)> set;
};
} // namespace

ParamValues GuiContext::getValues() const
{
    ParamValues values;
    for (int i = 0; i < kNumParams; ++i) values[(size_t) i] = processor.getValue (i);
    return values;
}

//==============================================================================
ParamControl::ParamControl (GuiContext& c, int paramIndex, juce::Colour accentColour)
    : context (c), index (paramIndex), accent (accentColour), caption (paramInfo (paramIndex).label),
      attachment (c.processor.getParam (paramIndex), [this] (float v) { value = v; valueChanged(); }, &c.processor.getUndoManager())
{
    setTitle (juce::String (getInfo().name));
    setRepaintsOnMouseActivity (true);
    attachment.sendInitialUpdate();
    context.controls.push_back (this);
}

ParamControl::~ParamControl()
{
    if (dragging) attachment.endGesture(); // the window was closed in mid-drag
    std::erase (context.controls, this);
}

void ParamControl::beginEdit()
{
    dragging = true;
    dragPosition = getPosition();
    attachment.beginGesture();
}

void ParamControl::endEdit()
{
    dragging = false;
    attachment.endGesture();
    repaint();
}

void ParamControl::setPosition (float normalised)
{
    attachment.setValueAsPartOfGesture (normalisedToValue (getInfo(), normalised));
}

void ParamControl::setValueAsGesture (float realValue)
{
    attachment.setValueAsCompleteGesture (sanitiseValue (getInfo(), realValue));
    if (context.onTouch) context.onTouch (*this, false);
}

void ParamControl::step (int direction)
{
    setValueAsGesture (value + (float) direction);
}

//==============================================================================
void ParamControl::mouseEnter (const juce::MouseEvent&)
{
    if (context.onHover) context.onHover (*this);
}

void ParamControl::mouseExit (const juce::MouseEvent&) {}

void ParamControl::mouseDown (const juce::MouseEvent& e)
{
    auto& midi = context.processor.getMidiMap();
    if (midi.isLearning()) midi.controlTouched (index);

    if (e.mods.isPopupMenu()) { showMenu(); return; }
    if (e.mods.isCommandDown() || e.mods.isCtrlDown()) { setValueAsGesture (getInfo().def); return; }

    lastDrag = e.position;
    lastAngle = getLocalBounds().toFloat().getCentre().getAngleToPoint (e.position);
    beginEdit();
    if (context.onTouch) context.onTouch (*this, true);
}

void ParamControl::mouseDrag (const juce::MouseEvent& e)
{
    if (! dragging) return;

    float delta = 0.0f;
    if (e.mods.isAltDown())
    {
        const float angle = getLocalBounds().toFloat().getCentre().getAngleToPoint (e.position);
        const float turn = std::remainder (angle - lastAngle, juce::MathConstants<float>::twoPi);
        delta = turn / (kArcEnd - kArcStart);
        lastAngle = angle;
    }
    else
        delta = ((lastDrag.y - e.position.y) + 0.35f * (e.position.x - lastDrag.x)) / pixelsForFullRange;

    lastDrag = e.position;
    dragPosition = juce::jlimit (0.0f, 1.0f, dragPosition + delta * (e.mods.isShiftDown() ? kFineFactor : 1.0f));
    setPosition (dragPosition);
    if (context.onTouch) context.onTouch (*this, true);
}

void ParamControl::mouseUp (const juce::MouseEvent& e)
{
    if (! dragging) return;
    endEdit();
    if (! e.source.hasMovedSignificantlySincePressed()) clicked (e); // mouseWasDragged...() also says yes after 0.3 s
    if (context.onTouch) context.onTouch (*this, false);
}

void ParamControl::mouseDoubleClick (const juce::MouseEvent& e)
{
    // The first of the two clicks has already opened a list or thrown a switch
    if (! e.mods.isPopupMenu() && (getInfo().type == ParamType::Float || getInfo().type == ParamType::Int)) setValueAsGesture (getInfo().def);
}

void ParamControl::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    // macOS turns Shift + wheel into a sideways move: up arrives as left
    const float sideways = e.mods.isShiftDown() && ! wheel.isSmooth ? wheel.deltaX : -wheel.deltaX;
    float amount = (std::abs (wheel.deltaY) > std::abs (wheel.deltaX) ? wheel.deltaY : sideways) * (wheel.isReversed ? -1.0f : 1.0f);
    // macOS lets a swipe run out, but a control stands still once the fingers have left the trackpad
    if (dragging || wheel.isInertial || std::abs (amount) < 1.0e-6f) return;
   #if JUCE_MAC
    if (! wheel.isSmooth) amount = std::copysign (juce::jmax (0.2f, std::abs (amount)), amount); // a slow notch is less than a fifth of that on other systems
   #endif

    // All the events of one swipe are one step to undo
    const auto now = juce::Time::getMillisecondCounter();
    if (now - std::exchange (lastWheelTime, now) > 500) { context.processor.getUndoManager().beginNewTransaction(); wheelTravel = 0.0f; }
    auto set = [this] (float v)
    {
        // At the end of the range there is nothing to tell the host
        if (const float target = sanitiseValue (getInfo(), v); ! juce::approximatelyEqual (target, value)) context.processor.setValue (index, target);
        if (context.onTouch) context.onTouch (*this, false);
    };

    if (getInfo().type == ParamType::Float)
        set (normalisedToValue (getInfo(), getPosition() + amount * (e.mods.isShiftDown() ? 0.02f : 0.15f)));
    else
    {
        // A wheel sends one event per notch, a trackpad dozens of tiny ones
       #if JUCE_MAC
        const bool isNotch = ! wheel.isSmooth;
       #else
        const bool isNotch = std::abs (amount) > 0.15f;
       #endif
        wheelTravel = isNotch ? amount : wheelTravel + amount;
        if (isNotch || std::abs (wheelTravel) > 0.1f) set (value + (std::exchange (wheelTravel, 0.0f) > 0.0f ? 1.0f : -1.0f));
    }
}

//==============================================================================
juce::PopupMenu ParamControl::makeMenu()
{
    auto& midi = context.processor.getMidiMap();
    const int cc = midi.getCcFor (index);
    juce::Component::SafePointer<ParamControl> safe (this);

    juce::PopupMenu menu;
    menu.addSectionHeader (juce::String (getInfo().name) + "   " + getValueText());
    if (getInfo().type == ParamType::Float || getInfo().type == ParamType::Int)
        menu.addItem ("Type a value...", [safe] { if (safe) safe->typeValue(); });
    menu.addItem ("Reset to default", [safe] { if (safe) safe->setValueAsGesture (safe->getInfo().def); });
    menu.addSeparator();
    if (const auto dest = destinationOf (index); dest != ModDest::None) { addModulation (menu, dest); menu.addSeparator(); }
    menu.addItem ("MIDI Learn", [safe]
    {
        if (safe == nullptr) return;
        auto& map = safe->context.processor.getMidiMap();
        map.startLearning();
        map.controlTouched (safe->index);
        if (safe->context.onMessage) safe->context.onMessage ("Move a knob on your controller");
    });
    menu.addItem (cc >= 0 ? "Forget MIDI CC " + juce::String (cc) : juce::String ("No MIDI CC assigned"), cc >= 0, false,
                  [safe] { if (safe) safe->context.processor.getMidiMap().clear (safe->index); });
    if (getInfo().inPreset)
    {
        const auto& locks = context.processor.getPresets().getLocks();
        auto addLock = [&] (const juce::String& text, const std::vector<int>& params)
        {
            const bool isLocked = std::all_of (params.begin(), params.end(), [&locks] (int i) { return locks.isLocked (i); });
            menu.addItem (text, true, isLocked, [safe, params, isLocked]
            {
                if (safe == nullptr) return;
                safe->context.processor.getPresets().setLocked (params, ! isLocked);
                if (safe->context.onMessage) safe->context.onMessage (isLocked ? "Unlocked" : "Locked: other presets leave it alone");
            });
        };
        menu.addSeparator();
        addLock ("Lock", { index });
        if (const auto section = sectionOf (index, context.processor.getValue (kAmpLinkParam) >= 0.5f); section.params.size() > 1)
            addLock ("Lock all of " + juce::String (section.name), section.params);
    }

    if (auto* editor = findParentComponentOfClass<juce::AudioProcessorEditor>())
        if (auto* host = editor->getHostContext())
            if (const auto hostMenu = host->getContextMenuForParameter (&context.processor.getParam (index)))
            {
                const auto items = hostMenu->getEquivalentPopupMenu();
                if (items.getNumItems() > 0)
                {
                    menu.addSeparator();
                    menu.addSubMenu ("Host", items);
                }
            }

    menu.setLookAndFeel (&getLookAndFeel());
    return menu;
}

/** Everything that dragging the title of a source can do, for those who do not use the mouse. */
void ParamControl::addModulation (juce::PopupMenu& menu, ModDest dest)
{
    juce::Component::SafePointer<ParamControl> safe (this);
    const auto values = context.getValues();
    auto addSources = [&] (ModDest to)
    {
        juce::PopupMenu sources;
        for (int i = 1; i < (int) ModSource::Count; ++i)
        {
            const auto kind = offerConnection ((ModSource) i, to, values).kind;
            sources.addItem (juce::String (nameOf ((ModSource) i)), kind != ModOffer::NoPlace, kind == ModOffer::Existing,
                             [safe, i, to] { if (safe && safe->context.connect) safe->context.connect ((ModSource) i, to); });
        }
        menu.addSubMenu ("Modulate " + juce::String (describe (to)) + " with", sources);
    };
    addSources (dest);
    if (const auto both = forBothParts (dest); both != ModDest::None && both != dest) addSources (both);

    for (const auto& c : connectionsTo (dest, values))
    {
        const auto isThere = [safe, c] { return safe != nullptr && ! changesToRemove (c, safe->context.getValues()).empty(); }; // another preset may come meanwhile
        juce::PopupMenu one;
        one.addItem ("Change the amount...", [safe, c, isThere]
        {
            if (! isThere()) return;
            for (auto* other : safe->context.controls)
                if (other->getParamIndex() == c.amountParam) { other->typeValue (safe, isThere); return; }
        });
        one.addItem ("Remove", [safe, c] { if (safe) safe->removeConnection (c); });
        menu.addSubMenu (juce::String (describe (c)), one);
    }
}

void ParamControl::removeConnection (const ModConnection& c)
{
    const auto changes = changesToRemove (c, context.getValues());
    if (changes.empty()) return;
    auto& undo = context.processor.getUndoManager();
    undo.beginNewTransaction();
    for (const auto& [param, newValue] : changes) context.processor.setValue (param, newValue);
    undo.beginNewTransaction();
    if (context.onMessage) context.onMessage (juce::String (nameOf (c.source) + " > " + nameOf (c.dest)) + " removed");
}

void ParamControl::showMenu() { makeMenu().showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withParentComponent (context.menuParent)); }

void ParamControl::typeValue (juce::Component* over, std::function<bool()> isWanted)
{
    auto* top = context.menuParent; // so that the field is as big as everything else
    if (top == nullptr) return;
    if (over == nullptr) over = this;

    valueEditor = std::make_unique<juce::TextEditor>();
    valueEditor->setFont (getFont (FontWeight::SemiBold, 15.0f));
    valueEditor->setJustification (juce::Justification::centred);
    valueEditor->setText (getValueText(), false);
    valueEditor->setTitle (getTitle());
    top->addAndMakeVisible (*valueEditor);
    valueEditor->setBounds (top->getLocalArea (over, over->getLocalBounds()).withSizeKeepingCentre (92, 26).constrainedWithin (top->getLocalBounds()));
    valueEditor->grabKeyboardFocus();
    valueEditor->selectAll();

    // The editor cannot delete itself inside its own callback
    auto close = [safe = juce::Component::SafePointer<ParamControl> (this), isWanted] (bool apply)
    {
        juce::MessageManager::callAsync ([safe, isWanted, apply]
        {
            if (safe == nullptr || safe->valueEditor == nullptr) return;
            if (apply && (isWanted == nullptr || isWanted())) safe->setValueAsGesture (textToValue (safe->getInfo(), safe->valueEditor->getText().toStdString()));
            safe->valueEditor.reset();
        });
    };
    valueEditor->onReturnKey = [close] { close (true); };
    valueEditor->onEscapeKey = [close] { close (false); };
    valueEditor->onFocusLost = [close] { close (false); };
}

//==============================================================================
void ParamControl::showLock (bool shouldShow)
{
    if (std::exchange (locked, shouldShow) != shouldShow) repaint();
}

juce::Rectangle<float> ParamControl::placeForLock() const
{
    return juce::Rectangle<float> (4.5f, 4.5f).withCentre ({ (float) getWidth() - 2.5f, 2.9f }); // narrow boxes have text up to their edge
}

void ParamControl::showModulation (const Modulation& m)
{
    const float visible = 0.5f / juce::jmax (1.0f, lengthOfWay() * pixels); // half a pixel
    auto moved = [visible] (float a, float b) { return std::abs (a - b) >= visible; };
    const bool wasModulated = isModulated();
    if ((m.low < m.high) != wasModulated || moved (m.low, modulation.low) || moved (m.high, modulation.high))
    {
        modulation = m;
        repaint();
    }
    else if (wasModulated && (m.isHeard != modulation.isHeard || (m.isHeard && moved (m.now, modulation.now))))
    {
        // Only the dot has moved, and there can be many of them
        if (modulation.isHeard) repaint (placeForDot().expanded (1.0f).getSmallestIntegerContainer());
        modulation.now = m.now;
        modulation.isHeard = m.isHeard;
        if (modulation.isHeard) repaint (placeForDot().expanded (1.0f).getSmallestIntegerContainer());
    }
}

void ParamControl::drawDot (juce::Graphics& g) const
{
    if (! isModulated() || ! modulation.isHeard) return;
    const auto place = placeForDot();
    g.setColour (colours::inkDark);
    g.fillEllipse (place);
    g.setColour (colours::cream);
    g.fillEllipse (place.reduced (1.0f));
}

juce::Path ParamControl::getOutline() const
{
    juce::Path p;
    p.addRoundedRectangle (getLocalBounds().toFloat().expanded (1.0f), 7.0f);
    return p;
}

void ParamControl::paintOverChildren (juce::Graphics& g)
{
    pixels = g.getInternalContext().getPhysicalPixelScaleFactor();
    if (! locked) return;
    const auto place = placeForLock();
    const auto padlock = place.withSizeKeepingCentre (place.getWidth(), 1.2f * place.getHeight());
    g.setColour (colours::ink);
    g.fillRoundedRectangle (padlock.expanded (1.0f), 2.0f);
    drawPadlock (g, padlock, colours::cream);
}

std::unique_ptr<juce::AccessibilityHandler> ParamControl::createAccessibilityHandler()
{
    // Not every system offers the menu of something that is no menu button, but all of them can press
    auto openMenu = [this] { showMenu(); };
    return std::make_unique<juce::AccessibilityHandler> (*this, juce::AccessibilityRole::slider,
                                                         juce::AccessibilityActions().addAction (juce::AccessibilityActionType::showMenu, openMenu).addAction (juce::AccessibilityActionType::press, openMenu),
                                                         juce::AccessibilityHandler::Interfaces { std::make_unique<ParamValueInterface> (*this, [this] (float v) { setValueAsGesture (v); }) });
}

//==============================================================================
Knob::Knob (GuiContext& c, int paramIndex, juce::Colour accentColour)
    : ParamControl (c, paramIndex, accentColour),
      hasModulationArc (knobTravel (destinationOf (paramIndex)) > 0.0f && forBothParts (destinationOf (paramIndex)) != destinationOf (paramIndex)), // what comes from both shows on the knobs of A and B
      goesRound (destinationOf (paramIndex) == ModDest::PhaseA || destinationOf (paramIndex) == ModDest::PhaseB)
{
}

juce::Rectangle<float> Knob::getRing() const
{
    const auto area = getLocalBounds().toFloat().withTrimmedBottom (caption.isEmpty() ? 0.0f : (float) kCaptionHeight);
    const float size = juce::jmin (area.getWidth(), area.getHeight());
    return area.withSizeKeepingCentre (size, size);
}

Knob::Arc Knob::getValueArc() const
{
    const float size = getRing().getWidth(), width = juce::jmax (2.2f, size * 0.065f);
    return { size * 0.5f - width * 0.5f - 0.5f, width };
}

Knob::Arc Knob::getModulationArc() const
{
    const auto outer = getValueArc();
    const float width = juce::jmax (1.7f, getRing().getWidth() * 0.045f);
    return { outer.radius - 0.5f * outer.width - 0.6f - 0.5f * width, width };
}

float Knob::lengthOfWay() const { return hasModulationArc ? getModulationArc().radius * (kArcEnd - kArcStart) : 0.0f; }

juce::Rectangle<float> Knob::placeForDot() const
{
    float at = getPosition() + getModulation().now;
    at = goesRound ? at - std::floor (at) : juce::jlimit (-kBeyond, 1.0f + kBeyond, at);
    const float size = 2.0f * juce::jmax (2.0f, getRing().getWidth() * 0.045f) + 2.0f; // with its rim
    return juce::Rectangle<float> (size, size).withCentre (getRing().getCentre().getPointOnCircumference (getModulationArc().radius, kArcStart + at * (kArcEnd - kArcStart)));
}

juce::Path Knob::getOutline() const
{
    juce::Path p;
    p.addEllipse (getRing().expanded (1.0f));
    return p;
}

/** In the gap at the bottom of the ring. */
juce::Rectangle<float> Knob::placeForLock() const
{
    const auto ring = getRing();
    const float width = juce::jlimit (5.0f, 8.0f, 0.16f * ring.getWidth());
    return juce::Rectangle<float> (width, width).withCentre ({ ring.getCentreX(), juce::jmin (ring.getBottom() - 0.45f * width, (float) getHeight() - 0.6f * width - 1.5f) });
}

void Knob::paint (juce::Graphics& g)
{
    const bool hot = isBeingEdited() || isMouseOver();
    const auto captionArea = getLocalBounds().toFloat().removeFromBottom (caption.isEmpty() ? 0.0f : (float) kCaptionHeight);
    const float size = getRing().getWidth();
    const auto centre = getRing().getCentre();
    const float pos = getPosition(), origin = getInfo().min < 0.0f ? valueToNormalised (getInfo(), 0.0f) : 0.0f;

    auto draw = [&g, centre] (const Arc& arc, float from, float to, juce::Colour colour)
    {
        juce::Path p;
        p.addCentredArc (centre.x, centre.y, arc.radius, arc.radius, 0.0f, kArcStart + from * (kArcEnd - kArcStart), kArcStart + to * (kArcEnd - kArcStart), true);
        g.setColour (colour);
        g.strokePath (p, juce::PathStrokeType (arc.width, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    };
    const auto ring = getValueArc();
    draw (ring, 0.0f, 1.0f, colours::inkLight);
    if (std::abs (pos - origin) > 0.004f) draw (ring, juce::jmin (origin, pos), juce::jmax (origin, pos), hot ? accent.brighter (0.25f) : accent);

    float slice = ring.radius - ring.width * 1.35f;
    if (hasModulationArc)
    {
        const auto inner = getModulationArc();
        slice = inner.radius - 0.5f * inner.width - 0.6f; // also without modulation, so that nothing jumps when it comes
        const float low = pos + getModulation().low, high = pos + getModulation().high;
        if (isModulated() && ! goesRound)
            draw (inner, juce::jlimit (-kBeyond, 1.0f + kBeyond, low), juce::jlimit (-kBeyond, 1.0f + kBeyond, high), modulationColour());
        else if (isModulated())
        {
            const float from = low - std::floor (low), to = from + juce::jmin (1.0f, high - low);
            draw (inner, from, juce::jmin (1.0f, to), modulationColour());
            if (to > 1.0f) draw (inner, 0.0f, to - 1.0f, modulationColour());
        }
    }
    drawBananaSlice (g, centre, slice, kArcStart + pos * (kArcEnd - kArcStart), hot ? 1.06f : 1.0f);
    if (hasModulationArc) drawDot (g);

    if (caption.isNotEmpty())
        drawLabel (g, hot ? getValueText() : caption, captionArea.expanded (6.0f, 0.0f), hot ? FontWeight::SemiBold : FontWeight::Medium,
                   juce::jlimit (10.0f, 12.5f, 8.0f + size * 0.09f), hot ? accent : colours::cream);
}

//==============================================================================
Fader::Fader (GuiContext& c, int paramIndex, juce::Colour accentColour) : ParamControl (c, paramIndex, accentColour)
{
    pixelsForFullRange = 90.0f;
}

void Fader::paint (juce::Graphics& g)
{
    const bool hot = isBeingEdited() || isMouseOver();
    auto area = getLocalBounds().toFloat();
    if (caption.isNotEmpty())
        drawLabel (g, caption, area.removeFromBottom (14.0f), FontWeight::SemiBold, 11.5f, hot ? accent : colours::cream);

    area = area.reduced (0.0f, 5.0f);
    const auto track = area.withSizeKeepingCentre (5.0f, area.getHeight());
    g.setColour (colours::inkDark);
    g.fillRoundedRectangle (track, 2.5f);

    const float y = area.getBottom() - getPosition() * area.getHeight();
    g.setColour (hot ? accent.brighter (0.25f) : accent);
    g.fillRoundedRectangle (track.withTop (y), 2.5f);

    const auto thumb = juce::Rectangle<float> (juce::jmin (16.0f, area.getWidth()), 9.0f).withCentre ({ area.getCentreX(), y });
    g.setColour (juce::Colours::black.withAlpha (0.4f));
    g.fillRoundedRectangle (thumb.translated (0.0f, 1.2f), 4.5f);
    g.setGradientFill ({ colours::cream, 0.0f, thumb.getY(), juce::Colour (0xffffe08a), 0.0f, thumb.getBottom(), false });
    g.fillRoundedRectangle (thumb, 4.5f);
    g.setColour (colours::ink);
    g.fillRect (thumb.withSizeKeepingCentre (thumb.getWidth() * 0.5f, 1.4f));
}

//==============================================================================
ValueBox::ValueBox (GuiContext& c, int paramIndex, juce::Colour accentColour) : ParamControl (c, paramIndex, accentColour)
{
    // About seven points of travel per step, but never an endless drag
    const auto& p = getInfo();
    if (p.type != ParamType::Float) pixelsForFullRange = juce::jlimit (60.0f, 260.0f, 7.0f * (p.max - p.min));
}

juce::Rectangle<float> ValueBox::getBox() const
{
    const auto area = getLocalBounds().toFloat();
    if (caption.isEmpty()) return area;
    return captionOnLeft ? area.withTrimmedLeft ((float) captionSize) : area.withTrimmedTop ((float) captionSize);
}

juce::Path ValueBox::getOutline() const
{
    juce::Path p;
    p.addRoundedRectangle (getBox().expanded (1.0f), 8.0f);
    return p;
}

float ValueBox::lengthOfWay() const { return 0.5f * getBox().getWidth() - 6.0f; }

juce::Point<float> ValueBox::placeOnLine (float amount) const
{
    return { getBox().getCentreX() + lengthOfWay() * juce::jlimit (-1.0f, 1.0f, amount), getBox().getBottom() - 3.0f };
}

juce::Rectangle<float> ValueBox::placeForDot() const { return juce::Rectangle<float> (6.0f, 6.0f).withCentre (placeOnLine (getModulation().now)); }

void ValueBox::paint (juce::Graphics& g)
{
    const bool hot = isBeingEdited() || isMouseOver();
    auto area = getLocalBounds().toFloat();
    if (caption.isNotEmpty() && captionSize > 0)
        drawLabel (g, caption, captionOnLeft ? area.removeFromLeft ((float) captionSize) : area.removeFromTop ((float) captionSize),
                   FontWeight::Medium, 11.0f, colours::creamDim, captionOnLeft ? juce::Justification::centredLeft : juce::Justification::centred);

    drawWell (g, area, juce::jmin (7.0f, area.getHeight() * 0.4f));
    if (isModulated())
    {
        g.setColour (modulationColour());
        g.drawLine ({ placeOnLine (getModulation().low), placeOnLine (getModulation().high) }, 2.0f);
        drawDot (g);
    }
    if (hot)
    {
        g.setColour (accent.withAlpha (0.7f));
        g.drawRoundedRectangle (area.reduced (0.75f), juce::jmin (7.0f, area.getHeight() * 0.4f), 1.2f);
    }

    const bool isChoice = getInfo().type == ParamType::Choice;
    const bool hasArrow = isChoice && area.getWidth() > 48.0f; // a narrow box needs all of its room for the text
    if (hasArrow)
    {
        const auto arrow = area.removeFromRight (juce::jmin (14.0f, area.getHeight()));
        juce::Path p;
        p.addTriangle (-3.2f, -1.8f, 3.2f, -1.8f, 0.0f, 2.4f);
        g.setColour (hot ? accent : colours::creamDim);
        g.fillPath (p, juce::AffineTransform::translation (arrow.getCentreX() - 2.0f, arrow.getCentreY()));
    }
    const bool isNone = isChoice && getValue() < 0.5f && getInfo().choices.front() == "None";
    const auto text = isNone ? "-" : getValueText();
    const auto space = area.reduced (hasArrow ? 5.0f : 3.0f, 0.0f);
    float height = juce::jmin (13.0f, area.getHeight() * 0.72f);
    height *= juce::jlimit (hasArrow ? 0.75f : 0.0f, 1.0f, space.getWidth() / juce::GlyphArrangement::getStringWidth (getFont (FontWeight::SemiBold, height), text));
    drawLabel (g, text, space, FontWeight::SemiBold, height, isNone ? colours::creamDim : (hot ? accent : colours::cream),
               hasArrow ? juce::Justification::centredLeft : juce::Justification::centred);
}

void ValueBox::clicked (const juce::MouseEvent&)
{
    if (getInfo().type != ParamType::Choice) return;

    juce::PopupMenu menu;
    const auto& choices = getInfo().choices;
    juce::Component::SafePointer<ValueBox> safe (this);
    for (size_t i = 0; i < choices.size(); ++i)
    {
        juce::PopupMenu::Item item { juce::String (choices[i]) }; // with round brackets this would declare a function
        item.setTicked ((int) getValue() == (int) i);
        item.setAction ([safe, i] { if (safe) safe->setValueAsGesture ((float) i); });
        item.shouldBreakAfter = choices.size() > 20 && i > 0 && i % 12 == 0 && i + 1 < choices.size(); // keeps the A / B / AB triplets together
        menu.addItem (std::move (item));
    }
    menu.setLookAndFeel (&getLookAndFeel());
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withParentComponent (context.menuParent));
}

//==============================================================================
Switch::Switch (GuiContext& c, int paramIndex, juce::Colour accentColour, bool asPill) : ParamControl (c, paramIndex, accentColour), pill (asPill) {}

void Switch::clicked (const juce::MouseEvent&)
{
    setValueAsGesture (getValue() < 0.5f ? 1.0f : 0.0f);
}

juce::Rectangle<float> Switch::getLamp() const
{
    const float d = juce::jmin (11.0f, (float) getHeight() - 3.0f);
    return juce::Rectangle<float> (d, d).withCentre ({ d * 0.5f + 2.0f, 0.5f * (float) getHeight() });
}

/** On the edge of the lamp, for the caption may need all of the rest. */
juce::Rectangle<float> Switch::placeForLock() const
{
    return pill ? ParamControl::placeForLock() : juce::Rectangle<float> (5.0f, 5.0f).withCentre (getLamp().getTopRight().translated (-0.5f, 1.5f));
}

void Switch::paint (juce::Graphics& g)
{
    const bool on = getValue() >= 0.5f, hot = isMouseOver();
    auto area = getLocalBounds().toFloat();

    if (pill)
    {
        const auto r = area.reduced (0.5f);
        g.setColour (on ? (hot ? accent.brighter (0.2f) : accent) : (hot ? colours::inkLine : colours::inkLight));
        g.fillRoundedRectangle (r, juce::jmin (r.getHeight() * 0.5f, 9.0f));
        drawLabel (g, caption, r.reduced (3.0f, 0.0f), FontWeight::SemiBold, juce::jmin (13.0f, r.getHeight() * 0.66f), on ? colours::ink : colours::cream);
        return;
    }

    const auto lamp = getLamp();
    if (on)
    {
        g.setColour (accent.withAlpha (0.28f));
        g.fillEllipse (lamp.expanded (2.5f));
    }
    g.setColour (on ? accent : colours::inkDark);
    g.fillEllipse (lamp);
    g.setColour (on ? accent.brighter (0.4f) : (hot ? accent.withAlpha (0.8f) : colours::inkLine));
    g.drawEllipse (lamp, 1.2f);
    drawLabel (g, caption, area.withTrimmedLeft (lamp.getWidth() + 8.0f), FontWeight::Medium, 12.0f, on || hot ? colours::cream : colours::creamDim, juce::Justification::centredLeft);
}

//==============================================================================
Segments::Segments (GuiContext& c, int paramIndex, juce::StringArray shortNames, juce::Colour accentColour)
    : ParamControl (c, paramIndex, accentColour), names (std::move (shortNames))
{
    jassert (names.size() == (int) getInfo().max + 1);
}

void Segments::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu() || e.mods.isCommandDown() || e.mods.isCtrlDown() || context.processor.getMidiMap().isLearning()) { ParamControl::mouseDown (e); return; }
    setValueAsGesture (std::floor (e.position.x / (float) getWidth() * (float) names.size()));
}

void Segments::paint (juce::Graphics& g)
{
    const auto area = getLocalBounds().toFloat();
    const float corner = juce::jmin (7.0f, area.getHeight() * 0.4f);
    drawWell (g, area, corner);

    const float w = area.getWidth() / (float) names.size();
    const int selected = (int) getValue(), hovered = isMouseOver() ? (int) ((float) getMouseXYRelative().x / w) : -1;
    for (int i = 0; i < names.size(); ++i)
    {
        const auto cell = area.withX (area.getX() + w * (float) i).withWidth (w).reduced (1.5f);
        if (i == selected)
        {
            g.setColour (accent);
            g.fillRoundedRectangle (cell, corner - 1.0f);
        }
        drawLabel (g, names[i], cell, FontWeight::SemiBold, juce::jmin (12.5f, area.getHeight() * 0.62f),
                   i == selected ? colours::ink : (i == hovered ? accent : colours::creamDim));
    }
}

//==============================================================================
TinyButton::TinyButton (const juce::String& label, const juce::String& tip) : juce::Button (label)
{
    setTooltip (tip);
    setTitle (tip.isNotEmpty() ? tip : label);
    setWantsKeyboardFocus (false); // the keys belong to the host
}

void TinyButton::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu() && onRightClick) onRightClick();
    else                                      juce::Button::mouseDown (e);
}

void TinyButton::paintButton (juce::Graphics& g, bool isOver, bool isDown)
{
    const auto r = getLocalBounds().toFloat().reduced (0.5f);
    g.setColour (isDown || getToggleState() ? colours::banana : isOver ? colours::inkLine : colours::inkLight);
    g.fillRoundedRectangle (r, juce::jmin (5.0f, r.getHeight() * 0.4f));
    drawLabel (g, getButtonText(), r, FontWeight::Bold, juce::jmin (13.0f, r.getHeight() * 0.72f), isDown || getToggleState() ? colours::ink : colours::cream);
}

} // namespace miguelo
