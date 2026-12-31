// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt

#include "PluginEditor.h"

namespace miguelo
{
namespace
{
constexpr float kMinZoom = 0.5f, kMaxZoom = 3.0f;

// Layout, in the unscaled 1200 x 800 window
const juce::Rectangle<int> kHeader    { 7, 6, 1186, 50 };
const juce::Rectangle<int> kOscTop    { 7, 62, 392, 145 }, kOscBottom { 7, 212, 392, 145 };
const juce::Rectangle<int> kFilter    { 801, 62, 392, 145 }, kAmpEnv { 801, 212, 392, 145 };
const juce::Rectangle<int> kStage     { 405, 62, 390, 293 };
const juce::Rectangle<int> kModRow    { 7, 362, 1186, 121 };
const juce::Rectangle<int> kFx        { 7, 488, 760, 191 }, kFilterCtrl { 772, 488, 192, 191 }, kMixer { 969, 488, 224, 191 };
const juce::Rectangle<int> kKeys      { 7, 684, 1186, 110 };
const juce::Rectangle<int> kBrowser   { 7, 62, 788, 421 }, kBigStage { 801, 62, 392, 418 };

/** Peel background: a warm gradient, long fibres and the freckles of a perfectly ripe banana. */
juce::Image paintPeel (int width, int height)
{
    juce::Image image (juce::Image::RGB, width, height, false);
    juce::Graphics g (image);
    g.addTransform (juce::AffineTransform::scale ((float) width / (float) MigueloEditor::kBaseWidth));
    const float w = (float) MigueloEditor::kBaseWidth, h = (float) MigueloEditor::kBaseHeight;

    juce::ColourGradient base (colours::bananaLight, 0.0f, 0.0f, colours::bananaShade, w, h, false);
    base.addColour (0.45, colours::banana);
    g.setGradientFill (base);
    g.fillAll();

    Rng rng;
    for (int i = 0; i < 9; ++i)
    {
        const float y = -80.0f + (float) i * 120.0f;
        juce::Path fibre;
        fibre.startNewSubPath (-20.0f, y);
        fibre.cubicTo (w * 0.3f, y + 90.0f + 40.0f * rng.nextBipolar(), w * 0.7f, y - 70.0f + 40.0f * rng.nextBipolar(), w + 20.0f, y + 70.0f);
        g.setColour (i % 2 == 0 ? juce::Colours::white.withAlpha (0.16f) : colours::bananaDeep.withAlpha (0.14f));
        g.strokePath (fibre, juce::PathStrokeType (i % 2 == 0 ? 14.0f : 5.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    for (int i = 0; i < 190; ++i)
    {
        const float x = w * rng.next01(), y = h * rng.next01(), size = 1.2f + 3.6f * rng.next01() * rng.next01();
        g.setColour (juce::Colour (0xff8a5a1c).withAlpha (0.16f + 0.22f * rng.next01()));
        juce::Path freckle;
        freckle.addEllipse (-size, -size * 0.62f, size * 2.0f, size * 1.24f);
        g.fillPath (freckle, juce::AffineTransform::rotation (juce::MathConstants<float>::pi * rng.next01()).translated (x, y));
    }
    return image;
}
} // namespace

//==============================================================================
void ReadOut::show (const juce::String& n, const juce::String& v, juce::Colour c, float seconds)
{
    remaining = seconds;
    setAlpha (1.0f);
    if (name == n && value == v && colour == c) return;
    name = n;
    value = v;
    colour = c;
    repaint();
}

void ReadOut::advance (float dt)
{
    if (remaining <= 0.0f && getAlpha() <= 0.0f) return;
    remaining -= dt;
    setAlpha (juce::jlimit (0.0f, 1.0f, remaining * 5.0f));
}

void ReadOut::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat();
    g.setColour (colours::inkDark.withAlpha (0.92f));
    g.fillRoundedRectangle (r, r.getHeight() * 0.5f);
    auto text = r.reduced (16.0f, 0.0f);
    if (value.isEmpty())
    {
        drawLabel (g, name, text, FontWeight::SemiBold, 16.0f, colour);
        return;
    }
    const float width = juce::GlyphArrangement::getStringWidth (getFont (FontWeight::Bold, 19.0f), value) + 2.0f;
    drawLabel (g, value, text.removeFromRight (juce::jmin (width, 0.75f * text.getWidth())), FontWeight::Bold, 19.0f, colour, juce::Justification::centredRight);
    drawLabel (g, name, text.withTrimmedRight (10.0f), FontWeight::Medium, 15.0f, colours::cream, juce::Justification::centredLeft);
}

//==============================================================================
void AboutBox::paint (juce::Graphics& g)
{
    juce::AttributedString text;
    text.setJustification (juce::Justification::centredTop);
    text.setLineSpacing (3.0f);
    text.append ("A virtual analogue synthesizer with a banana inside.\nHe listens to everything you play. Be nice to him.\n\n", getFont (FontWeight::Medium, 16.0f), colours::cream);
    text.append ("Copyright 2026 Traful. Free software without any warranty: you may share and change it under the GNU AGPL, "
                 "version 3 (gnu.org/licenses). Built with JUCE. VST is a registered trademark of Steinberg Media Technologies GmbH. "
                 "Audio Units is a trademark of Apple Inc. CLAP is an open standard by u-he and Bitwig. "
                 "Fonts: Fredoka and Lilita One, SIL Open Font License.", getFont (FontWeight::Medium, 13.0f), colours::creamDim);

    constexpr float width = 460.0f, heading = 114.0f, marginX = 30.0f, marginY = 24.0f;
    juce::TextLayout layout;
    layout.createLayout (text, width);

    g.fillAll (juce::Colours::black.withAlpha (0.55f));
    const auto box = getLocalBounds().toFloat().withSizeKeepingCentre (width + 2.0f * marginX, heading + layout.getHeight() + 2.0f * marginY);
    drawPanel (g, box);
    auto r = box.reduced (marginX, marginY);
    layout.draw (g, r.withTrimmedTop (heading));
    drawLabel (g, "Miguelo Synth", r.removeFromTop (54.0f), FontWeight::Logo, 46.0f, colours::banana);
    drawLabel (g, "Version " JucePlugin_VersionString, r.removeFromTop (24.0f), FontWeight::SemiBold, 16.0f, colours::cream);
    drawLabel (g, "Created by Traful", r.removeFromTop (22.0f), FontWeight::SemiBold, 16.0f, colours::banana);
}

//==============================================================================
MigueloEditor::MigueloEditor (MigueloProcessor& p)
    : AudioProcessorEditor (p), synth (p), context (p),
      header (context, { [this] (int part) { selectPart (part); },
                         [this] { setBrowserOpen (! browser.isVisible()); },
                         [this] { setBrowserOpen (true); browser.askToSave(); },
                         [this] { showMenu(); },
                         [safe = juce::Component::SafePointer<MigueloEditor> (this)] { if (safe) safe->restoreMidiMap(); }, // from a menu, so perhaps after the window
                         [this] (int direction) { stepPreset (direction); } }),
      oscillators { OscPanel { context, 0 }, OscPanel { context, 1 }, OscPanel { context, 2 }, OscPanel { context, 3 } },
      filters { FilterPanel { context, 0 }, FilterPanel { context, 1 } },
      ampEnvs { AmpEnvPanel { context, 0 }, AmpEnvPanel { context, 1 } },
      modEnvs { ModEnvPanel { context, 0 }, ModEnvPanel { context, 1 } },
      lfos { LfoPanel { context, 0 }, LfoPanel { context, 1 } },
      misc (context), fx (context), filterCtrl (context), mixer (context), performance (context),
      browser (context, [this] { setBrowserOpen (false); }),
      modulation (context, fx, [this] (const juce::String& text, float seconds) { readOut.show (text, {}, colours::mod, seconds); }),
      linkWatcher (p, { kAmpLinkParam }, [this] { showPanels(); })
{
    const float saved = synth.editorScale.load(); // read these before anything here changes the size
    const bool wasRefused = synth.editorScaleRefused.load();

    context.menuParent = &content;
    context.onHover = [this] (const ParamControl& c) { if (! readOut.showsMessage()) touched (c, false); }; // after a menu the mouse is always over something
    context.onTouch = [this] (const ParamControl& c, bool editing) { touched (c, editing); };
    context.onValue = [this] (const juce::String& name, const juce::String& value, bool editing) { if (editing || ! readOut.showsMessage()) readOut.show (name, value, colours::banana, 1.6f); };
    context.onMessage = [this] (const juce::String& text) { readOut.show (text, {}, colours::banana, 2.5f); };

    setLookAndFeel (&lookAndFeel);
    if (juce::JUCEApplicationBase::isStandaloneApp()) juce::LookAndFeel::setDefaultLookAndFeel (&lookAndFeel); // of the app's own windows
    setOpaque (true);
    content.setInterceptsMouseClicks (false, true);
    content.setBounds (0, 0, kBaseWidth, kBaseHeight);
    addAndMakeVisible (content);

    auto place = [this] (juce::Component& c, juce::Rectangle<int> bounds) { c.setBounds (bounds); content.addAndMakeVisible (c); };
    place (header, kHeader);
    for (size_t part = 0; part < kNumParts; ++part)
    {
        place (oscillators[2 * part], kOscTop);
        place (oscillators[2 * part + 1], kOscBottom);
        place (filters[part], kFilter);
        place (ampEnvs[part], kAmpEnv);
    }

    auto row = kModRow;
    place (modEnvs[0], row.removeFromLeft (216));
    place (modEnvs[1], row.withTrimmedLeft (6).removeFromLeft (216));
    place (lfos[0], row.withTrimmedLeft (228).removeFromLeft (216));
    place (lfos[1], row.withTrimmedLeft (450).removeFromLeft (216));
    place (misc, row.withTrimmedLeft (672));

    place (fx, kFx);
    place (filterCtrl, kFilterCtrl);
    place (mixer, kMixer);
    place (performance, kKeys);
    content.addChildComponent (browser);
    browser.setBounds (kBrowser);
    place (stage, kStage);
    place (readOut, {});
    place (modulation, { 0, 0, kBaseWidth, kBaseHeight });
    content.addChildComponent (about);
    about.setBounds (0, 0, kBaseWidth, kBaseHeight);

    selectPart (synth.getValue (globalParam (GloSolo)) >= 1.5f ? 1 : 0); // the part that is soloed

    // In the standalone app the computer's keyboard plays notes; in a host it belongs to the host
    setWantsKeyboardFocus (juce::JUCEApplicationBase::isStandaloneApp());
    addMouseListener (this, true); // mouseDown() hears of every click in the window

    setResizable (true, true);
    shape.setFixedAspectRatio ((double) kBaseWidth / kBaseHeight);
    shape.setSizeLimits (juce::roundToInt (kBaseWidth * kMinZoom), juce::roundToInt (kBaseHeight * kMinZoom),
                         juce::roundToInt (kBaseWidth * kMaxZoom), juce::roundToInt (kBaseHeight * kMaxZoom));
    setConstrainer (&shape);
    setZoom (saved > 0.0f ? juce::jlimit (kMinZoom, largestZoom(), saved) : defaultZoom());
    wish = {}; // nobody has just chosen this size: the host may dictate another one
    if (wasRefused)
    {
        // The host may also remember the size of its window, so it is asked a little later. Until then the refusal stands:
        // some hosts make a window only to see whether there is one
        retry = { getWidth(), getHeight(), 0.5f };
        synth.editorScaleRefused.store (true);
    }

    vblank = { this, [this] (double now)
    {
        // At most about 60 frames per second, whatever the display does. Each screen of a Mac has a clock of its own, so the
        // time can also jump back
        const double dt = std::abs (now - lastFrame);
        if (dt < 1.0 / 77.5) return; // a screen with 75 Hz shows every frame
        lastFrame = now;
        advance ((float) juce::jmin (0.1, dt));
    } };
}

MigueloEditor::~MigueloEditor()
{
    vblank = {};
    synth.getMidiMap().cancelLearning(); // nobody could touch a control any more
    juce::PopupMenu::dismissAllActiveMenus();
    setLookAndFeel (nullptr);
    if (juce::JUCEApplicationBase::isStandaloneApp()) juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
}

//==============================================================================
void MigueloEditor::advance (float dt)
{
    if (getWantsKeyboardFocus())
    {
        // The app's window and its Options button take the focus themselves, and the keys would never get here
        const auto* focused = getCurrentlyFocusedComponent();
        if (focused != nullptr && focused->getTopLevelComponent() == getTopLevelComponent() && ! hasKeyboardFocus (true)) grabKeyboardFocus();
        // An open menu or question gets the key events: let go of the notes, and do not play what is typed there
        if (isCurrentlyBlockedByAnotherModalComponent()) performance.getKeyboard().focusLost (focusChangedDirectly);
    }

    if (retry.after > 0.0f && (retry.after -= dt) <= 0.0f)
    {
        synth.editorScaleRefused.store (false);
        setSize (retry.width, retry.height);
    }
    wish.wait = juce::jmax (0.0f, wish.wait - dt);
    if (wish.tellAfter > 0.0f && (wish.tellAfter -= dt) <= 0.0f) context.onMessage ("That size is not possible right now");

    const auto& locks = synth.getPresets().getLocks();
    for (auto* c : context.controls) c->showLock (locks.isLocked (c->getParamIndex()));

    auto& telemetry = synth.getTelemetry();
    for (int i = 0; i < kNumParams; ++i) values[(size_t) i] = synth.getValue (i);
    stage.advance (analyser.analyse (telemetry, values.data(), synth.getSampleRate(), dt), dt);
    readOut.advance (dt);
    header.advance (telemetry);
    modulation.advance (values, telemetry, dt);
    fx.advance (telemetry);
    performance.advance (telemetry);
    mixer.meter.advance (telemetry.takePeakL(), telemetry.takePeakR(), dt);
}

void MigueloEditor::touched (const ParamControl& c, bool editing)
{
    readOut.show (juce::String (c.getInfo().name), c.getValueText(), colours::banana, editing ? 1.6f : 1.0f);
    if (editing) stage.lookAt (stage.getLocalPoint (&c, c.getLocalBounds().getCentre().toFloat()));
}

void MigueloEditor::selectPart (int part)
{
    selectedPart = part;
    header.setSelectedPart (part);
    setBrowserOpen (false);
}

void MigueloEditor::setBrowserOpen (bool open)
{
    browser.setVisible (open);
    header.setBrowserOpen (open);
    showPanels();

    const auto area = open ? kBigStage : kStage;
    stage.setBounds (area);
    readOut.setBounds (area.reduced (10, 9).removeFromBottom (32));
}

/** The browser goes through what its list shows, as with the arrow keys. */
void MigueloEditor::stepPreset (int direction)
{
    if (browser.isVisible()) browser.step (direction);
    else if (direction > 0)  synth.getPresets().loadNext();
    else                     synth.getPresets().loadPrevious();
}

/** The panels of the selected part, or the browser in place of all the sound sources. */
void MigueloEditor::showPanels()
{
    const bool open = browser.isVisible(), linked = synth.getValue (kAmpLinkParam) >= 0.5f;
    ampEnvs[0].showAsLinked (linked);
    for (int o = 0; o < kNumOscillators; ++o) oscillators[(size_t) o].setVisible (! open && o / 2 == selectedPart);
    for (int p = 0; p < kNumParts; ++p)
    {
        filters[(size_t) p].setVisible (! open && p == selectedPart);
        ampEnvs[(size_t) p].setVisible (! open && p == (linked ? 0 : selectedPart));
        modEnvs[(size_t) p].setVisible (! open);
        lfos[(size_t) p].setVisible (! open);
    }
    misc.setVisible (! open);
}

//==============================================================================
void MigueloEditor::showMenu()
{
    const juce::Component::SafePointer<MigueloEditor> safe (this); // the host may take everything away while the menu is open
    juce::PopupMenu menu;
    menu.addSectionHeader ("Presets");
    menu.addItem ("Save as...", [safe] { if (safe) { safe->setBrowserOpen (true); safe->browser.askToSave(); } });
    menu.addItem ("Copy", [safe] { if (safe) safe->browser.copyCurrent(); });
    menu.addItem ("Paste", [safe] { if (safe) safe->browser.pasteAsCurrent(); });
    menu.addItem ("Import presets or banks...", [safe] { if (safe) { safe->setBrowserOpen (true); safe->browser.chooseWhatToImport (false); } });
    menu.addItem ("Import a whole folder...", [safe] { if (safe) { safe->setBrowserOpen (true); safe->browser.chooseWhatToImport (true); } });
    menu.addItem ("Export this preset...", [safe] { if (safe) safe->browser.exportCurrent(); });
    menu.addSeparator();
    menu.addItem ("Init patch", [safe] { if (safe) safe->synth.getPresets().initPatch(); });
    menu.addItem ("Randomise", [safe] { if (safe) safe->synth.getPresets().randomise (false); });
    menu.addItem ("Randomise absolutely everything", [safe] { if (safe) safe->synth.getPresets().randomise (true); });
    menu.addItem ("Revert to saved", synth.getPresets().isModified(), false, [safe] { if (safe) safe->synth.getPresets().revert(); });
    menu.addItem ("Copy current version to the other of A/B", [safe] { if (safe) safe->synth.getPresets().copyActiveToOther(); });
    menu.addSubMenu ("Locked controls", header.makeLocksMenu(), synth.getPresets().getLocks().count() > 0);
    menu.addSeparator();
    menu.addItem ("Open my presets folder", []
    {
        PresetLibrary::getUserFolder().createDirectory();
        PresetLibrary::getUserFolder().startAsProcess();
    });
    menu.addItem ("Rescan my presets folder", [safe] { if (safe) safe->synth.getPresets().rescanUserFolder(); });

    menu.addSeparator();
    menu.addSectionHeader ("Settings");
    juce::PopupMenu quality, size;
    constexpr int qualityParam = globalParam (GloQuality);
    const auto& names = paramInfo (qualityParam).choices;
    for (size_t i = 0; i < names.size(); ++i)
        quality.addItem (juce::String (names[i]), true, (int) synth.getValue (qualityParam) == (int) i,
                         [safe, i]
                         {
                             if (safe == nullptr) return;
                             safe->synth.getUndoManager().beginNewTransaction();
                             safe->synth.setValue (qualityParam, (float) i);
                         });
    if (! juce::JUCEApplicationBase::isStandaloneApp()) // the app does not export
    {
        quality.addSeparator();
        quality.addItem ("Ultra when exporting", true, synth.isExportUltra(), [safe] { if (safe) safe->synth.setExportUltra (! safe->synth.isExportUltra()); });
    }
    menu.addSubMenu ("Quality (oversampling)", quality);

    for (int percent : { 50, 75, 100, 125, 150, 200, 250 })
        size.addItem (juce::String (percent) + " %", true, juce::roundToInt (100.0f * (float) getWidth() / kBaseWidth) == percent,
                      [safe, percent] { if (safe) safe->setZoom ((float) percent * 0.01f); });
    menu.addSubMenu ("Window size", size);
    menu.addItem ("Restore factory MIDI CC assignments...", [safe] { if (safe) safe->restoreMidiMap(); });

    menu.addSeparator();
    menu.addItem ("About Miguelo Synth", [safe]
    {
        if (safe == nullptr) return;
        safe->about.setVisible (true);
        safe->stage.say ("That's me!");
    });

    menu.setLookAndFeel (&lookAndFeel);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (header.getMenuButton()).withParentComponent (&content));
}

void MigueloEditor::restoreMidiMap()
{
    const auto options = juce::MessageBoxOptions().withTitle ("MIDI controllers")
                                                  .withMessage ("Forget every controller you have assigned, in all projects, and go back to the factory's assignments?")
                                                  .withButton ("Restore", 1)
                                                  .withButton (juce::MessageBoxButtonOptions ("Cancel", 0).withRole (juce::MessageBoxButtonRole::cancel))
                                                  .withAssociatedComponent (this);
    box = juce::AlertWindow::showScopedAsync (options, [this] (int result)
    {
        if (result != 1) return;
        synth.getMidiMap().resetToDefaults();
        context.onMessage ("MIDI assignments restored");
    });
}

void MigueloEditor::setZoom (float zoom)
{
    wish = { juce::roundToInt (kBaseWidth * zoom), juce::roundToInt (kBaseHeight * zoom), 0.8f, 0.0f };
    retry = {};
    synth.editorScale.store (zoom); // resized() does not hear of it if the window has this size and only another wish was refused
    synth.editorScaleRefused.store (false);
    setSize (wish.width, wish.height);
}

/** What fits on the largest screen: a session may come from a computer with a bigger one. */
float MigueloEditor::largestZoom()
{
    const auto& displays = juce::Desktop::getInstance().getDisplays().displays;
    float largest = displays.isEmpty() ? kMaxZoom : kMinZoom;
    for (const auto& d : displays)
        largest = juce::jmax (largest, 0.95f * juce::jmin ((float) d.userBounds.getWidth() / kBaseWidth, (float) d.userBounds.getHeight() / kBaseHeight));
    return largest;
}

float MigueloEditor::defaultZoom() const
{
    // Full size where it fits comfortably, smaller on small laptops
    const auto* display = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay();
    if (display == nullptr) return 1.0f;
    const auto area = display->userBounds.toFloat();
    return juce::jlimit (kMinZoom, 1.0f, 0.88f * juce::jmin (area.getWidth() / kBaseWidth, area.getHeight() / kBaseHeight));
}

//==============================================================================
void MigueloEditor::resized()
{
    const float zoom = juce::jmin ((float) getWidth() / kBaseWidth, (float) getHeight() / kBaseHeight); // some hosts dictate another shape
    content.setTransform (juce::AffineTransform::scale (zoom).translated (0.5f * ((float) getWidth() - zoom * kBaseWidth), 0.5f * ((float) getHeight() - zoom * kBaseHeight)));

    if (retry.after > 0.0f) return; // the host will be asked again

    // A host can insist on another size: Ardour makes no window smaller than it was when it opened. The wish stands. But
    // Ardour also puts the old size back before it makes a window larger, so the user hears of it only if nothing else comes.
    // With a scaled display the size that comes back can be a pixel off
    const bool refused = wish.wait > 0.0f && juce::jmax (std::abs (getWidth() - wish.width), std::abs (getHeight() - wish.height)) > 3;
    synth.editorScaleRefused.store (refused);
    if (! refused) synth.editorScale.store (zoom);
    wish.tellAfter = refused ? 0.3f : 0.0f;
}

void MigueloEditor::paint (juce::Graphics& g)
{
    const float pixels = g.getInternalContext().getPhysicalPixelScaleFactor();
    const int w = juce::roundToInt ((float) getWidth() * pixels), h = juce::roundToInt ((float) getHeight() * pixels);
    if (peel.getWidth() != w || peel.getHeight() != h) peel = paintPeel (w, h);
    g.drawImage (peel, getLocalBounds().toFloat());
}

/** A field that closes when it loses the keyboard also closes with a click where nothing else takes the keyboard. */
void MigueloEditor::mouseDown (const juce::MouseEvent& e)
{
    auto* field = dynamic_cast<juce::TextEditor*> (getCurrentlyFocusedComponent());
    if (field != nullptr && field->onFocusLost && isParentOf (field) && field != e.eventComponent && ! field->isParentOf (e.eventComponent)) field->giveAwayKeyboardFocus();
}

bool MigueloEditor::keyPressed (const juce::KeyPress& key)
{
    if (! getWantsKeyboardFocus()) return false;
   #if JUCE_MAC
    const bool isLetter = key.getTextCharacter() >= ' ' && ! key.getModifiers().isCommandDown(); // macOS beeps at those that nobody takes
   #else
    constexpr bool isLetter = false;
   #endif
    return performance.getKeyboard().keyPressed (key) || isLetter;
}

bool MigueloEditor::keyStateChanged (bool isDown)
{
    if (! getWantsKeyboardFocus()) return false;
    auto& keyboard = performance.getKeyboard();
    if (dynamic_cast<juce::TextEditor*> (getCurrentlyFocusedComponent()) == nullptr) return keyboard.keyStateChanged (isDown);
    keyboard.focusLost (focusChangedDirectly); // somebody is typing: text fields let the key-ups through
    return false;
}

bool MigueloEditor::isInterestedInFileDrag (const juce::StringArray& files)
{
    return std::any_of (files.begin(), files.end(), PresetLibrary::canImport);
}

void MigueloEditor::filesDropped (const juce::StringArray& files, int, int)
{
    juce::StringArray wanted;
    for (const auto& f : files)
        if (PresetLibrary::canImport (f)) wanted.add (f);
    setBrowserOpen (true);
    browser.importFiles (wanted);
}

} // namespace miguelo
