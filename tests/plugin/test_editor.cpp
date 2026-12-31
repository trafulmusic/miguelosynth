// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt
// The window: nothing missing, nothing blank, the mouse does what the manual says, no crash when it comes and goes.
#include "gui/PluginEditor.h"
#include "support/MiniTest.h"

#include <set>

#if JUCE_LINUX || JUCE_BSD
namespace juce::detail { bool dispatchNextMessageOnSystemQueue (bool returnIfNoPendingMessages); }
#endif

using namespace miguelo;

namespace
{
template <typename T, typename Fn>
void forEach (juce::Component& c, Fn&& fn)
{
    if (auto* t = dynamic_cast<T*> (&c)) fn (*t);
    for (auto* child : c.getChildren()) forEach<T> (*child, fn);
}

/** The window of a synth, closed the way hosts do it. */
struct Window
{
    explicit Window (MigueloProcessor& p) : synth (p), editor (dynamic_cast<MigueloEditor*> (p.createEditorAndMakeActive())) {}
    ~Window() { synth.editorBeingDeleted (editor.get()); }
    MigueloEditor* operator->() const { return editor.get(); }
    MigueloEditor& operator*() const  { return *editor; }

    MigueloProcessor& synth;
    const std::unique_ptr<MigueloEditor> editor;
};

ParamControl& control (MigueloEditor& editor, int param)
{
    ParamControl* found = nullptr;
    forEach<ParamControl> (editor, [&] (ParamControl& c) { if (c.getParamIndex() == param) found = &c; });
    return *found;
}

/** What the mouse tells a component; x and y are shares of its width and height. */
juce::MouseEvent mouse (juce::Component& c, int modifiers = juce::ModifierKeys::leftButtonModifier, float x = 0.5f, float y = 0.5f, int clicks = 1)
{
    const juce::Point<float> at (x * (float) c.getWidth(), y * (float) c.getHeight());
    const auto now = juce::Time::getCurrentTime();
    return { juce::Desktop::getInstance().getMainMouseSource(), at, modifiers, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &c, &c, now, at, now, clicks, false };
}

/** Carries out an entry of a menu. False if there is no such entry, or if it is greyed out. */
bool choose (const juce::PopupMenu& menu, const juce::String& text)
{
    for (juce::PopupMenu::MenuItemIterator it (menu); it.next();)
        if (const auto& item = it.getItem(); item.text == text && item.isEnabled && item.action != nullptr) { item.action(); return true; }
    return false;
}

bool isTicked (const juce::PopupMenu& menu, const juce::String& text)
{
    for (juce::PopupMenu::MenuItemIterator it (menu); it.next();)
        if (it.getItem().text == text) return it.getItem().isTicked;
    return false;
}

/** Empty if there is no such entry. */
juce::PopupMenu subMenu (const juce::PopupMenu& menu, const juce::String& text)
{
    for (juce::PopupMenu::MenuItemIterator it (menu); it.next();)
        if (it.getItem().text == text && it.getItem().subMenu != nullptr) return *it.getItem().subMenu;
    return {};
}

ParamValues allValues (MigueloProcessor& synth)
{
    ParamValues values;
    for (int i = 0; i < kNumParams; ++i) values[(size_t) i] = synth.getValue (i);
    return values;
}

/** Drags the title of a module: that of the panel which this control is in. */
class TitleDrag
{
public:
    TitleDrag (MigueloEditor& editor, int param)
    {
        for (auto* child : control (editor, param).getParentComponent()->getChildren())
            if (auto* h = dynamic_cast<SourceHandle*> (child)) handle = h;
        at = start = handle->getLocalBounds().toFloat().getCentre();
    }
    void to (juce::Component& c, int keys = 0)
    {
        at = handle->getLocalPoint (&c, c.getLocalBounds().toFloat().getCentre());
        handle->mouseDrag (event (juce::ModifierKeys::leftButtonModifier | keys));
    }
    void letGo (int keys = 0) { handle->mouseUp (event (keys)); }

private:
    juce::MouseEvent event (int modifiers) const
    {
        const auto now = juce::Time::getCurrentTime();
        return { juce::Desktop::getInstance().getMainMouseSource(), at, modifiers, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, handle, handle, now, start, now, 1, true };
    }
    SourceHandle* handle = nullptr;
    juce::Point<float> start, at;
};

/** The C or P button next to a control. */
juce::Button& copyButton (MigueloEditor& editor, int param, const char* name)
{
    juce::Button* found = nullptr;
    for (auto* child : control (editor, param).getParentComponent()->getChildren())
        if (auto* b = dynamic_cast<juce::Button*> (child); b != nullptr && b->getButtonText() == name && found == nullptr) found = b;
    return *found;
}

/** Counts the gestures that the host hears of. */
struct Gestures : juce::AudioProcessorParameter::Listener
{
    explicit Gestures (MigueloProcessor& p) : synth (p) { for (int i = 0; i < kNumParams; ++i) synth.getParam (i).addListener (this); }
    ~Gestures() override { for (int i = 0; i < kNumParams; ++i) synth.getParam (i).removeListener (this); }
    void parameterValueChanged (int, float) override {}
    void parameterGestureChanged (int, bool starts) override { ++(starts ? begun : ended); }

    MigueloProcessor& synth;
    int begun = 0, ended = 0;
};

/** Share of the pixels that differ from their left neighbour: a blank picture has none. */
double detail (const juce::Image& image)
{
    const juce::Image::BitmapData pixels (image, juce::Image::BitmapData::readOnly);
    int changes = 0;
    for (int y = 0; y < image.getHeight(); y += 3)
        for (int x = 1; x < image.getWidth(); ++x) changes += pixels.getPixelColour (x, y) != pixels.getPixelColour (x - 1, y);
    return 3.0 * changes / (image.getWidth() * image.getHeight());
}
} // namespace

TEST_CASE ("editor: there is a control for every parameter, and each has a name for screen readers")
{
    MigueloProcessor synth;
    const Window editor (synth);
    std::set<int> found;
    int nameless = 0, empty = 0;
    forEach<ParamControl> (*editor, [&] (ParamControl& c)
    {
        found.insert (c.getParamIndex());
        nameless += c.getTitle().isEmpty();
        empty += c.getBounds().isEmpty();
    });
    CHECK (nameless == 0);
    CHECK (empty == 0);
    for (int i = 0; i < kNumParams; ++i)
        if (found.count (i) == 0 && i != globalParam (GloSolo) && i != globalParam (GloQuality)) // a button in the top bar, and the menu
        {
            INFO ("no control for %s", paramInfo (i).name.c_str());
            CHECK (false);
        }
}

TEST_CASE ("editor: opens at full size, and later at the size it was left with")
{
    MigueloProcessor synth;
    {
        const Window editor (synth);
        CHECK (editor->getWidth() > MigueloEditor::kBaseWidth / 2); // smaller than full size on a small screen
        editor->setSize (660, 440);
    }
    {
        const Window editor (synth);
        CHECK (editor->getWidth() == 660 && editor->getHeight() == 440);
    }

    // The session may come from a computer with a larger screen
    synth.editorScale.store (2.5f);
    const Window editor (synth);
    const auto& displays = juce::Desktop::getInstance().getDisplays().displays;
    bool fits = displays.isEmpty();
    for (const auto& d : displays) fits = fits || d.userBounds.toFloat().withZeroOrigin().contains (editor->getLocalBounds().toFloat());
    CHECK (fits);
}

TEST_CASE ("editor: a size that the host refuses counts from the next window on")
{
    const auto aSecond = [] (const Window& editor) { for (int i = 0; i < 30; ++i) editor->advance (1.0f / 30.0f); };
    const auto showsMessage = [] (const Window& editor)
    {
        bool shows = false;
        forEach<ReadOut> (*editor, [&] (ReadOut& r) { shows = r.showsMessage(); });
        return shows;
    };

    // The size of the window, what the user chooses, and the sizes that the host sets then
    using Size = juce::Point<int>;
    struct Case { Size before; float wish; std::vector<Size> answers; bool refused; };
    const Case cases[] {
        { { 1200, 800 }, 0.75f, {}, false },
        { { 1200, 800 }, 0.75f, { { 1200, 800 } }, true },                // Ardour makes no window smaller than it was at first
        { { 1800, 1200 }, 0.75f, { { 1800, 1200 }, { 1200, 800 } }, true }, // the same, after the window had been made larger
        { { 1200, 800 }, 1.25f, { { 1200, 800 }, { 1500, 1000 } }, false }, // Ardour hesitates before it makes a window larger
        { { 1200, 1000 }, 1.0f, {}, false },                              // the same width, another shape
        { { 1200, 800 }, 0.75f, { { 901, 599 } }, false } };              // rounded, on a scaled display
    for (const auto& c : cases)
    {
        MigueloProcessor synth;
        const Window editor (synth);
        editor->setSize (c.before.x, c.before.y);
        editor->setZoom (c.wish);
        for (const auto size : c.answers) editor->setSize (size.x, size.y);
        CHECK_NEAR (synth.editorScale.load(), c.wish, 0.002f);
        CHECK (synth.editorScaleRefused.load() == c.refused);
        aSecond (editor);
        CHECK (showsMessage (editor) == c.refused);
        CHECK (synth.editorScaleRefused.load() == c.refused);

        editor->setSize (1050, 700); // later the user pulls at the corner
        CHECK_NEAR (synth.editorScale.load(), 0.875f, 0.0f);
        CHECK (! synth.editorScaleRefused.load());
    }

    // Ardour remembers the size of its window, too, and comes with that when it opens the session
    MigueloProcessor synth;
    { const Window editor (synth); editor->setSize (1200, 800); editor->setZoom (0.55f); editor->setSize (1200, 800); }
    juce::MemoryBlock session;
    synth.getStateInformation (session);
    MigueloProcessor later;
    later.setStateInformation (session.getData(), (int) session.getSize());
    { const Window onlyToSeeWhetherThereIsOne (later); }
    {
        const Window editor (later);
        CHECK (editor->getWidth() == 660);
        editor->setSize (1200, 800);
        aSecond (editor);
        CHECK (editor->getWidth() == 660 && editor->getHeight() == 440); // it is asked once more
        editor->setSize (1200, 800);
        aSecond (editor);
        CHECK (editor->getWidth() == 1200); // but not for ever
    }
    CHECK_NEAR (later.editorScale.load(), 1.0f, 0.0f); // the width of one more window would also depend on the screen
    CHECK (! later.editorScaleRefused.load());

    // The user gives in
    const Window editor (synth);
    editor->setSize (1200, 800);
    editor->setZoom (0.75f);
    editor->setSize (1200, 800);
    editor->setZoom (1.0f);
    CHECK_NEAR (synth.editorScale.load(), 1.0f, 0.0f);
    CHECK (! synth.editorScaleRefused.load());
}

TEST_CASE ("editor: a size that is far too small in the session does not come back")
{
    MigueloProcessor synth;
    synth.editorScale.store (0.015f); // the standalone app could be pulled down to this
    const Window editor (synth);
    CHECK (editor->getWidth() == 600 && editor->getHeight() == 400);
}

TEST_CASE ("editor: a message stays when the mouse then passes over something")
{
    MigueloProcessor synth;
    const Window editor (synth);
    ReadOut* readOut = nullptr;
    forEach<ReadOut> (*editor, [&] (ReadOut& r) { readOut = &r; });
    readOut->show ("Filter A copied", {}, colours::banana, 2.5f);

    auto& cutoff = control (*editor, filterParam (0, FltCutoff));
    cutoff.mouseEnter (mouse (cutoff));
    CHECK (readOut->showsMessage());
    forEach<EnvelopeGraph> (*editor, [&] (EnvelopeGraph& g)
    {
        for (float x = 0.0f; x <= 1.0f; x += 0.02f) g.mouseMove (mouse (g, 0, x, 0.1f)); // over the handles
    });
    CHECK (readOut->showsMessage());

    cutoff.mouseDown (mouse (cutoff)); // but not when the user turns something
    cutoff.mouseUp (mouse (cutoff));
    CHECK (! readOut->showsMessage());
    readOut->show ("Filter A copied", {}, colours::banana, 2.5f);
    forEach<EnvelopeGraph> (*editor, [&] (EnvelopeGraph& g)
    {
        for (float x = 0.0f; x <= 1.0f; x += 0.02f)
        {
            g.mouseDown (mouse (g, juce::ModifierKeys::leftButtonModifier, x, 0.1f));
            g.mouseDrag (mouse (g, juce::ModifierKeys::leftButtonModifier, x, 0.2f));
            g.mouseUp (mouse (g, 0, x, 0.2f));
        }
    });
    CHECK (! readOut->showsMessage());
}

TEST_CASE ("editor: nothing is cut off when the host dictates another shape")
{
    MigueloProcessor synth;
    const Window editor (synth);
    for (const bool asking : { false, true }) // most wrappers ask the constrainer, some do not
        for (const auto shape : { juce::Rectangle<int> (1200, 500), juce::Rectangle<int> (700, 800), juce::Rectangle<int> (1900, 700), juce::Rectangle<int> (500, 300) })
        {
            if (asking) editor->setBoundsConstrained (shape);
            else        editor->setBounds (shape);
            CHECK (editor->getLocalBounds() == shape);
            int outside = 0;
            forEach<ParamControl> (*editor, [&] (ParamControl& c) { outside += ! editor->getLocalBounds().contains (editor->getLocalArea (&c, c.getLocalBounds())); });
            CHECK (outside == 0);
        }
    const auto* limits = editor->getConstrainer(); // for the hosts that ask before
    CHECK_NEAR (limits->getFixedAspectRatio(), 1.5, 1.0e-6);
    CHECK (limits->getMinimumWidth() == MigueloEditor::kBaseWidth / 2 && limits->getMaximumWidth() >= 2 * MigueloEditor::kBaseWidth);
}

TEST_CASE ("editor: Sync decides between a note length and a time, and only one of them is there")
{
    MigueloProcessor synth;
    const Window editor (synth);
    struct Case { int sync, division, time; };
    for (const Case c : { Case { lfoParam (0, LfoSync), lfoParam (0, LfoDivision), lfoParam (0, LfoRate) },
                          Case { lfoParam (1, LfoSync), lfoParam (1, LfoDivision), lfoParam (1, LfoRate) },
                          Case { phaserParam (PhsSync), phaserParam (PhsDivision), phaserParam (PhsRate) },
                          Case { delayParam (DlySync), delayParam (DlyDivL), delayParam (DlyMsL) },
                          Case { delayParam (DlySync), delayParam (DlyDivR), delayParam (DlyMsR) },
                          Case { arpParam (ArpSync), arpParam (ArpDivision), arpParam (ArpTimeMs) } })
        for (const float sync : { 1.0f, 0.0f, 1.0f })
        {
            synth.setValue (c.sync, sync);
            CHECK (control (*editor, c.division).isVisible() == (sync > 0.5f));
            CHECK (control (*editor, c.time).isVisible() == (sync < 0.5f));
        }
}

TEST_CASE ("editor: linked amp envelopes are one panel, whichever part is chosen")
{
    MigueloProcessor synth;
    const Window editor (synth);
    juce::Button *partA = nullptr, *partB = nullptr;
    forEach<juce::Button> (*editor, [&] (juce::Button& b) { if (b.getName() == "Part A") partA = &b; else if (b.getName() == "Part B") partB = &b; });
    const auto isShown = [&] (int part) { return control (*editor, ampEnvParam (part, AmpDecay)).isShowing() || control (*editor, ampEnvParam (part, AmpDecay)).getParentComponent()->isVisible(); };
    for (const bool linked : { false, true, false })
    {
        synth.setValue (kAmpLinkParam, linked);
        for (int part = 0; part < 2; ++part)
        {
            (part == 0 ? partA : partB)->onClick();
            CHECK (isShown (0) == (linked || part == 0));
            CHECK (isShown (1) == (! linked && part == 1));
        }
    }
}

TEST_CASE ("editor: only the pulse waves have a width, and their picture shows it")
{
    MigueloProcessor synth;
    const Window editor (synth);
    const int wave = oscParam (0, OscWave), width = oscWidthParam (0);
    auto& knob = control (*editor, width);
    for (int w = 0; w < (int) Wave::Count; ++w)
    {
        synth.setValue (wave, (float) w);
        const bool isPulse = w == (int) Wave::Pulse || w == (int) Wave::HalfPulse || w == (int) Wave::QuarterPulse;
        CHECK ((knob.getAlpha() >= 1.0f) == isPulse);
        const auto picture = [&] (float value)
        {
            synth.setValue (width, value);
            auto& c = control (*editor, wave);
            const auto image = c.createComponentSnapshot (c.getLocalBounds());
            const juce::Image::BitmapData pixels (image, juce::Image::BitmapData::readOnly);
            return std::vector<juce::uint8> (pixels.data, pixels.data + pixels.lineStride * pixels.height);
        };
        const auto before = picture (0.0f);
        CHECK ((picture (50.0f) != before) == isPulse);
        CHECK (picture (0.0f) == before);
    }
}

TEST_CASE ("editor: the title of an LFO or an envelope, dropped on a control, modulates it")
{
    MigueloProcessor synth;
    const Window editor (synth);
    ReadOut* readOut = nullptr;
    forEach<ReadOut> (*editor, [&] (ReadOut& r) { readOut = &r; });
    auto& volume = control (*editor, oscParam (1, OscVolume));
    const std::pair<ModSource, int> titles[] { { ModSource::AmpEnvA, ampEnvParam (0, AmpDecay) }, { ModSource::AmpEnvB, ampEnvParam (1, AmpDecay) },
                                               { ModSource::ModEnv1, modEnvParam (0, MenvDecay) }, { ModSource::ModEnv2, modEnvParam (1, MenvDecay) },
                                               { ModSource::Lfo1, lfoParam (0, LfoGain) }, { ModSource::Lfo2, lfoParam (1, LfoGain) } };
    const auto before = allValues (synth);
    for (const float zoom : { 0.5f, 1.0f, 1.3f })
    {
        editor->setSize (juce::roundToInt (MigueloEditor::kBaseWidth * zoom), juce::roundToInt (MigueloEditor::kBaseHeight * zoom));
        for (const auto& [source, param] : titles)
        {
            const Gestures gestures (synth);
            TitleDrag drag (*editor, param);
            drag.to (control (*editor, mixerParam (MixMain)));
            drag.to (volume);
            CHECK (allValues (synth) == before && gestures.begun == 0);
            editor->advance (0.02f); // with everything lit up
            CHECK_GT (detail (editor->createComponentSnapshot (editor->getLocalBounds())), 0.05);
            drag.letGo();

            const auto found = connectionsTo (ModDest::VolumeA, allValues (synth));
            REQUIRE (found.size() == 1);
            CHECK (found[0].source == source && found[0].dest == ModDest::VolumeA);
            CHECK_NEAR (found[0].amount, defaultAmount (source, ModDest::VolumeA), 1.0e-3f);
            CHECK (gestures.begun > 0 && gestures.begun == gestures.ended);
            CHECK (readOut->showsMessage());
            volume.mouseEnter (mouse (volume, 0)); // it is there already, and the message is what the user wants to read
            CHECK (readOut->showsMessage());

            CHECK (synth.getUndoManager().undo()); // in one step
            CHECK (allValues (synth) == before);
        }
    }
}

TEST_CASE ("editor: a source can be dropped on whatever modulation reaches, and with Shift in both parts")
{
    MigueloProcessor synth;
    const Window editor (synth);
    FxPanel* fx = nullptr;
    forEach<FxPanel> (*editor, [&] (FxPanel& f) { fx = &f; });
    synth.setValue (lfoParam (1, LfoSync), 1.0f);
    const auto before = allValues (synth);
    /** Where LFO 1 goes when it is dropped there. */
    const auto drop = [&] (juce::Component& on, int keys = 0)
    {
        TitleDrag drag (*editor, lfoParam (0, LfoGain));
        drag.to (on, keys);
        drag.letGo (keys);
        const auto dest = (ModDest) (int) synth.getValue (lfoParam (0, LfoDest1));
        if (dest != ModDest::None) CHECK (synth.getUndoManager().undo());
        CHECK (allValues (synth) == before);
        return dest;
    };
    struct Case { int param; ModDest dest, withShift; };
    for (const auto& c : { Case { oscParam (0, OscVolume), ModDest::VolumeA, ModDest::VolumeAB },
                           Case { oscParam (1, OscFine), ModDest::PitchA, ModDest::PitchAB },
                           Case { oscParam (1, OscOctave), ModDest::PitchA, ModDest::PitchAB },
                           Case { oscWidthParam (0), ModDest::WidthA, ModDest::WidthAB },
                           Case { filterParam (0, FltCutoff), ModDest::CutoffA, ModDest::CutoffAB },
                           Case { filterCtrlParam (FcCutoff), ModDest::CutoffAB, ModDest::CutoffAB },
                           Case { mixerParam (MixPartB), ModDest::MixB, ModDest::MixAB },
                           Case { lfoParam (0, LfoRate), ModDest::Lfo1Rate, ModDest::Lfo1Rate },
                           Case { lfoParam (1, LfoDivision), ModDest::Lfo2Rate, ModDest::Lfo2Rate },
                           Case { filterParam (0, FltDrive), ModDest::None, ModDest::None },
                           Case { mixerParam (MixMain), ModDest::None, ModDest::None } })
    {
        CHECK (drop (control (*editor, c.param)) == c.dest);
        CHECK (drop (control (*editor, c.param), juce::ModifierKeys::shiftModifier) == c.withShift);
    }
    CHECK (drop (control (*editor, oscParam (2, OscVolume))) == ModDest::VolumeA); // that of part B is hidden behind it

    // An effect takes it on its tab, whichever page is open, and shows what has happened
    for (int page = 0; page < FxPanel::NumPages; ++page)
    {
        const int other = (page + 1) % FxPanel::NumPages;
        fx->showPage (other);
        CHECK (drop (fx->getTab (page)) == FxPanel::getDestination (page));
        CHECK (fx->getPage() == (FxPanel::getDestination (page) == ModDest::None ? other : page));
    }
}

TEST_CASE ("editor: a source that is let go nowhere, or whose window goes away, changes nothing")
{
    MigueloProcessor synth;
    const auto before = allValues (synth);
    {
        const Window editor (synth);
        auto& cutoff = control (*editor, filterParam (0, FltCutoff));
        juce::Component *stage = nullptr, *readOut = nullptr;
        forEach<MigueloStage> (*editor, [&] (MigueloStage& s) { stage = &s; });
        forEach<ReadOut> (*editor, [&] (ReadOut& r) { readOut = &r; });

        TitleDrag onNothing (*editor, lfoParam (0, LfoGain));
        onNothing.to (cutoff);
        onNothing.to (*stage);
        CHECK_GT (readOut->getAlpha(), 0.9f);
        onNothing.letGo();
        CHECK (allValues (synth) == before);
        editor->advance (0.02f);
        CHECK (readOut->getAlpha() <= 0.0f); // and there is nothing to say

        // The list of presets takes the place of the knobs meanwhile
        TitleDrag onList (*editor, lfoParam (0, LfoGain));
        onList.to (cutoff);
        forEach<juce::Button> (*editor, [&] (juce::Button& b) { if (b.getButtonText() == "Save") b.onClick(); });
        CHECK (! cutoff.getParentComponent()->isVisible());
        editor->advance (0.02f);
        onList.to (cutoff);
        onList.letGo();
        CHECK (allValues (synth) == before);

        TitleDrag onEnd (*editor, lfoParam (0, LfoGain));
        onEnd.to (control (*editor, mixerParam (MixPartA)));
    }
    CHECK (allValues (synth) == before);
}

TEST_CASE ("editor: knobs show how far modulation moves them, and where they are now while there is something to hear")
{
    MigueloProcessor synth;
    synth.prepareToPlay (48000.0, 256);
    const Window editor (synth);
    FxPanel* fx = nullptr;
    forEach<FxPanel> (*editor, [&] (FxPanel& f) { fx = &f; });
    fx->showPage (FxPanel::Room);

    int place = 0;
    const auto connect = [&] (ModSource source, ModDest dest, float amount)
    {
        synth.setValue (miscParam (place / 2, MiscSource), (float) source);
        synth.setValue (miscParam (place / 2, place % 2 == 0 ? MiscDest1 : MiscDest2), (float) dest);
        synth.setValue (miscParam (place / 2, place % 2 == 0 ? MiscAmount1 : MiscAmount2), amount);
        ++place;
    };
    connect (ModSource::ModWheel, ModDest::PanA, 50.0f);
    connect (ModSource::ModWheel, ModDest::ReverbMix, -30.0f);
    connect (ModSource::Velocity, ModDest::CutoffAB, 10.0f);
    connect (ModSource::Velocity, ModDest::PhaseA, 50.0f);
    connect (ModSource::Lfo1, ModDest::VolumeA, 40.0f);

    juce::AudioBuffer<float> audio (2, 256);
    const auto play = [&] (const juce::MidiMessage& message, float seconds)
    {
        juce::MidiBuffer midi (message);
        for (int i = 0; i < juce::roundToInt (seconds * 48000.0f / 256.0f); ++i) { synth.processBlock (audio, midi); midi.clear(); }
        editor->advance (0.02f);
    };
    struct Expected { int param; float low, high, now; };
    const auto check = [&] (const Expected& e, bool isHeard)
    {
        const auto m = control (*editor, e.param).getModulation();
        CHECK_NEAR (m.low, e.low, 1.0e-3f);
        CHECK_NEAR (m.high, e.high, 1.0e-3f);
        if (isHeard) CHECK_NEAR (m.now, e.now, 1.0e-2f);
        CHECK (m.isHeard == isHeard);
    };
    const auto& cutoff = paramInfo (filterParam (0, FltCutoff));
    const float octave = valueToNormalised (cutoff, 880.0f) - valueToNormalised (cutoff, 440.0f);
    const float velocity = 80.0f / 127.0f;
    const Expected voices[] { { oscParam (0, OscPan), 0.0f, 0.5f, 0.5f }, { oscParam (1, OscPan), 0.0f, 0.5f, 0.5f },
                              { filterParam (0, FltCutoff), 0.0f, octave, velocity * octave }, { oscParam (0, OscPhase), 0.0f, 0.5f, velocity * 0.5f } };
    const Expected effect { reverbParam (RevMix), -0.3f, 0.0f, -0.3f };

    play (juce::MidiMessage::controllerEvent (1, 1, 127), 0.2f);
    for (const auto& e : voices) check (e, false);
    check (effect, true); // the tail of a note goes on
    play (juce::MidiMessage::noteOn (1, 48, (juce::uint8) 80), 0.2f);
    for (const auto& e : voices) check (e, true);
    check (effect, true);
    CHECK_NEAR (control (*editor, oscParam (0, OscVolume)).getModulation().high, 0.2f, 1.0e-3f);
    for (const int still : { oscParam (0, OscDetune), filterParam (0, FltReso), filterCtrlParam (FcCutoff) })
        CHECK (control (*editor, still).getModulation().high <= 0.0f && control (*editor, still).getModulation().low >= 0.0f);
    play (juce::MidiMessage::noteOff (1, 48), 2.0f);
    for (const auto& e : voices) check (e, false);
    check (effect, true);
}

TEST_CASE ("editor: a knob is drawn again only when its modulation has moved")
{
    struct Counter : juce::CachedComponentImage
    {
        explicit Counter (int& n) : count (n) {}
        void paint (juce::Graphics&) override {}
        bool invalidateAll() override { ++count; return true; }
        bool invalidate (const juce::Rectangle<int>&) override { ++count; return true; }
        void releaseResources() override {}
        int& count;
    };
    MigueloProcessor synth;
    synth.prepareToPlay (48000.0, 256);
    const Window editor (synth);
    int still = 0, moving = 0;
    control (*editor, oscParam (0, OscVolume)).setCachedComponentImage (new Counter (still));
    control (*editor, oscParam (0, OscPan)).setCachedComponentImage (new Counter (moving));
    synth.setValue (miscParam (0, MiscSource), (float) ModSource::Velocity);
    synth.setValue (miscParam (0, MiscDest1), (float) ModDest::VolumeA);
    synth.setValue (miscParam (0, MiscAmount1), 50.0f);
    synth.setValue (lfoParam (0, LfoDest1), (float) ModDest::PanA);
    synth.setValue (lfoParam (0, LfoAmount1), 50.0f);

    juce::AudioBuffer<float> audio (2, 800);
    juce::MidiBuffer midi (juce::MidiMessage::noteOn (1, 48, 0.8f));
    for (int frame = 0; frame < 60; ++frame)
    {
        if (frame == 10) still = moving = 0;
        synth.processBlock (audio, midi);
        midi.clear();
        editor->advance (1.0f / 60.0f);
    }
    CHECK (still == 0);
    CHECK (moving > 40);
}

TEST_CASE ("editor: the menu of a control connects what the mouse can, and changes and removes it")
{
    MigueloProcessor synth;
    const Window editor (synth);
    auto& volume = control (*editor, oscParam (0, OscVolume));
    const auto connections = [&] { return connectionsTo (ModDest::VolumeA, allValues (synth)); };
    const auto before = allValues (synth);

    CHECK (choose (subMenu (volume.makeMenu(), "Modulate Volume A (A1 and A2) with"), "Key Track"));
    REQUIRE (connections().size() == 1);
    CHECK (connections()[0].source == ModSource::KeyTrack && connections()[0].sourceParam >= 0);
    CHECK (isTicked (subMenu (volume.makeMenu(), "Modulate Volume A (A1 and A2) with"), "Key Track"));
    CHECK (! isTicked (subMenu (volume.makeMenu(), "Modulate Volume AB (all oscillators) with"), "Key Track"));

    const auto entry = juce::String (describe (connections()[0]));
    CHECK (choose (subMenu (volume.makeMenu(), entry), "Change the amount..."));
    juce::TextEditor* field = nullptr;
    forEach<juce::TextEditor> (*editor, [&] (juce::TextEditor& t) { if (t.getTitle().contains ("Amount")) field = &t; });
    REQUIRE (field != nullptr);
    CHECK (editor->getLocalArea (field, field->getLocalBounds()).intersects (editor->getLocalArea (&volume, volume.getLocalBounds()))); // not at the other end of the window
   #if JUCE_LINUX || JUCE_BSD
    field->setText ("-40");
    field->onReturnKey(); // takes effect with one of the next messages
    for (int i = 0; i < 100 && juce::detail::dispatchNextMessageOnSystemQueue (true); ++i) {}
    CHECK_NEAR (connections()[0].amount, -40.0f, 1.0e-3f);
    CHECK (! choose (subMenu (volume.makeMenu(), entry), "Remove")); // it has another name now
   #endif
    CHECK (choose (subMenu (volume.makeMenu(), describe (connections()[0])), "Remove"));
    CHECK (allValues (synth) == before);

    // Main has nothing that could be modulated
    const auto ofMain = control (*editor, mixerParam (MixMain)).makeMenu();
    for (juce::PopupMenu::MenuItemIterator it (ofMain); it.next();) CHECK (! it.getItem().text.startsWith ("Modulate"));

    // With every place taken, only what is there already can be chosen
    for (int i = 0; i < 2; ++i)
        for (const int dest : { lfoParam (i, LfoDest1), lfoParam (i, LfoDest2), modEnvParam (i, MenvDest1), modEnvParam (i, MenvDest2) }) synth.setValue (dest, (float) ModDest::PanB);
    for (int i = 0; i < kNumMiscSlots; ++i)
    {
        synth.setValue (miscParam (i, MiscSource), (float) (i == 0 ? ModSource::ModWheel : ModSource::Aftertouch));
        for (const int d : { MiscDest1, MiscDest2 }) synth.setValue (miscParam (i, d), (float) ModDest::VolumeA);
        synth.setValue (miscParam (i, MiscAmount1), 10.0f);
    }
    const auto full = allValues (synth);
    const auto sources = subMenu (volume.makeMenu(), "Modulate Volume A (A1 and A2) with");
    CHECK (! choose (sources, "LFO 1") && ! choose (sources, "Velocity"));
    CHECK (choose (sources, "Mod Wheel") && isTicked (sources, "Mod Wheel"));
    TitleDrag drag (*editor, lfoParam (0, LfoGain));
    drag.to (volume);
    drag.letGo();
    CHECK (allValues (synth) == full);
}

TEST_CASE ("editor: a module is copied with everything that belongs to it, and with nothing else")
{
    MigueloProcessor synth;
    const Window editor (synth);
    const auto copy = [&] (int from, int to) { copyButton (*editor, from, "C").onClick(); copyButton (*editor, to, "P").onClick(); };

    synth.setValue (oscWidthParam (0), 30.0f);
    synth.setValue (oscParam (0, OscPan), -20.0f);
    copy (oscParam (0, OscPan), oscParam (3, OscPan));
    CHECK_NEAR (synth.getValue (oscWidthParam (3)), 30.0f, 1.0e-3f);
    CHECK_NEAR (synth.getValue (oscParam (3, OscPan)), -20.0f, 1.0e-3f);

    synth.setValue (kArpSwingParam, 40.0f);
    synth.setValue (arpParam (ArpGate), 80.0f);
    copyButton (*editor, arpParam (ArpGate), "C").onClick();
    synth.setValue (kArpSwingParam, 0.0f);
    synth.setValue (arpParam (ArpGate), 10.0f);
    copyButton (*editor, arpParam (ArpGate), "P").onClick();
    CHECK_NEAR (synth.getValue (kArpSwingParam), 40.0f, 1.0e-3f);
    CHECK_NEAR (synth.getValue (arpParam (ArpGate)), 80.0f, 1.0e-3f);

    synth.setValue (kAmpLinkParam, 1.0f);
    synth.setValue (ampEnvParam (0, AmpSustain), 25.0f);
    copyButton (*editor, ampEnvParam (0, AmpSustain), "C").onClick();
    synth.setValue (kAmpLinkParam, 0.0f);
    copyButton (*editor, ampEnvParam (1, AmpSustain), "P").onClick();
    CHECK_NEAR (synth.getValue (ampEnvParam (1, AmpSustain)), 25.0f, 1.0e-3f);
    CHECK (synth.getValue (kAmpLinkParam) < 0.5f);
}

TEST_CASE ("editor: the menu of a control locks it, or all of its module, and the padlock on top lists what is locked")
{
    MigueloProcessor synth;
    const Window editor (synth);
    const auto& locks = synth.getPresets().getLocks();
    HeaderBar* header = nullptr;
    forEach<HeaderBar> (*editor, [&] (HeaderBar& h) { header = &h; });
    juce::Button* padlock = nullptr;
    forEach<juce::Button> (*header, [&] (juce::Button& b) { if (b.getButtonText() == "Locks") padlock = &b; });
    const auto isPadlockShown = [&] { editor->advance (0.02f); return padlock->isVisible(); };
    const auto menu = [&] (int param) { return control (*editor, param).makeMenu(); };
    const int volume = oscParam (0, OscVolume), rate = lfoParam (0, LfoRate);

    CHECK (! isPadlockShown());
    CHECK (choose (menu (volume), "Lock"));
    CHECK (locks.count() == 1 && locks.isLocked (volume) && isPadlockShown());
    CHECK (isTicked (menu (volume), "Lock") && ! isTicked (menu (volume), "Lock all of Osc A1"));
    CHECK (choose (header->makeLocksMenu(), "Osc A1 Volume"));
    CHECK (locks.count() == 0 && ! isPadlockShown());

    CHECK (choose (menu (volume), "Lock all of Osc A1"));
    CHECK (locks.count() == kOscStride + 1 && locks.isLocked (oscWidthParam (0)) && isTicked (menu (oscWidthParam (0)), "Lock all of Osc A1"));
    CHECK (! choose (header->makeLocksMenu(), "Osc A1 Volume")); // one line for all of it
    CHECK (choose (header->makeLocksMenu(), "Osc A1"));
    CHECK (locks.count() == 0);

    // A rate shows one of its two values, and so does the list
    for (const bool synced : { false, true })
    {
        synth.setValue (lfoParam (0, LfoSync), synced);
        CHECK (choose (menu (synced ? lfoParam (0, LfoDivision) : rate), "Lock"));
        CHECK (locks.count() == 3);
        int lines = 0;
        const auto list = header->makeLocksMenu();
        for (juce::PopupMenu::MenuItemIterator it (list); it.next();) lines += it.getItem().isTicked;
        CHECK (lines == 1);
        CHECK (choose (list, paramInfo (synced ? lfoParam (0, LfoDivision) : rate).name));
        CHECK (locks.count() == 0);
    }

    // While they are linked, the envelope of both parts is one module
    synth.setValue (kAmpLinkParam, 1.0f);
    CHECK (choose (menu (kAmpLinkParam), "Lock all of Amp Env A+B"));
    CHECK (locks.count() == 5 && locks.isLocked (ampEnvParam (0, AmpAttack)) && ! locks.isLocked (ampEnvParam (1, AmpAttack)));
    CHECK (choose (menu (volume), "Lock"));
    CHECK (choose (header->makeLocksMenu(), "Unlock everything"));
    CHECK (locks.count() == 0);
}

TEST_CASE ("editor: wheel, swipe and clicks change a control as the manual says")
{
    MigueloProcessor synth;
    const Window editor (synth);
    const int octave = oscParam (0, OscOctave), cutoff = filterParam (0, FltCutoff), type = filterParam (0, FltType);
    const auto steps = [&synth] { return synth.getUndoManager().getUndoDescriptions().size(); };
    juce::MouseWheelDetails wheel { 0.0f, 0.2f, false, false, false };

    // One notch, one step
    auto& box = control (*editor, octave);
    box.mouseWheelMove (mouse (box, 0), wheel);
    CHECK (juce::exactlyEqual (synth.getValue (octave), 1.0f));
    wheel.deltaY = -0.2f;
    box.mouseWheelMove (mouse (box, 0), wheel);
    CHECK (juce::exactlyEqual (synth.getValue (octave), 0.0f));

    // A swipe over a trackpad is dozens of small events. It goes on little by little, and is one step for Undo
    auto& knob = control (*editor, cutoff);
    knob.mouseWheelMove (mouse (knob, 0), wheel);
    wheel = { 0.0f, 0.004f, false, true, false };
    const int before = steps();
    for (int i = 0; i < 35; ++i) box.mouseWheelMove (mouse (box, 0), wheel);
    CHECK (juce::exactlyEqual (synth.getValue (octave), 1.0f));
    wheel.deltaY = -0.004f;
    const float open = synth.getValue (cutoff);
    for (int i = 0; i < 35; ++i) knob.mouseWheelMove (mouse (knob, 0), wheel);
    CHECK (synth.getValue (cutoff) < open);
    CHECK (steps() <= before + 2);

    // On a Mac the swipe runs out by itself, but the control stands still once the fingers have left the trackpad
    const float left = synth.getValue (cutoff);
    wheel.isInertial = true;
    wheel.deltaY = -0.05f;
    for (int i = 0; i < 35; ++i)
        for (auto* c : { &knob, &box }) c->mouseWheelMove (mouse (*c, 0), wheel);
    CHECK (juce::exactlyEqual (synth.getValue (cutoff), left) && juce::exactlyEqual (synth.getValue (octave), 1.0f));

    // Ctrl + click (on a Mac Cmd + click) and double click: back to the start, but not with the right button
    auto& segments = control (*editor, type);
    synth.setValue (type, (float) FilterType::HighPass);
    segments.mouseDown (mouse (segments, juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::commandModifier, 0.95f));
    CHECK (juce::exactlyEqual (synth.getValue (type), paramInfo (type).def));
    segments.mouseDown (mouse (segments, juce::ModifierKeys::leftButtonModifier, 0.95f));
    CHECK (juce::exactlyEqual (synth.getValue (type), (float) FilterType::HighPass));
    synth.setValue (cutoff, 500.0f);
    knob.mouseDoubleClick (mouse (knob, juce::ModifierKeys::rightButtonModifier, 0.5f, 0.5f, 2));
    CHECK_NEAR (synth.getValue (cutoff), 500.0f, 1.0f);
    knob.mouseDoubleClick (mouse (knob, juce::ModifierKeys::leftButtonModifier, 0.5f, 0.5f, 2));
    CHECK (juce::exactlyEqual (synth.getParam (cutoff).getValue(), synth.getParam (cutoff).getDefaultValue()));
}

TEST_CASE ("editor: Solo is a step of its own for Undo, and a wheel at the end of the way moves nothing")
{
    MigueloProcessor synth;
    const Window editor (synth);
    const int volume = oscParam (0, OscVolume), solo = globalParam (GloSolo), octave = oscParam (0, OscOctave);
    juce::Button *button = nullptr, *partB = nullptr;
    forEach<juce::Button> (*editor, [&] (juce::Button& b) { if (b.getName() == "Solo" || b.getButtonText() == "Solo") button = &b; else if (b.getName() == "Part B") partB = &b; });
    CHECK (button != nullptr && partB != nullptr);
    if (button == nullptr || partB == nullptr) return;

    synth.setValue (volume, 20.0f);
    button->onClick();
    CHECK (juce::exactlyEqual (synth.getValue (solo), 1.0f));
    partB->onClick();
    CHECK (juce::exactlyEqual (synth.getValue (solo), 2.0f));
    CHECK (synth.getUndoManager().undo());
    CHECK (juce::exactlyEqual (synth.getValue (solo), 1.0f));
    CHECK (synth.getUndoManager().undo());
    CHECK (juce::exactlyEqual (synth.getValue (solo), 0.0f));
    CHECK_NEAR (synth.getValue (volume), 20.0f, 1.0e-3f);

    synth.setValue (octave, paramInfo (octave).max);
    const Gestures gestures (synth);
    auto& box = control (*editor, octave);
    for (int i = 0; i < 5; ++i) box.mouseWheelMove (mouse (box, 0), { 0.0f, 0.2f, false, false, false });
    CHECK (gestures.begun == 0);
    box.mouseWheelMove (mouse (box, 0), { 0.0f, -0.2f, false, false, false });
    CHECK (gestures.begun == 1 && gestures.ended == 1);
}

TEST_CASE ("editor: the windows of the standalone app look like the plugin, and in a host nothing else changes")
{
    const auto isOurs = [] { return dynamic_cast<MigueloLookAndFeel*> (&juce::LookAndFeel::getDefaultLookAndFeel()) != nullptr; };
    MigueloProcessor synth;
    {
        const Window editor (synth);
        CHECK (! isOurs() && ! editor->getWantsKeyboardFocus());
    }
    const juce::ScopedValueSetter<juce::JUCEApplicationBase::CreateInstanceFunction> app (juce::JUCEApplicationBase::createInstance,
                                                                                           []() -> juce::JUCEApplicationBase* { return nullptr; });
    {
        const Window editor (synth);
        CHECK (isOurs() && editor->getWantsKeyboardFocus());
        const juce::DocumentWindow around ("Miguelo Synth", juce::Colours::black, juce::DocumentWindow::allButtons, false);
        CHECK (around.getCloseButton() != nullptr && around.getMinimiseButton() != nullptr && around.getMaximiseButton() != nullptr);
       #if JUCE_MAC
        for (const char key : { 'r', '1', ' ' }) CHECK (editor->keyPressed ({ key, juce::ModifierKeys(), (juce::juce_wchar) key })); // or macOS beeps
        CHECK (! editor->keyPressed ({ 'w', juce::ModifierKeys::commandModifier, 'w' }) && ! editor->keyPressed ({ juce::KeyPress::tabKey, juce::ModifierKeys(), '\t' }));
       #endif
    }
    CHECK (! isOurs());
}

TEST_CASE ("editor: closed in the middle of a drag, it lets go of everything")
{
    MigueloProcessor synth;
    const Gestures gestures (synth);
    {
        const Window editor (synth);
        auto& knob = control (*editor, mixerParam (MixMain));
        knob.mouseDown (mouse (knob));
        CHECK (gestures.begun == 1);
        forEach<EnvelopeGraph> (*editor, [&] (EnvelopeGraph& g)
        {
            const int before = gestures.begun;
            for (int i = 0; i < 400 && gestures.begun == before; ++i) // until one of the handles is there
                g.mouseDown (mouse (g, juce::ModifierKeys::leftButtonModifier, 0.05f * (float) (i % 20), 0.05f * (float) (i / 20)));
            CHECK (gestures.begun > before);
        });
        CHECK (gestures.ended == 0);
    }
    CHECK (gestures.begun == gestures.ended);
}

TEST_CASE ("editor: leaves the keys of the host alone")
{
    MigueloProcessor synth;
    const Window editor (synth);
    int taken = 0;
    // JUCE would give the keyboard to a button after a click next to it, and Return would press it
    forEach<juce::Button> (*editor, [&] (juce::Button& b) { taken += b.isVisible() && b.getWantsKeyboardFocus(); });
    for (auto* key : { "return", "spacebar", "cursor up", "ctrl + s" }) taken += editor->keyPressed (juce::KeyPress::createFromDescription (key));
    CHECK (taken == 0);
}

TEST_CASE ("editor: clicks in the list of presets load what they hit, once")
{
    MigueloProcessor synth;
    const Window editor (synth);
    forEach<PresetBrowser> (*editor, [] (PresetBrowser& b) { b.setVisible (true); });
    juce::ListBox* list = nullptr;
    forEach<juce::ListBox> (*editor, [&] (juce::ListBox& l) { if (auto* rows = l.getListBoxModel(); rows != nullptr && rows->getNumRows() >= 128) list = &l; });
    CHECK (list != nullptr);
    if (list == nullptr) return;
    auto* rows = list->getListBoxModel();
    const auto name = [&] { return synth.getPresets().getCurrent().name; };
    const auto undos = [&] { return synth.getUndoManager().getUndoDescriptions().size(); };

    rows->listBoxItemClicked (3, mouse (*list));
    CHECK (name() == rows->getNameForRow (3));
    const int before = undos();
    rows->listBoxItemClicked (3, mouse (*list, juce::ModifierKeys::leftButtonModifier, 0.5f, 0.5f, 2)); // a double click
    CHECK (undos() == before);
    rows->listBoxItemClicked (4, mouse (*list, juce::ModifierKeys::leftButtonModifier, 0.5f, 0.5f, 2)); // two quick ones on neighbours
    CHECK (name() == rows->getNameForRow (4));
}

TEST_CASE ("editor: a new filter shows the first match, or the current preset")
{
    MigueloProcessor synth;
    const Window editor (synth);
    synth.getPresets().load (100);
    PresetBrowser* browser = nullptr;
    forEach<PresetBrowser> (*editor, [&] (PresetBrowser& b) { browser = &b; });
    CHECK (browser != nullptr);
    if (browser == nullptr) return;
    browser->setVisible (true);

    juce::ListBox* list = nullptr;
    juce::TextEditor* search = nullptr;
    forEach<juce::ListBox> (*browser, [&] (juce::ListBox& l) { if (auto* rows = l.getListBoxModel(); rows != nullptr && rows->getNumRows() >= 128) list = &l; });
    forEach<juce::TextEditor> (*browser, [&] (juce::TextEditor& t) { if (t.isVisible() && t.getParentComponent() == browser) search = &t; });
    CHECK (list != nullptr && search != nullptr);
    if (list == nullptr || search == nullptr) return;

    const auto type = [&] (const juce::String& text) { search->setText (text, false); search->onTextChange(); };
    const auto shows = [&] (int row) { return list->getViewport()->getViewArea().contains (list->getRowPosition (row, false).withX (0).withWidth (1)); };
    CHECK (list->getSelectedRow() == 100 && shows (100) && ! shows (0));

    const auto& current = synth.getPresets().getCurrent();
    const juce::String other = current.category == "Bass" ? "Lead" : "Bass";
    type (other);
    CHECK (list->getListBoxModel()->getNumRows() > 12 && list->getSelectedRow() == -1);
    CHECK (shows (0));
    type ({});
    CHECK (list->getSelectedRow() == 100 && shows (100));
    type (current.name);
    CHECK (list->getSelectedRow() >= 0 && shows (list->getSelectedRow()));
    type ("nothing is called like this");
    CHECK (list->getListBoxModel()->getNumRows() == 0);
}

TEST_CASE ("editor: opening and closing it changes nothing")
{
    MigueloProcessor synth;
    for (const float solo : { 0.0f, 1.0f, 2.0f })
    {
        synth.setValue (globalParam (GloSolo), solo);
        std::array<float, (size_t) kNumParams> before {};
        for (int i = 0; i < kNumParams; ++i) before[(size_t) i] = synth.getValue (i);
        const Gestures gestures (synth);
        {
            const Window editor (synth);
        }
        int changed = 0;
        for (int i = 0; i < kNumParams; ++i) changed += ! juce::exactlyEqual (synth.getValue (i), before[(size_t) i]);
        CHECK (changed == 0);
        CHECK (gestures.begun == 0);
    }
    CHECK (! synth.getUndoManager().canRedo());

    // Without a window nobody could finish MIDI Learn, and controllers would do nothing
    {
        const Window editor (synth);
        synth.getMidiMap().startLearning();
    }
    CHECK (! synth.getMidiMap().isLearning());
}

TEST_CASE ("editor: controls stay inside their panel")
{
    MigueloProcessor synth;
    const Window editor (synth);
    forEach<ParamControl> (*editor, [&] (ParamControl& c)
    {
        const auto* parent = c.getParentComponent();
        if (! parent->getLocalBounds().contains (c.getBounds()))
        {
            INFO ("%s sticks out of its panel: %s in %s", c.getInfo().name.c_str(), c.getBounds().toString().toRawUTF8(), parent->getLocalBounds().toString().toRawUTF8());
            CHECK (false);
        }
    });
}

TEST_CASE ("editor: controls do not lie on top of each other")
{
    MigueloProcessor synth;
    const Window editor (synth);
    std::set<juce::Component*> parents;
    forEach<ParamControl> (*editor, [&] (ParamControl& c) { parents.insert (c.getParentComponent()); });
    for (const float sync : { 0.0f, 1.0f })
    {
        for (const auto& t : kSyncedTimes) synth.setValue (t.sync, sync);
        for (auto* parent : parents)
            for (int i = 0; i < parent->getNumChildComponents(); ++i)
                for (int j = 0; j < i; ++j)
                {
                    const auto *a = parent->getChildComponent (i), *b = parent->getChildComponent (j);
                    if (! a->isVisible() || ! b->isVisible() || a->getBounds().contains (b->getBounds()) || b->getBounds().contains (a->getBounds())) continue;
                    // The square around a ring may reach into that of the next one
                    const auto common = a->getBounds().getIntersection (b->getBounds());
                    if (juce::jmin (common.getWidth(), common.getHeight()) > 6) INFO ("%s on %s: %s", a->getTitle().toRawUTF8(), b->getTitle().toRawUTF8(), common.toString().toRawUTF8());
                    CHECK (juce::jmin (common.getWidth(), common.getHeight()) <= 6);
                }
    }
}

TEST_CASE ("editor: draws at every size, with sound, and survives being closed and opened")
{
    MigueloProcessor synth;
    synth.prepareToPlay (48000.0, 256);
    juce::AudioBuffer<float> audio (2, 256);
    Rng rng;
    for (const float zoom : { 0.5f, 1.0f, 1.3f })
    {
        const Window editor (synth);
        editor->setSize (juce::roundToInt (MigueloEditor::kBaseWidth * zoom), juce::roundToInt (MigueloEditor::kBaseHeight * zoom));
        for (int block = 0; block < 60; ++block)
        {
            juce::MidiBuffer midi;
            if (block % 12 == 0) midi.addEvent (juce::MidiMessage::noteOn (1, 36 + (int) (rng.nextU32() % 48), 0.9f), 0);
            synth.processBlock (audio, midi);
            if (block % 4 == 0) editor->advance (0.02f);
        }
        const auto image = editor->createComponentSnapshot (editor->getLocalBounds());
        CHECK (image.getWidth() == editor->getWidth());
        CHECK_GT (detail (image), 0.05);
    }
}

TEST_CASE ("editor: follows the host and any random patch")
{
    MigueloProcessor synth;
    synth.prepareToPlay (48000.0, 256);
    const Window editor (synth);
    Rng rng;
    for (int round = 0; round < 12; ++round)
    {
        for (int i = 0; i < kNumParams; ++i) synth.getParam (i).setValueNotifyingHost (round == 0 ? 0.0f : round == 1 ? 1.0f : rng.next01());
        editor->advance (0.02f);
        bool same = true;
        forEach<ParamControl> (*editor, [&] (ParamControl& c) { same = same && std::abs (c.getValue() - synth.getValue (c.getParamIndex())) <= 1.0e-3f * (1.0f + std::abs (c.getValue())); });
        CHECK (same);
        CHECK_GT (detail (editor->createComponentSnapshot (editor->getLocalBounds())), 0.05);
    }
}
