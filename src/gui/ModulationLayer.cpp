// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt

#include "ModulationLayer.h"

namespace miguelo
{
namespace
{
constexpr float kFlashTime = 1.5f;

bool isPitch (ModDest d) { return d == ModDest::PitchA || d == ModDest::PitchB; }

/** Where a control shows what is added to a destination: on a knob as a share of its way. Pitch and the length of a synced LFO
    have no knob, but a line from the middle of a box to both sides: 24 semitones, with more room for the small ones, and ten octaves. */
float shareOfWay (ModDest dest, float added, bool isBox)
{
    if (isPitch (dest)) return std::copysign (std::sqrt (std::abs (added) / 24.0f), added);
    return isBox ? added : added * knobTravel (dest);
}
} // namespace

//==============================================================================
ModulationLayer::ModulationLayer (GuiContext& c, FxPanel& f, std::function<void (const juce::String&, float)> s)
    : context (c), fx (f), say (std::move (s))
{
    setInterceptsMouseClicks (false, false);
    for (auto* control : context.controls)
    {
        const int param = control->getParamIndex();
        const auto dest = destinationOf (param);
        if (dest == ModDest::None) continue;
        // Of the three boxes for the pitch the last one shows it. What comes from Filter Control moves the knobs of both filters
        const bool showsIt = isPitch (dest) ? (param - oscParam (0, OscFine)) % kOscStride == 0 : dest != forBothParts (dest);
        targets.push_back ({ control, dest, showsIt ? control : nullptr });
    }
    for (int page = 0; page < FxPanel::NumPages; ++page)
        if (const auto dest = FxPanel::getDestination (page); dest != ModDest::None) targets.push_back ({ &fx.getTab (page), dest, nullptr, page });

    context.connect = [this] (ModSource source, ModDest dest) { connect (source, dest); };
    context.onSourceDragged = [this] (ModSource source, const juce::MouseEvent& e, bool isDown) { sourceDragged (source, e, isDown); };
}

//==============================================================================
void ModulationLayer::advance (const ParamValues& values, const Telemetry& telemetry, float dt)
{
    patch.decode (values.data());
    const auto ranges = modulationRanges (patch);
    const bool plays = telemetry.activeNotes.load (std::memory_order_relaxed) > 0;
    for (const auto& t : targets)
    {
        const auto& range = ranges[(size_t) t.dest];
        if (t.page >= 0) fx.showModulated (t.page, range.low < range.high);
        if (t.shows == nullptr || ! isInView (*t.component)) continue;
        // Without a note the last one's values stay where they are. The effects go on with them, the voices do not
        const bool isEffect = t.dest >= ModDest::DistAmount && t.dest <= ModDest::ReverbMix;
        const bool isBox = dynamic_cast<ValueBox*> (t.shows) != nullptr;
        // Outside for a moment, when an LFO has not heard yet of its new gain. If the note ends just then, it stays there
        const float now = std::clamp (telemetry.modulation[(size_t) t.dest].load (std::memory_order_relaxed), range.low, range.high);
        t.shows->showModulation ({ shareOfWay (t.dest, range.low, isBox), shareOfWay (t.dest, range.high, isBox), shareOfWay (t.dest, now, isBox), plays || isEffect });
    }

    if (drag.source != ModSource::None)
    {
        // A host does not tell the window about its keys, and the mouse may stand still
        drag.toBothParts = juce::ComponentPeer::getCurrentModifiersRealtime().isShiftDown();
        aim();
        if (updateOffers()) repaint();
    }
    if (flash.remaining > 0.0f)
    {
        flash.remaining -= dt;
        repaintFlash();
    }
}

//==============================================================================
void ModulationLayer::connect (ModSource source, ModDest dest)
{
    const auto offer = offerConnection (source, dest, context.getValues());
    if (! offer.changes.empty())
    {
        auto& undo = context.processor.getUndoManager();
        undo.beginNewTransaction();
        context.processor.bringIn (offer.connection.amountParam);
        for (const auto& [param, value] : offer.changes) context.processor.setValue (param, value);
        undo.beginNewTransaction();
    }
    say (describe (offer), 2.5f);
    if (offer.kind == ModOffer::NoPlace) return;
    if (flash.remaining > 0.0f) repaintFlash(); // it goes out where the last connection was
    for (auto* c : context.controls)
        if (c->getParamIndex() == offer.connection.amountParam) flash = { c, kFlashTime };
}

juce::String ModulationLayer::describe (const ModOffer& offer) const
{
    const auto& c = offer.connection;
    if (offer.kind == ModOffer::NoPlace) return "No place left for " + juce::String (nameOf (c.source)) + " in the matrix";
    const auto text = juce::String (nameOf (c.source)) + " > " + juce::String (miguelo::describe (c.dest));
    const auto amount = juce::String (valueToText (paramInfo (c.amountParam), c.amount));
    return text + (offer.kind == ModOffer::Existing ? " is already at " : ", ") + amount;
}

//==============================================================================
void ModulationLayer::sourceDragged (ModSource source, const juce::MouseEvent& e, bool isDown)
{
    const bool isDragging = drag.source != ModSource::None;
    if (isDragging ? e.source.getIndex() != drag.finger : ! isDown || ! e.mods.isLeftButtonDown() || e.getDistanceFromDragStart() < 4) return;

    if (! isDragging)
    {
        const auto title = getLocalArea (e.eventComponent, e.eventComponent->getLocalBounds()).toFloat().getCentre();
        drag = { source, e.source.getIndex(), title, title };
        repaintTargets();
    }
    repaint (getCable().getBounds().expanded (10.0f).getSmallestIntegerContainer());
    drag.to = e.getEventRelativeTo (this).position;
    drag.toBothParts = e.mods.isShiftDown();
    aim();
    repaint (getCable().getBounds().expanded (10.0f).getSmallestIntegerContainer());
    if (isDown) return;

    const auto dest = getChosen();
    const int page = drag.target != nullptr ? drag.target->page : -1;
    drag = {};
    repaint(); // also where something has gone out of view since
    if (page >= 0) fx.showPage (page);
    if (dest != ModDest::None) connect (source, dest);
    else say ({}, 0.0f);
}

/** Finds out what is under the mouse, and says what letting go would do. */
void ModulationLayer::aim()
{
    const auto before = getChosen();
    drag.target = findTarget (drag.to);
    const auto chosen = getChosen();
    if (chosen != before) repaintTargets();
    say (chosen == ModDest::None ? juce::String (nameOf (drag.source)) + " > let go on a lit control" : describe (offerConnection (drag.source, chosen, context.getValues())), 1.0f);
}

ModDest ModulationLayer::getChosen() const
{
    if (drag.target == nullptr) return ModDest::None;
    const auto both = forBothParts (drag.target->dest);
    return drag.toBothParts && both != ModDest::None ? both : drag.target->dest;
}

const ModulationLayer::Target* ModulationLayer::findTarget (juce::Point<float> at) const
{
    const Target* nearest = nullptr;
    float least = 10.0f; // for fingers and small windows
    for (const auto& t : targets)
    {
        if (! isInView (*t.component)) continue;
        const float distance = getLocalArea (t.component, t.component->getLocalBounds()).toFloat().getConstrainedPoint (at).getDistanceFrom (at);
        if (distance < least) { least = distance; nearest = &t; }
    }
    return nearest;
}

/** isShowing() would also ask for a window on the screen. */
bool ModulationLayer::isInView (const juce::Component& c) const
{
    for (auto* p = &c; p != nullptr && p != getParentComponent(); p = p->getParentComponent())
        if (! p->isVisible()) return false;
    return true;
}

//==============================================================================
juce::Path ModulationLayer::getOutline (const Target& t) const
{
    juce::Path p;
    if (auto* control = dynamic_cast<ParamControl*> (t.component)) p = control->getOutline();
    else p.addRoundedRectangle (t.component->getLocalBounds().toFloat(), 7.0f);
    const auto origin = getLocalPoint (t.component, juce::Point<float>());
    p.applyTransform (juce::AffineTransform::translation (origin.x, origin.y));
    return p;
}

juce::Path ModulationLayer::getCable() const
{
    juce::Path p;
    p.startNewSubPath (drag.from);
    const auto middle = (drag.from + drag.to) * 0.5f;
    p.quadraticTo (middle.translated (0.0f, juce::jmin (60.0f, 0.25f * drag.from.getDistanceFrom (drag.to))), drag.to); // it hangs
    return p;
}

void ModulationLayer::repaintTargets()
{
    for (const auto& t : targets)
        if (isInView (*t.component)) repaint (getLocalArea (t.component, t.component->getLocalBounds()).expanded (4));
}

/** Another preset may come in the middle of a drag, with less room in the matrix, or with a box where there was a knob. */
bool ModulationLayer::updateOffers()
{
    const auto values = context.getValues();
    std::vector<int> now;
    for (const auto& t : targets) now.push_back (isInView (*t.component) ? (int) offerConnection (drag.source, t.dest, values).kind : -1);
    return std::exchange (offers, now) != now;
}

void ModulationLayer::repaintFlash()
{
    repaint (getLocalArea (flash.control, flash.control->getLocalBounds()).expanded (4));
}

void ModulationLayer::paint (juce::Graphics& g)
{
    auto light = [&g] (const juce::Path& outline, juce::Colour colour, float strength)
    {
        g.setColour (colour.withAlpha (0.3f * strength));
        g.fillPath (outline);
        g.setColour (colour.withAlpha (0.65f + 0.35f * strength));
        g.strokePath (outline, juce::PathStrokeType (1.5f + strength));
    };
    if (flash.remaining > 0.0f && isInView (*flash.control))
        light (getOutline ({ flash.control, ModDest::None }), colours::cream, 0.5f + 0.5f * std::cos (3.0f * juce::MathConstants<float>::twoPi * flash.remaining / kFlashTime));

    if (drag.source == ModSource::None) return;
    const auto chosen = getChosen();
    const auto values = context.getValues();
    for (const auto& t : targets)
    {
        if (! isInView (*t.component)) continue;
        const bool hasPlace = offerConnection (drag.source, t.dest, values).kind != ModOffer::NoPlace;
        light (getOutline (t), hasPlace ? colours::mod : colours::creamDim, reaches (chosen, t.dest) ? 1.0f : 0.0f);
    }

    const auto cable = getCable();
    auto end = [this] (float radius) { return juce::Rectangle<float> (2.0f * radius, 2.0f * radius).withCentre (drag.to); };
    g.setColour (colours::ink);
    g.strokePath (cable, juce::PathStrokeType (6.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.fillEllipse (end (8.0f));
    g.setColour (colours::mod);
    g.strokePath (cable, juce::PathStrokeType (3.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.fillEllipse (end (6.4f));
    g.setColour (colours::cream);
    g.fillEllipse (end (2.6f));
}

} // namespace miguelo
