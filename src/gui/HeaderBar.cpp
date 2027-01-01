// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt

#include "HeaderBar.h"

namespace miguelo
{

//==============================================================================
HeaderBar::PartButton::PartButton (int p) : juce::Button (p == 0 ? "Part A" : "Part B"), part (p)
{
    setTooltip (p == 0 ? "Edit part A" : "Edit part B");
    setWantsKeyboardFocus (false);
}

void HeaderBar::PartButton::paintButton (juce::Graphics& g, bool isOver, bool isDown)
{
    const bool on = getToggleState();
    const auto accent = part == 0 ? colours::partA : colours::partB;
    const auto r = getLocalBounds().toFloat().reduced (1.0f);
    g.setColour (on ? accent : (isOver || isDown ? colours::inkLight : colours::ink));
    g.fillRoundedRectangle (r, 9.0f);
    if (on)
    {
        g.setColour (colours::ink);
        g.drawRoundedRectangle (r.reduced (0.5f), 9.0f, 2.0f);
    }
    drawLabel (g, part == 0 ? "A" : "B", r, FontWeight::Logo, 21.0f, on ? colours::ink : accent);
}

HeaderBar::PresetDisplay::PresetDisplay() : juce::Button ("Preset")
{
    setTooltip ("Open the preset browser");
    setWantsKeyboardFocus (false);
}

void HeaderBar::PresetDisplay::set (int i, const juce::String& n, const juce::String& c, bool m)
{
    if (number == i && name == n && category == c && modified == m) return;
    number = i;
    name = n;
    category = c;
    modified = m;
    setTitle ("Preset " + n);
    repaint();
}

void HeaderBar::PresetDisplay::makeRoomForPadlock (bool isThere)
{
    if (std::exchange (hasPadlock, isThere) != isThere) repaint();
}

void HeaderBar::PresetDisplay::paintButton (juce::Graphics& g, bool isOver, bool)
{
    auto r = getLocalBounds().toFloat();
    drawWell (g, r, 9.0f);
    if (isOver || getToggleState())
    {
        g.setColour (colours::banana);
        g.drawRoundedRectangle (r.reduced (1.0f), 8.0f, 1.6f);
    }
    r = r.reduced (12.0f, 0.0f);
    juce::Path arrow;
    arrow.addTriangle (-4.5f, -2.5f, 4.5f, -2.5f, 0.0f, 3.5f);
    g.setColour (colours::banana);
    g.fillPath (arrow, juce::AffineTransform::translation (r.removeFromRight (12.0f).getCentreX(), r.getCentreY()));
    if (category.isNotEmpty() || hasPadlock)
        drawLabel (g, category, r.removeFromRight (62.0f).withTrimmedLeft (hasPadlock ? 28.0f : 0.0f), FontWeight::Medium, 12.5f, colours::creamDim, juce::Justification::centredRight);
    if (number > 0)
    {
        const float width = juce::GlyphArrangement::getStringWidth (getFont (FontWeight::Medium, 12.5f), juce::String (number));
        drawLabel (g, juce::String (number), r.removeFromLeft (width + 7.0f).withTrimmedRight (7.0f), FontWeight::Medium, 12.5f, colours::creamDim, juce::Justification::centredLeft);
    }
    drawLabel (g, modified ? name + " *" : name, r, FontWeight::Bold, 18.0f, colours::cream, juce::Justification::centredLeft);
}

void HeaderBar::PadlockButton::paintButton (juce::Graphics& g, bool isOver, bool isDown)
{
    if (isOver || isDown)
    {
        g.setColour (colours::inkLight);
        g.fillRoundedRectangle (getLocalBounds().toFloat(), 6.0f);
    }
    drawPadlock (g, getLocalBounds().toFloat().withSizeKeepingCentre (11.0f, 13.5f), colours::banana);
}

//==============================================================================
HeaderBar::HeaderBar (GuiContext& c, HeaderActions a)
    : context (c), actions (std::move (a)), polyphony (c, globalParam (GloPolyphony))
{
    auto& presets = c.processor.getPresets();
    auto place = [this] (juce::Component& comp, int x, int y, int w, int h) { comp.setBounds (x, y, w, h); addAndMakeVisible (comp); };

    place (partA, 206, 8, 40, 32);
    place (partB, 250, 8, 40, 32);
    place (solo, 295, 13, 42, 22);
    place (previous, 352, 11, 24, 26);
    place (display, 380, 8, 300, 32);
    place (padlock, 594, 11, 26, 26);
    place (next, 684, 11, 24, 26);
    place (save, 713, 11, 44, 26);
    place (compare, 772, 13, 38, 22);
    place (undo, 814, 13, 42, 22);
    place (redo, 860, 13, 42, 22);
    place (learn, 918, 13, 76, 22);
    place (polyphony, 1006, 13, 62, 22);
    place (menu, 1136, 11, 46, 26);

    partA.onClick = [this] { actions.selectPart (0); };
    partB.onClick = [this] { actions.selectPart (1); };
    solo.onClick = [this]
    {
        const bool isSoloed = context.processor.getValue (globalParam (GloSolo)) >= 0.5f;
        context.processor.getUndoManager().beginNewTransaction();
        context.processor.setValue (globalParam (GloSolo), isSoloed ? 0.0f : (float) (selectedPart + 1));
    };
    previous.onClick = [this] { actions.stepPreset (-1); };
    next.onClick = [this] { actions.stepPreset (1); };
    display.onClick = [this] { actions.toggleBrowser(); };
    padlock.onClick = [this] { makeLocksMenu().showMenuAsync (juce::PopupMenu::Options().withTargetComponent (padlock).withParentComponent (context.menuParent)); };
    save.onClick = [this] { actions.savePreset(); };
    compare.onClick = [&presets] { presets.toggleAB(); };
    undo.onClick = [&c] { c.processor.getUndoManager().undo(); };
    redo.onClick = [&c] { c.processor.getUndoManager().redo(); };
    learn.onClick = [&c]
    {
        auto& midi = c.processor.getMidiMap();
        if (midi.isLearning()) { midi.cancelLearning(); return; }
        midi.startLearning();
        c.onMessage ("Click a control here, then move one on your controller");
    };
    learn.onRightClick = [this]
    {
        juce::PopupMenu options;
        options.addItem ("Restore factory MIDI CC assignments...", [restore = actions.restoreMidiMap] { restore(); });
        options.setLookAndFeel (&getLookAndFeel());
        options.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (learn).withParentComponent (context.menuParent));
    };
    menu.onClick = [this] { actions.showMenu(); };
    polyphony.setCaption ("Poly");
    polyphony.setCaptionOnLeft (true, 30);

    presets.addChangeListener (this);
    refreshPreset();
}

HeaderBar::~HeaderBar()
{
    context.processor.getPresets().removeChangeListener (this);
}

void HeaderBar::refreshPreset()
{
    const auto& presets = context.processor.getPresets();
    const auto current = presets.getCurrent();
    display.set (current.number, current.name, current.category, presets.isModified());
    compare.setToggleState (presets.isShowingB(), juce::dontSendNotification);
    compare.setButtonText (presets.isShowingB() ? "B/A" : "A/B");
}

void HeaderBar::setSelectedPart (int part)
{
    selectedPart = part;
    partA.setToggleState (part == 0, juce::dontSendNotification);
    partB.setToggleState (part == 1, juce::dontSendNotification);
    // The solo follows the part, but the host hears of nothing when nothing changes
    const int now = (int) context.processor.getValue (globalParam (GloSolo));
    if (now == 0 || now == part + 1) return;
    context.processor.getUndoManager().beginNewTransaction();
    context.processor.setValue (globalParam (GloSolo), (float) (part + 1));
}

juce::PopupMenu HeaderBar::makeLocksMenu()
{
    auto& processor = context.processor;
    const auto& locks = processor.getPresets().getLocks();
    const auto isLocked = [&locks] (int i) { return locks.isLocked (i); };
    // A time that follows the tempo has three of them, but shows only one. The amp envelopes stand for their Link as well
    const auto isShown = [&] (int i)
    {
        if (i == kAmpLinkParam)
            for (int amp = ampEnvParam (0, 0); amp < ampEnvParam (kNumParts, 0); ++amp)
                if (isLocked (amp)) return false;
        return std::none_of (std::begin (kSyncedTimes), std::end (kSyncedTimes), [&] (const SyncedTime& t)
        {
            return i == (processor.getValue (t.sync) >= 0.5f ? t.free : t.synced) || (i == t.sync && isLocked (t.free));
        });
    };

    juce::PopupMenu list;
    list.addSectionHeader ("Locked. Choose one to unlock it");
    auto add = [&list, safe = juce::Component::SafePointer<HeaderBar> (this)] (const std::string& name, const std::vector<int>& params)
    {
        list.addItem (juce::String (name), true, true, [safe, params] { if (safe) safe->context.processor.getPresets().setLocked (params, false); });
    };
    std::vector<int> all;
    for (const auto& section : paramSections())
    {
        all.insert (all.end(), section.params.begin(), section.params.end());
        if (section.params.size() > 1 && std::all_of (section.params.begin(), section.params.end(), isLocked)) { add (section.name, section.params); continue; }
        for (const int i : section.params)
            if (isLocked (i) && isShown (i)) add (paramInfo (i).name, { i });
    }
    list.addSeparator();
    list.addItem ("Unlock everything", [safe = juce::Component::SafePointer<HeaderBar> (this), all] { if (safe) safe->context.processor.getPresets().setLocked (all, false); });
    list.setLookAndFeel (&getLookAndFeel());
    return list;
}

void HeaderBar::setBrowserOpen (bool open) { display.setToggleState (open, juce::dontSendNotification); }

void HeaderBar::advance (const Telemetry& t)
{
    constexpr auto relaxed = std::memory_order_relaxed;
    solo.setToggleState (context.processor.getValue (globalParam (GloSolo)) >= 0.5f, juce::dontSendNotification);
    learn.setToggleState (context.processor.getMidiMap().isLearning(), juce::dontSendNotification);
    const bool isAnyLocked = context.processor.getPresets().getLocks().count() > 0;
    padlock.setVisible (isAnyLocked);
    display.makeRoomForPadlock (isAnyLocked);
    undo.setEnabled (context.processor.getUndoManager().canUndo());
    redo.setEnabled (context.processor.getUndoManager().canRedo());

    const int active = t.activeUnisonVoices.load (relaxed), max = t.maxUnisonVoices.load (relaxed), cpu = juce::roundToInt (100.0f * t.cpuLoad.load (relaxed));
    if (active != activeVoices || max != maxVoices || cpu != cpuPercent)
    {
        activeVoices = active;
        maxVoices = max;
        cpuPercent = cpu;
        repaint (1070, 0, 66, getHeight());
    }
}

void HeaderBar::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat();
    drawPanel (g, r.withTrimmedLeft (196.0f).withTrimmedBottom (1.0f));

    // Logo, ink with a light rim so that it reads as a sticker on the peel
    juce::GlyphArrangement glyphs;
    glyphs.addLineOfText (getFont (FontWeight::Logo, 31.0f), "Miguelo", 2.0f, 34.0f);
    juce::Path logo;
    glyphs.createPath (logo);
    g.setColour (colours::cream);
    g.strokePath (logo, juce::PathStrokeType (6.0f, juce::PathStrokeType::curved));
    g.setColour (colours::ink);
    g.fillPath (logo);
    const auto logoRight = logo.getBounds().getRight();
    const auto tag = juce::Rectangle<float> (logoRight + 6.0f, 14.0f, 54.0f, 21.0f);
    g.setColour (colours::ink);
    g.fillRoundedRectangle (tag, 10.5f);
    drawLabel (g, "SYNTH", tag, FontWeight::Logo, 15.0f, colours::banana);

    drawLabel (g, "Voices", { 1072.0f, 9.0f, 60.0f, 14.0f }, FontWeight::Medium, 11.0f, colours::creamDim);
    drawLabel (g, juce::String (juce::jmax (0, activeVoices)) + "/" + juce::String (juce::jmax (0, maxVoices)), { 1072.0f, 23.0f, 60.0f, 15.0f },
               FontWeight::SemiBold, 13.5f, activeVoices > 0 ? colours::banana : colours::cream);
}

} // namespace miguelo
