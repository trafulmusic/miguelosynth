// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt
// Miguelo Synth — the plugin window.
//
// Laid out once at 1200 x 800 and scaled as a whole. Part A and part B have their own set of
// oscillator, filter and envelope panels; the selected set is visible. While the preset browser is
// open it takes the left side and Miguelo grows on the right.
#pragma once

#include "FxPanel.h"
#include "HeaderBar.h"
#include "ModulationLayer.h"
#include "PresetBrowser.h"
#include "character/MigueloStage.h"

namespace miguelo
{

/** Big read-out under Miguelo: the control being touched and its value, or a message. Fades away. */
class ReadOut : public juce::Component
{
public:
    ReadOut() { setInterceptsMouseClicks (false, false); setAlpha (0.0f); }
    void show (const juce::String& name, const juce::String& value, juce::Colour, float seconds = 1.6f);
    void advance (float dt);
    bool showsMessage() const { return value.isEmpty() && remaining > 0.0f; }
    void paint (juce::Graphics&) override;

private:
    juce::String name, value;
    juce::Colour colour;
    float remaining = 0.0f;
};

/** Version, credits and licences. Closes with a click. */
class AboutBox : public juce::Component
{
public:
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override { setVisible (false); }
};

class MigueloEditor : public juce::AudioProcessorEditor,
                      public juce::FileDragAndDropTarget
{
public:
    explicit MigueloEditor (MigueloProcessor&);
    ~MigueloEditor() override;

    static constexpr int kBaseWidth = 1200, kBaseHeight = 800;

    /** One animation frame of dt seconds. The display's refresh drives it; offline tools call it directly. */
    void advance (float dt);

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    bool keyPressed (const juce::KeyPress&) override;
    bool keyStateChanged (bool isDown) override;
    void focusOfChildComponentChanged (FocusChangeType cause) override { if (! hasKeyboardFocus (true)) performance.getKeyboard().focusLost (cause); }

    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray&, int x, int y) override;

    /** The user wants this size: 1 is 1200 x 800. A host that refuses is asked again by the next window. */
    void setZoom (float);

private:
    /** Keeps the proportions while the corner is dragged. A size that a host or a window manager dictates stays as it is, and resized() fits everything in. */
    struct Shape final : juce::ComponentBoundsConstrainer
    {
        void checkBounds (juce::Rectangle<int>& bounds, const juce::Rectangle<int>& old, const juce::Rectangle<int>& limits,
                          bool top, bool left, bool bottom, bool right) override
        {
            // Windows and macOS pull the edges of the standalone app's window themselves, and JUCE does not hear of the button
           #if JUCE_WINDOWS || JUCE_MAC
            const bool pulledBySystem = juce::JUCEApplicationBase::isStandaloneApp() && (top || left || bottom || right);
           #else
            constexpr bool pulledBySystem = false;
           #endif
            if (pulledBySystem || juce::Component::isMouseButtonDownAnywhere())
                ComponentBoundsConstrainer::checkBounds (bounds, old, limits, top, left, bottom, right);
        }
    };

    void touched (const ParamControl&, bool editing);
    void selectPart (int);
    void setBrowserOpen (bool);
    void stepPreset (int direction);
    void showPanels();
    void showMenu();
    void restoreMidiMap();
    float defaultZoom() const;
    static float largestZoom();

    MigueloProcessor& synth;
    Shape shape;
    MigueloLookAndFeel lookAndFeel;
    GuiContext context;
    juce::Component content; // everything, in 1200 x 800 coordinates

    HeaderBar header;
    std::array<OscPanel, kNumOscillators> oscillators;
    std::array<FilterPanel, kNumParts> filters;
    std::array<AmpEnvPanel, kNumParts> ampEnvs;
    MigueloStage stage;
    ReadOut readOut;
    std::array<ModEnvPanel, 2> modEnvs;
    std::array<LfoPanel, 2> lfos;
    MiscPanel misc;
    FxPanel fx;
    FilterCtrlPanel filterCtrl;
    MixerPanel mixer;
    PerformancePanel performance;
    PresetBrowser browser;
    ModulationLayer modulation;
    AboutBox about;
    juce::TooltipWindow tooltips { &content, 800 };

    SoundAnalyser analyser;
    ParamValues values {};
    juce::Image peel; // the background at the current pixel size
    double lastFrame = 0.0;
    juce::ScopedMessageBox box; // goes away with the window
    ParamWatcher linkWatcher;
    int selectedPart = 0;
    struct { int width = 0, height = 0; float wait = 0.0f, tellAfter = 0.0f; } wish; // another size within the waiting time means that the host refuses
    struct { int width = 0, height = 0; float after = 0.0f; } retry; // ask the host for this size after so many seconds
    juce::VBlankAttachment vblank;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MigueloEditor)
};

} // namespace miguelo
