// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt
// Miguelo Synth — colours, fonts and shared drawing: everything here is banana.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace miguelo
{

namespace colours
{
// Miguelo himself
inline const juce::Colour banana      { 0xffffd645 };
inline const juce::Colour bananaLight { 0xfffbe96b };
inline const juce::Colour bananaShade { 0xffffc54a };
inline const juce::Colour bananaDeep  { 0xffe39a1c };
inline const juce::Colour tongue      { 0xffec7272 };
// Modules
inline const juce::Colour ink         { 0xff26282b };   // panels, outlines
inline const juce::Colour inkDark     { 0xff1b1c1f };   // wells inside panels
inline const juce::Colour inkLight    { 0xff3a3d42 };   // raised parts, idle tracks
inline const juce::Colour inkLine     { 0xff54585f };
inline const juce::Colour cream       { 0xfffff6d6 };   // text, banana flesh
inline const juce::Colour creamDim    { 0xffb9b39c };   // secondary text on ink
// Accents
inline const juce::Colour partA       { 0xffffd645 };
inline const juce::Colour partB       { 0xffff8a7a };
inline const juce::Colour mod         { 0xff8fd96b };   // leaf green: envelopes, LFOs, modulation
inline const juce::Colour fx          { 0xff6fd0e8 };   // sky: effects, arpeggiator
} // namespace colours

/** The embedded fonts. Whoever draws text regularly keeps one SharedResourcePointer to them alive
    (the look and feel does), so that getFont() is cheap. */
struct Typefaces
{
    Typefaces();
    juce::Typeface::Ptr medium, semiBold, bold, logo;
};

enum class FontWeight { Medium, SemiBold, Bold, Logo };
juce::Font getFont (FontWeight, float height);

/** Text that keeps its size and is squeezed only as a last resort. */
void drawLabel (juce::Graphics&, const juce::String&, juce::Rectangle<float>, FontWeight, float height,
                juce::Colour, juce::Justification = juce::Justification::centred);

/** The dark rounded module every group of controls sits on. */
void drawPanel (juce::Graphics&, juce::Rectangle<float>);
/** Sunken area inside a panel (displays, lists). */
void drawWell (juce::Graphics&, juce::Rectangle<float>, float cornerSize = 8.0f);
/** A module title: ink lettering on an accent-coloured pill. Returns the pill's bounds. */
juce::Rectangle<float> drawTitlePill (juce::Graphics&, const juce::String&, juce::Point<float> topLeft, juce::Colour accent, float height = 18.0f);
/** Those bounds, without drawing anything. */
juce::Rectangle<float> getTitlePill (const juce::String&, juce::Point<float> topLeft, float height = 18.0f);

/** Fills the rectangle, which should be a little higher than wide. */
void drawPadlock (juce::Graphics&, juce::Rectangle<float>, juce::Colour);

/** A banana slice seen from above, turned by angle (radians): peel, flesh, seeds and pointer. */
void drawBananaSlice (juce::Graphics&, juce::Point<float> centre, float radius, float angle, float brightness = 1.0f);

/** Menus, tooltips, text boxes, dialogs, scroll bars, and the windows of the standalone app. */
class MigueloLookAndFeel : public juce::LookAndFeel_V4
{
public:
    MigueloLookAndFeel();

    juce::Typeface::Ptr getTypefaceForFont (const juce::Font&) override;

    void drawPopupMenuBackgroundWithOptions (juce::Graphics&, int width, int height, const juce::PopupMenu::Options&) override;
    void drawPopupMenuItemWithOptions (juce::Graphics&, const juce::Rectangle<int>&, bool isHighlighted, const juce::PopupMenu::Item&, const juce::PopupMenu::Options&) override;
    void drawPopupMenuSectionHeaderWithOptions (juce::Graphics&, const juce::Rectangle<int>&, const juce::String&, const juce::PopupMenu::Options&) override;
    void getIdealPopupMenuItemSizeWithOptions (const juce::String& text, bool isSeparator, int standardHeight, int& width, int& height, const juce::PopupMenu::Options&) override;
    int  getPopupMenuBorderSizeWithOptions (const juce::PopupMenu::Options&) override { return 6; }
    juce::Font getPopupMenuFont() override { return getFont (FontWeight::Medium, 15.0f); }

    juce::Rectangle<int> getTooltipBounds (const juce::String&, juce::Point<int> screenPos, juce::Rectangle<int> parentArea) override;
    void drawTooltip (juce::Graphics&, const juce::String&, int width, int height) override;

    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool isOver, bool isDown) override;
    juce::Font getTextButtonFont (juce::TextButton&, int) override { return getFont (FontWeight::SemiBold, 14.0f); }

    void drawComboBox (juce::Graphics&, int width, int height, bool isDown, int buttonX, int buttonY, int buttonW, int buttonH, juce::ComboBox&) override;
    void positionComboBoxText (juce::ComboBox&, juce::Label&) override;
    void fillTextEditorBackground (juce::Graphics&, int width, int height, juce::TextEditor&) override;
    void drawTextEditorOutline (juce::Graphics&, int width, int height, juce::TextEditor&) override;

    void drawScrollbar (juce::Graphics&, juce::ScrollBar&, int x, int y, int width, int height, bool isVertical, int thumbStart, int thumbSize, bool isOver, bool isDown) override;
    int  getDefaultScrollbarWidth() override { return 10; }

    void drawAlertBox (juce::Graphics&, juce::AlertWindow&, const juce::Rectangle<int>& textArea, juce::TextLayout&) override;
    juce::Font getAlertWindowTitleFont() override { return getFont (FontWeight::Bold, 19.0f); }
    juce::Font getAlertWindowMessageFont() override { return getFont (FontWeight::Medium, 15.0f); }
    juce::Font getAlertWindowFont() override { return getFont (FontWeight::Medium, 15.0f); }

    juce::Button* createDocumentWindowButton (int type) override;
    void fillResizableWindowBackground (juce::Graphics& g, int, int, const juce::BorderSize<int>&, juce::ResizableWindow&) override { g.fillAll (colours::inkDark); }

private:
    const juce::SharedResourcePointer<Typefaces> typefaces;
};

} // namespace miguelo
