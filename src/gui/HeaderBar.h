// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt
// Miguelo Synth — top bar: part selection, preset navigation, A/B, undo, MIDI learn, voices, menu.
#pragma once

#include "components/Controls.h"

namespace miguelo
{

/** What the top bar and the menu can ask the editor to do. */
struct HeaderActions
{
    std::function<void (int part)> selectPart;
    std::function<void()> toggleBrowser;
    std::function<void()> savePreset;
    std::function<void()> showMenu;
    std::function<void()> restoreMidiMap;
    std::function<void (int direction)> stepPreset; // 1 = next, -1 = previous
};

class HeaderBar : public juce::Component,
                  private juce::ChangeListener
{
public:
    HeaderBar (GuiContext&, HeaderActions);
    ~HeaderBar() override;

    void setSelectedPart (int);
    void setBrowserOpen (bool);
    void advance (const Telemetry&);
    void paint (juce::Graphics&) override;
    juce::Component& getMenuButton() { return menu; }
    /** What is locked. Choosing something unlocks it. */
    juce::PopupMenu makeLocksMenu();

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override { refreshPreset(); }
    void refreshPreset();

    /** Big A or B, in the colour of the part. */
    class PartButton : public juce::Button
    {
    public:
        explicit PartButton (int part);
        void paintButton (juce::Graphics&, bool isOver, bool isDown) override;
    private:
        const int part;
    };
    /** The dark display with the preset's name. Click opens the browser. */
    class PresetDisplay : public juce::Button
    {
    public:
        PresetDisplay();
        void set (int number, const juce::String& name, const juce::String& category, bool modified);
        void makeRoomForPadlock (bool);
        void paintButton (juce::Graphics&, bool isOver, bool isDown) override;
    private:
        int number = 0;
        juce::String name, category;
        bool modified = false, hasPadlock = false;
    };
    /** Next to the preset's name while something is locked, for that makes every preset sound different. */
    class PadlockButton : public TinyButton
    {
    public:
        PadlockButton() : TinyButton ("Locks", "Locked controls keep their value when another preset is loaded. Click to see which") {}
        void paintButton (juce::Graphics&, bool isOver, bool isDown) override;
    };

    GuiContext& context;
    HeaderActions actions;
    PartButton partA { 0 }, partB { 1 };
    TinyButton solo { "Solo", "Hear only the selected part" };
    TinyButton previous { "<", "Previous preset" }, next { ">", "Next preset" };
    PresetDisplay display;
    PadlockButton padlock;
    TinyButton save { "Save", "Save as a user preset" };
    TinyButton compare { "A/B", "Compare two versions of the sound" };
    TinyButton undo { "Undo", "Undo the last change" }, redo { "Redo", "Redo" };
    TinyButton learn { "MIDI Learn", "Click, touch a control here, then move one on your controller. Right-click for more" };
    TinyButton menu { "Menu", "Presets, quality, window size, MIDI, about" };
    ValueBox polyphony;
    int selectedPart = 0, activeVoices = -1, maxVoices = -1, cpuPercent = -1;
};

} // namespace miguelo
