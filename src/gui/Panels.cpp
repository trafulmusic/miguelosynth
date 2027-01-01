// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt

#include "Panels.h"

#include "engine/Oscillator.h"

namespace miguelo
{
namespace
{
constexpr juce::Point<float> kTitlePlace { 9.0f, 8.0f };

juce::Colour partColour (int part) { return part == 0 ? colours::partA : colours::partB; }
juce::String partName (int part)   { return part == 0 ? "A" : "B"; }
} // namespace

//==============================================================================
SourceHandle::SourceHandle (GuiContext& c, ModSource s, juce::Colour a) : context (c), source (s), colour (a)
{
    setMouseCursor (juce::MouseCursor::DraggingHandCursor);
    setRepaintsOnMouseActivity (true);
    setTooltip ("Drag it onto a knob to modulate that. With Shift, in both parts");
    setAccessible (false); // the menus of the controls do the same
}

void SourceHandle::setText (const juce::String& t, juce::Point<float> topLeft)
{
    text = t;
    setBounds (getTitlePill (text, topLeft).getSmallestIntegerContainer());
}

void SourceHandle::paint (juce::Graphics& g)
{
    if (isMouseOverOrDragging()) drawTitlePill (g, text, {}, colour.brighter (0.5f));
}

//==============================================================================
Panel::Panel (GuiContext& c, const juce::String& t, juce::Colour a) : context (c), accent (a), title (t) {}

void Panel::own (std::unique_ptr<juce::Component> c, juce::Rectangle<int> bounds)
{
    c->setBounds (bounds);
    addAndMakeVisible (*c);
    children.push_back (std::move (c));
}

void Panel::paint (juce::Graphics& g)
{
    drawPanel (g, getLocalBounds().toFloat().withTrimmedBottom (3.0f));
    if (title.isNotEmpty()) drawTitlePill (g, title, kTitlePlace, accent);
}

void Panel::setTitle (const juce::String& text)
{
    if (std::exchange (title, text) == text) return;
    if (handle != nullptr) handle->setText (text, kTitlePlace);
    repaint();
}

void Panel::makeSource (ModSource source)
{
    handle = std::make_unique<SourceHandle> (context, source, accent);
    handle->setText (title, kTitlePlace);
    addAndMakeVisible (*handle);
}

void Panel::addCopyPaste (const juce::String& kind, int firstParam, int numParams, juce::Point<int> topRight, juce::String name, int oneMore)
{
    std::vector<int> params;
    for (int i = 0; i < numParams; ++i) params.push_back (firstParam + i);
    if (oneMore >= 0) params.push_back (oneMore);
    if (name.isEmpty()) name = title.isNotEmpty() ? title : kind;
    auto copy = std::make_unique<TinyButton> ("C", "Copy the settings of " + name);
    auto paste = std::make_unique<TinyButton> ("P", "Paste into " + name + " what was copied from another module of the same kind");
    copy->onClick = [this, kind, name, params]
    {
        auto& clipboard = context.processor.getBlockClipboard();
        clipboard.kind = kind;
        clipboard.values.clear();
        for (const int i : params) clipboard.values.push_back (context.processor.getValue (i));
        if (context.onMessage) context.onMessage (name + " copied");
    };
    paste->onClick = [this, kind, name, params]
    {
        const auto& clipboard = context.processor.getBlockClipboard();
        if (clipboard.kind != kind || clipboard.values.size() != params.size())
        {
            if (context.onMessage) context.onMessage ("Nothing to paste here");
            return;
        }
        context.processor.getUndoManager().beginNewTransaction ("Paste " + name);
        for (size_t i = 0; i < params.size(); ++i) context.processor.setValue (params[i], clipboard.values[i]);
        if (context.onMessage) context.onMessage ("Pasted into " + name);
    };
    own (std::move (copy), { topRight.x - 37, topRight.y, 17, 16 });
    own (std::move (paste), { topRight.x - 18, topRight.y, 17, 16 });
}

//==============================================================================
OscPanel::OscPanel (GuiContext& c, int osc)
    : Panel (c, "OSC " + partName (osc / 2) + juce::String (osc % 2 + 1), partColour (osc / 2)),
      width (add<Knob> ({ 338, 83, 48, 54 }, oscWidthParam (osc), accent)),
      watcher (c.processor, { oscParam (osc, OscWave) }, [this, osc] { dimWidth (osc); })
{
    auto id = [osc] (int p) { return oscParam (osc, p); };
    width.setTooltip ("Pulse width. Only the pulse waves have one");
    dimWidth (osc);

    add<WaveSelector> ({ 10, 33, 112, 76 }, id (OscWave), accent);
    auto& voices = add<ValueBox> ({ 10, 113, 112, 20 }, id (OscVoices), accent);
    voices.setCaptionOnLeft (true, 44);

    struct Pitch { int param; const char* text; };
    int y = 33;
    for (const auto& p : { Pitch { OscOctave, "Oct" }, Pitch { OscNote, "Note" }, Pitch { OscFine, "Fine" } })
    {
        auto& box = add<ValueBox> ({ 132, y, 88, 24 }, id (p.param), accent);
        box.setCaption (p.text);
        box.setCaptionOnLeft (true, 28);
        y += 28;
    }
    add<Switch> ({ 131, 116, 50, 17 }, id (OscRetrig), accent);
    add<Switch> ({ 185, 116, 38, 17 }, id (OscInvert), accent);

    const int knobs[2][3] { { OscVolume, OscDetune, OscStereo }, { OscPan, OscPhase, -1 } };
    for (int row = 0; row < 2; ++row)
        for (int col = 0; col < 3; ++col)
            if (knobs[row][col] >= 0)
                add<Knob> ({ 230 + col * 54, 26 + row * 57, 48, 54 }, id (knobs[row][col]), accent);

    addCopyPaste ("osc", oscParam (osc, 0), kOscStride, { 386, 8 }, {}, oscWidthParam (osc));
}

/** Not disabled: it can also be set before the wave. */
void OscPanel::dimWidth (int osc)
{
    const auto wave = (Wave) (int) context.processor.getValue (oscParam (osc, OscWave));
    width.setAlpha (UnisonOscillator::lowPart (wave, 0.0f) > 0.0f ? 1.0f : 0.4f);
}

//==============================================================================
FilterPanel::FilterPanel (GuiContext& c, int part) : Panel (c, "FILTER " + partName (part), partColour (part))
{
    auto id = [part] (int p) { return filterParam (part, p); };

    own (std::make_unique<FilterGraph> (c, part, accent), { 10, 33, 150, 74 });
    add<Segments> ({ 10, 112, 150, 21 }, id (FltType), juce::StringArray { "Byp", "LP", "BP", "HP" }, accent);
    add<Segments> ({ 256, 7, 84, 19 }, id (FltInput), juce::StringArray { "-", "A", "B", "AB" }, accent)
        .setTooltip ("Which oscillators feed this filter: none, part A, part B or both");
    add<Segments> ({ 172, 112, 72, 21 }, id (FltSlope), juce::StringArray { "12", "24" }, accent).setTooltip ("Slope in dB per octave");

    add<Knob> ({ 170, 26, 76, 84 }, id (FltCutoff), accent);
    add<Knob> ({ 256, 44, 56, 70 }, id (FltReso), accent);
    add<Knob> ({ 322, 44, 56, 70 }, id (FltDrive), accent);
    addCopyPaste ("filter", filterParam (part, 0), kFltStride, { 386, 8 });
}

//==============================================================================
AmpEnvPanel::AmpEnvPanel (GuiContext& c, int p) : Panel (c, "AMP ENV " + partName (p), partColour (p)), part (p)
{
    makeSource (part == 0 ? ModSource::AmpEnvA : ModSource::AmpEnvB);
    // At the same place for both parts, so that it stays under the mouse when the other panel takes over
    add<Switch> ({ 110, 9, 50, 16 }, kAmpLinkParam, accent).setTooltip ("One envelope for both parts: that of part A");
    own (std::make_unique<EnvelopeGraph> (c, ampEnvParam (part, AmpAttack), accent), { 10, 33, 214, 100 });
    for (int i = 0; i < 4; ++i) add<Fader> ({ 234 + i * 38, 30, 34, 105 }, ampEnvParam (part, i), accent);
    addCopyPaste ("env", ampEnvParam (part, 0), kAmpStride, { 386, 8 });
}

void AmpEnvPanel::showAsLinked (bool linked) { setTitle ("AMP ENV " + (linked ? "A+B" : partName (part))); }

//==============================================================================
ModEnvPanel::ModEnvPanel (GuiContext& c, int env) : Panel (c, "MOD ENV " + juce::String (env + 1), colours::mod)
{
    auto id = [env] (int p) { return modEnvParam (env, p); };
    makeSource (env == 0 ? ModSource::ModEnv1 : ModSource::ModEnv2);
    for (int i = 0; i < 4; ++i) add<Fader> ({ 9 + i * 21, 28, 20, 83 }, id (MenvAttack + i), accent);
    for (int d = 0; d < 2; ++d)
    {
        add<ValueBox> ({ 97, 27 + d * 42, 74, 36 }, id (MenvDest1 + 2 * d), accent);
        auto& amount = add<Knob> ({ 173, 30 + d * 42, 36, 48 }, id (MenvAmount1 + 2 * d), accent);
        amount.setCaption ({});
    }
    addCopyPaste ("menv", modEnvParam (env, 0), kMenvStride, { 206, 7 });
}

//==============================================================================
LfoPanel::LfoPanel (GuiContext& c, int lfo)
    : Panel (c, "LFO " + juce::String (lfo + 1), colours::mod),
      rate (add<Knob> ({ 7, 59, 34, 49 }, lfoParam (lfo, LfoRate), accent)),
      division (add<ValueBox> ({ 6, 62, 36, 32 }, lfoParam (lfo, LfoDivision), accent)),
      watcher (c.processor, { lfoParam (lfo, LfoSync) }, [this, lfo]
      {
          const bool synced = context.processor.getValue (lfoParam (lfo, LfoSync)) >= 0.5f;
          rate.setVisible (! synced);
          division.setVisible (synced);
      })
{
    auto id = [lfo] (int p) { return lfoParam (lfo, p); };
    makeSource (lfo == 0 ? ModSource::Lfo1 : ModSource::Lfo2);
    add<Segments> ({ 60, 7, 76, 18 }, id (LfoTrig), juce::StringArray { "Poly", "Mono", "Free" }, accent)
        .setTooltip ("Poly: every note has its own LFO. Mono: shared, restarted by each note. Free: shared, never restarted");
    add<LfoWaveSelector> ({ 8, 31, 84, 23 }, id (LfoWaveform), accent);
    add<Knob> ({ 40, 59, 34, 49 }, id (LfoGain), accent);
    add<Knob> ({ 73, 59, 34, 49 }, id (LfoOffset), accent);
    add<Switch> ({ 140, 8, 50, 16 }, id (LfoSync), accent);
    for (int d = 0; d < 2; ++d)
    {
        add<ValueBox> ({ 111, 27 + d * 42, 62, 36 }, id (LfoDest1 + 2 * d), accent);
        add<Knob> ({ 174, 30 + d * 42, 36, 48 }, id (LfoAmount1 + 2 * d), accent).setCaption ({});
    }
    division.setVisible (context.processor.getValue (id (LfoSync)) >= 0.5f);
    rate.setVisible (! division.isVisible());
}

//==============================================================================
MiscPanel::MiscPanel (GuiContext& c) : Panel (c, "MOD MATRIX", colours::mod)
{
    for (int m = 0; m < kNumMiscSlots; ++m)
    {
        const int y = 27 + m * 21;
        auto small = [&] (juce::Rectangle<int> r, int p) { add<ValueBox> (r, miscParam (m, p), accent).setCaption ({}); };
        auto knob = [&] (int x, int p) { add<Knob> ({ x, y - 2, 23, 23 }, miscParam (m, p), accent).setCaption ({}); };
        small ({ 8, y, 78, 19 }, MiscSource);
        small ({ 94, y, 72, 19 }, MiscDest1);
        knob (167, MiscAmount1);
        small ({ 194, y, 72, 19 }, MiscDest2);
        knob (267, MiscAmount2);
    }
}

void MiscPanel::paint (juce::Graphics& g)
{
    Panel::paint (g);
    drawLabel (g, "source  >  destination  +  amount", { 112.0f, 9.0f, 176.0f, 16.0f }, FontWeight::Medium, 11.0f, colours::creamDim, juce::Justification::centredRight);
}

//==============================================================================
FilterCtrlPanel::FilterCtrlPanel (GuiContext& c) : Panel (c, "FILTER CTRL", colours::cream)
{
    add<Knob> ({ 10, 30, 96, 104 }, filterCtrlParam (FcCutoff), accent);
    add<Knob> ({ 116, 26, 62, 74 }, filterCtrlParam (FcReso), accent);
    add<Knob> ({ 116, 104, 62, 74 }, filterCtrlParam (FcKeytrack), accent);
    add<Switch> ({ 12, 146, 92, 26 }, filterCtrlParam (FcWarm), colours::partB, true).setTooltip ("All stages of both filters saturate, not only the first and the last: rounder and warmer");
}

MixerPanel::MixerPanel (GuiContext& c) : Panel (c, "MIXER", colours::cream)
{
    add<Knob> ({ 10, 30, 56, 70 }, mixerParam (MixPartA), colours::partA);
    add<Knob> ({ 10, 106, 56, 70 }, mixerParam (MixPartB), colours::partB);
    add<Knob> ({ 70, 44, 92, 108 }, mixerParam (MixMain), accent);
    meter.setBounds (170, 12, 26, 162);
    addAndMakeVisible (meter);
}

//==============================================================================
Wheel::Wheel (const juce::String& n, bool springsBack, std::function<void (float)> onMove) : name (n), spring (springsBack), moved (std::move (onMove)) {}

void Wheel::setPosition (float p)
{
    if (dragging || std::abs (p - position) < 0.001f) return;
    position = p;
    repaint();
}

void Wheel::moveTo (float p)
{
    position = juce::jlimit (spring ? -1.0f : 0.0f, 1.0f, p);
    moved (position);
    repaint();
}

void Wheel::mouseDown (const juce::MouseEvent&) { dragging = true; dragStart = position; }

void Wheel::mouseDrag (const juce::MouseEvent& e)
{
    const float travel = (float) getHeight() * (spring ? 0.40f : 0.75f);
    moveTo (dragStart - (float) e.getDistanceFromDragStartY() / travel);
}

void Wheel::mouseUp (const juce::MouseEvent&)
{
    dragging = false;
    if (spring) moveTo (0.0f);
}

void Wheel::paint (juce::Graphics& g)
{
    auto area = getLocalBounds().toFloat();
    drawLabel (g, name, area.removeFromBottom (14.0f), FontWeight::Medium, 11.0f, colours::cream);
    drawWell (g, area, 9.0f);

    // The visible part of a peel-coloured cylinder, with ridges that move with it
    const auto wheel = area.reduced (4.0f, 4.0f);
    const juce::Graphics::ScopedSaveState save (g);
    juce::Path clip;
    clip.addRoundedRectangle (wheel, 6.0f);
    g.reduceClipRegion (clip);
    juce::ColourGradient body (colours::bananaDeep.darker (0.5f), 0.0f, wheel.getY(), colours::bananaDeep.darker (0.7f), 0.0f, wheel.getBottom(), false);
    body.addColour (0.42, colours::banana);
    body.addColour (0.55, colours::bananaShade);
    g.setGradientFill (body);
    g.fillRect (wheel);

    const float turn = (spring ? position : position * 2.0f - 1.0f) * 0.85f;
    auto yOf = [&] (float a) { return wheel.getCentreY() - std::sin (a) * wheel.getHeight() * 0.5f; };
    g.setColour (colours::ink.withAlpha (0.28f));
    for (int i = -14; i <= 14; ++i)
        if (const float a = turn + (float) i * 0.16f; i != 0 && std::abs (a) < 1.45f)
            g.fillRect (wheel.withY (yOf (a)).withHeight (1.3f));
    const auto mark = wheel.withY (yOf (turn) - 3.5f).withHeight (7.0f).reduced (3.0f, 0.0f);
    g.setColour (colours::ink);
    g.fillRoundedRectangle (mark, 3.0f);
    g.setColour (colours::cream);
    g.fillRoundedRectangle (mark.reduced (3.0f, 2.2f), 1.3f);
}

//==============================================================================
Keyboard::Keyboard (juce::MidiKeyboardState& s) : juce::MidiKeyboardComponent (s, horizontalKeyboard)
{
    setAvailableRange (36, 96);
    setScrollButtonsVisible (false);
    setWantsKeyboardFocus (false);
    setBlackNoteLengthProportion (0.62f);
    setMidiChannel (1);
    setVelocity (0.85f, true);
    setColour (shadowColourId, juce::Colours::transparentBlack);
    setTitle ("Keyboard");
}

void Keyboard::setSoundingKeys (uint64_t low, uint64_t high)
{
    const std::array<uint64_t, 2> now { low, high };
    if (std::exchange (sounding, now) != now) repaint();
}

void Keyboard::drawWhiteNote (int note, juce::Graphics& g, juce::Rectangle<float> r, bool isDown, bool isOver, juce::Colour, juce::Colour)
{
    const bool lit = isDown || sounds (note);
    juce::Path key;
    key.addRoundedRectangle (r.getX() + 0.8f, r.getY() - 6.0f, r.getWidth() - 1.6f, r.getHeight() + 5.0f, 5.0f);
    g.setGradientFill (lit ? juce::ColourGradient (colours::bananaShade, 0.0f, r.getY(), colours::banana, 0.0f, r.getBottom(), false)
                           : juce::ColourGradient (juce::Colour (0xfff1e6bd), 0.0f, r.getY(), isOver ? juce::Colours::white : juce::Colour (0xfffffaea), 0.0f, r.getBottom(), false));
    g.fillPath (key);
    if (! lit)
    {
        g.setColour (juce::Colour (0xffd8c88f));
        g.fillRoundedRectangle (r.getX() + 3.0f, r.getBottom() - 4.0f, r.getWidth() - 6.0f, 1.6f, 0.8f);
    }
    if (note % 12 == 0)
        drawLabel (g, "C" + juce::String (note / 12 - 2), r.removeFromBottom (20.0f), FontWeight::SemiBold, 11.0f, colours::ink.withAlpha (0.55f));
}

void Keyboard::drawBlackNote (int note, juce::Graphics& g, juce::Rectangle<float> r, bool isDown, bool isOver, juce::Colour)
{
    const bool lit = isDown || sounds (note);
    juce::Path key;
    key.addRoundedRectangle (r.getX(), r.getY() - 5.0f, r.getWidth(), r.getHeight() + 5.0f, 4.0f);
    g.setColour (lit ? colours::bananaDeep : colours::ink);
    g.fillPath (key);
    g.setColour (lit ? colours::banana : (isOver ? colours::inkLine : colours::inkLight));
    g.fillRoundedRectangle (r.reduced (2.6f, 0.0f).withTrimmedBottom (lit ? 4.0f : 7.0f), 3.0f);
}

//==============================================================================
PerformancePanel::PerformancePanel (GuiContext& c)
    : Panel (c, {}, colours::banana),
      pitch ("Pitch", true, [&c] (float v) { c.processor.setPitchBendFromGui (v); }),
      mod ("Mod", false, [&c] (float v) { c.processor.setModWheelFromGui (v); }),
      keyboard (c.processor.getKeyboardState())
{
    pitch.setBounds (9, 9, 30, 90);
    mod.setBounds (43, 9, 30, 90);
    keyboard.setBounds (258, 9, 914, 87);
    keyboard.setKeyWidth (914.0f / 36.0f);
    for (auto* w : std::initializer_list<juce::Component*> { &pitch, &mod, &keyboard }) addAndMakeVisible (w);

    add<Knob> ({ 80, 8, 48, 62 }, globalParam (GloPortaTime), accent).setCaption ("Porta");
    add<Segments> ({ 79, 76, 80, 19 }, globalParam (GloPortaMode), juce::StringArray { "Normal", "Slide" }, accent)
        .setTooltip ("Normal: glide only between overlapping notes. Slide: always glide");
    add<Knob> ({ 132, 8, 48, 62 }, globalParam (GloTune), accent);
    auto& bend = add<ValueBox> ({ 186, 10, 64, 32 }, globalParam (GloBendRange), accent);
    bend.setCaption ("Bend");
    add<Switch> ({ 186, 52, 64, 40 }, globalParam (GloMonoLegato), accent, true).setCaption ("Mono");
}

void PerformancePanel::advance (const Telemetry& t)
{
    constexpr auto relaxed = std::memory_order_relaxed;
    pitch.setPosition (t.pitchBend.load (relaxed));
    mod.setPosition (t.modWheel.load (relaxed));
    keyboard.setSoundingKeys (t.soundingKeys[0].load (relaxed), t.soundingKeys[1].load (relaxed));
}

} // namespace miguelo
