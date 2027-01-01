// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt

#include "Theme.h"

#include <MigueloAssets.h>

namespace miguelo
{
Typefaces::Typefaces()
    : medium   (juce::Typeface::createSystemTypefaceFor (MigueloAssets::FredokaMedium_ttf, MigueloAssets::FredokaMedium_ttfSize)),
      semiBold (juce::Typeface::createSystemTypefaceFor (MigueloAssets::FredokaSemiBold_ttf, MigueloAssets::FredokaSemiBold_ttfSize)),
      bold     (juce::Typeface::createSystemTypefaceFor (MigueloAssets::FredokaBold_ttf, MigueloAssets::FredokaBold_ttfSize)),
      logo     (juce::Typeface::createSystemTypefaceFor (MigueloAssets::LilitaOneRegular_ttf, MigueloAssets::LilitaOneRegular_ttfSize))
{
}

juce::Font getFont (FontWeight weight, float height)
{
    const juce::SharedResourcePointer<Typefaces> faces;
    const auto& face = weight == FontWeight::Medium ? faces->medium
                     : weight == FontWeight::SemiBold ? faces->semiBold
                     : weight == FontWeight::Bold ? faces->bold : faces->logo;
    return juce::Font (juce::FontOptions (face).withHeight (juce::jmax (1.0f, height))); // a window can shrink to nothing
}

void drawLabel (juce::Graphics& g, const juce::String& text, juce::Rectangle<float> area, FontWeight weight, float height,
                juce::Colour colour, juce::Justification justification)
{
    g.setColour (colour);
    g.setFont (getFont (weight, height));
    g.drawFittedText (text, area.toNearestInt(), justification, 1, 0.75f);
}

void drawPanel (juce::Graphics& g, juce::Rectangle<float> r)
{
    constexpr float corner = 13.0f;
    // A soft ground shadow lifts the module off the peel
    g.setColour (colours::bananaDeep.withAlpha (0.55f));
    g.fillRoundedRectangle (r.translated (0.0f, 2.5f), corner);
    g.setGradientFill ({ colours::ink.brighter (0.07f), 0.0f, r.getY(), colours::ink.darker (0.08f), 0.0f, r.getBottom(), false });
    g.fillRoundedRectangle (r, corner);
    g.setColour (juce::Colours::white.withAlpha (0.07f));
    g.drawRoundedRectangle (r.reduced (0.75f), corner - 0.75f, 1.0f);
}

void drawWell (juce::Graphics& g, juce::Rectangle<float> r, float corner)
{
    g.setColour (colours::inkDark);
    g.fillRoundedRectangle (r, corner);
    g.setColour (juce::Colours::black.withAlpha (0.35f));
    g.drawRoundedRectangle (r.reduced (0.5f), corner, 1.0f);
}

juce::Rectangle<float> getTitlePill (const juce::String& text, juce::Point<float> topLeft, float height)
{
    return { topLeft.x, topLeft.y, juce::GlyphArrangement::getStringWidth (getFont (FontWeight::Logo, height * 0.78f), text) + height * 0.95f, height };
}

juce::Rectangle<float> drawTitlePill (juce::Graphics& g, const juce::String& text, juce::Point<float> topLeft, juce::Colour accent, float height)
{
    const auto r = getTitlePill (text, topLeft, height);
    g.setColour (accent);
    g.fillRoundedRectangle (r, height * 0.5f);
    g.setColour (colours::ink);
    g.setFont (getFont (FontWeight::Logo, height * 0.78f));
    g.drawText (text, r.translated (0.0f, -0.5f), juce::Justification::centred, false);
    return r;
}

void drawPadlock (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour colour)
{
    const auto body = r.removeFromBottom (0.58f * r.getHeight());
    const float line = juce::jmax (1.0f, 0.17f * r.getWidth()), radius = 0.5f * (0.76f * r.getWidth() - line);
    juce::Path shackle;
    shackle.addCentredArc (r.getCentreX(), r.getY() + 0.5f * line + radius, radius, radius, 0.0f, -juce::MathConstants<float>::halfPi, juce::MathConstants<float>::halfPi, true);
    shackle.lineTo (r.getCentreX() + radius, body.getY() + 0.5f);
    shackle.startNewSubPath (r.getCentreX() - radius, r.getY() + 0.5f * line + radius);
    shackle.lineTo (r.getCentreX() - radius, body.getY() + 0.5f);
    g.setColour (colour);
    g.strokePath (shackle, juce::PathStrokeType (line));
    g.fillRoundedRectangle (body, 0.16f * r.getWidth());
}

void drawBananaSlice (juce::Graphics& g, juce::Point<float> c, float radius, float angle, float brightness)
{
    auto disc = [&] (float r) { return juce::Rectangle<float> (2.0f * r, 2.0f * r).withCentre (c); };
    auto lit = [brightness] (juce::Colour col) { return col.withMultipliedBrightness (brightness); };

    g.setColour (juce::Colours::black.withAlpha (0.35f));
    g.fillEllipse (disc (radius).translated (0.0f, radius * 0.10f));

    // Peel, lit from the upper left like Miguelo
    g.setGradientFill ({ lit (colours::bananaLight), c.x - radius * 0.7f, c.y - radius * 0.7f,
                         lit (colours::bananaDeep), c.x + radius * 0.8f, c.y + radius * 0.9f, false });
    g.fillEllipse (disc (radius));

    // Flesh
    const float flesh = radius * 0.80f;
    g.setGradientFill ({ lit (juce::Colour (0xfffffbea)), c.x, c.y, lit (juce::Colour (0xffffeaa6)), c.x + flesh, c.y, true });
    g.fillEllipse (disc (flesh));

    const auto turn = juce::AffineTransform::rotation (angle).translated (c.x, c.y);

    // Core: three soft lobes with a seed each, one of them hidden under the pointer
    juce::Path lobes, seeds;
    for (int i = 0; i < 3; ++i)
    {
        const auto third = juce::AffineTransform::rotation (juce::MathConstants<float>::twoPi * ((float) i + 0.5f) / 3.0f);
        juce::Path lobe, seed;
        lobe.addEllipse (-radius * 0.17f, -radius * 0.50f, radius * 0.34f, radius * 0.50f);
        seed.addEllipse (-radius * 0.052f, -radius * 0.40f, radius * 0.104f, radius * 0.20f);
        lobes.addPath (lobe, third);
        seeds.addPath (seed, third);
    }
    g.setColour (lit (juce::Colour (0xfffff3c9)));
    g.fillPath (lobes, turn);
    if (radius > 11.0f)
    {
        g.setColour (lit (juce::Colour (0xffa9803f)));
        g.fillPath (seeds, turn);
    }

    // Pointer
    juce::Path pointer;
    const float w = juce::jmax (2.2f, radius * 0.15f);
    pointer.addRoundedRectangle (-w * 0.5f, -radius * 0.93f, w, radius * 0.62f, w * 0.5f);
    g.setColour (colours::ink);
    g.fillPath (pointer, turn);
}

//==============================================================================
MigueloLookAndFeel::MigueloLookAndFeel()
    : LookAndFeel_V4 (ColourScheme (colours::ink, colours::inkDark, colours::ink,           // windows, widgets, menus
                                    colours::inkLine, colours::cream, colours::banana,      // outlines, text, fills
                                    colours::ink, colours::banana, colours::cream))         // highlighted text, highlights, text of menus
{
    setColour (juce::TextEditor::highlightedTextColourId, colours::cream);
    setColour (juce::TextEditor::focusedOutlineColourId, colours::banana);
    setColour (juce::TextButton::buttonColourId, colours::inkLight);
    setColour (juce::ComboBox::arrowColourId, colours::banana);
}

juce::Typeface::Ptr MigueloLookAndFeel::getTypefaceForFont (const juce::Font& f)
{
    // Stock widgets ask for the generic sans-serif: give them ours
    if (f.getTypefaceName() == juce::Font::getDefaultSansSerifFontName())
        return getFont (f.isBold() ? FontWeight::Bold : FontWeight::Medium, f.getHeight()).getTypefacePtr();
    return LookAndFeel_V4::getTypefaceForFont (f);
}

void MigueloLookAndFeel::drawPopupMenuBackgroundWithOptions (juce::Graphics& g, int width, int height, const juce::PopupMenu::Options&)
{
    g.fillAll (colours::ink);
    g.setColour (colours::banana);
    g.drawRect (0, 0, width, height, 2);
}

void MigueloLookAndFeel::getIdealPopupMenuItemSizeWithOptions (const juce::String& text, bool isSeparator, int, int& width, int& height, const juce::PopupMenu::Options& options)
{
    const auto scale = options.getStandardItemHeight() > 0 ? (float) options.getStandardItemHeight() / 24.0f : 1.0f;
    height = juce::roundToInt ((isSeparator ? 9.0f : 24.0f) * scale);
    width = isSeparator ? 40 : juce::roundToInt (juce::GlyphArrangement::getStringWidth (getPopupMenuFont().withHeight (15.0f * scale), text) + 46.0f * scale);
}

void MigueloLookAndFeel::drawPopupMenuItemWithOptions (juce::Graphics& g, const juce::Rectangle<int>& area, bool isHighlighted, const juce::PopupMenu::Item& item, const juce::PopupMenu::Options&)
{
    auto r = area.toFloat().reduced (4.0f, 1.0f);
    if (item.isSeparator)
    {
        g.setColour (colours::inkLine);
        g.fillRect (r.withSizeKeepingCentre (r.getWidth() - 12.0f, 1.0f));
        return;
    }

    const float h = r.getHeight() * 0.68f;
    const bool active = isHighlighted && item.isEnabled;
    if (active)
    {
        g.setColour (colours::banana);
        g.fillRoundedRectangle (r, 6.0f);
    }
    const auto colour = active ? colours::ink : (item.isEnabled ? (item.colour.isTransparent() ? colours::cream : item.colour) : colours::inkLine);
    g.setColour (colour);

    if (item.isTicked)
        g.fillEllipse (juce::Rectangle<float> (h * 0.42f, h * 0.42f).withCentre ({ r.getX() + 10.0f, r.getCentreY() }));
    if (item.subMenu != nullptr)
    {
        juce::Path arrow;
        const float a = h * 0.28f;
        arrow.addTriangle (0.0f, -a, a, 0.0f, 0.0f, a);
        g.fillPath (arrow, juce::AffineTransform::translation (r.getRight() - 14.0f, r.getCentreY()));
    }

    g.setFont (getFont (FontWeight::Medium, h));
    auto textArea = r.withTrimmedLeft (20.0f).withTrimmedRight (10.0f);
    g.drawFittedText (item.text, textArea.toNearestInt(), juce::Justification::centredLeft, 1);
    if (item.shortcutKeyDescription.isNotEmpty())
    {
        g.setColour (active ? colours::ink.withAlpha (0.7f) : colours::creamDim);
        g.setFont (getFont (FontWeight::Medium, h * 0.85f));
        g.drawText (item.shortcutKeyDescription, textArea, juce::Justification::centredRight, true);
    }
}

void MigueloLookAndFeel::drawPopupMenuSectionHeaderWithOptions (juce::Graphics& g, const juce::Rectangle<int>& area, const juce::String& name, const juce::PopupMenu::Options&)
{
    miguelo::drawLabel (g, name, area.toFloat().withTrimmedLeft (12.0f), FontWeight::Bold, (float) area.getHeight() * 0.6f, colours::banana, juce::Justification::centredLeft);
}

//==============================================================================
namespace
{
juce::TextLayout layoutTooltip (const juce::String& text, float maxWidth)
{
    juce::AttributedString s;
    s.setJustification (juce::Justification::centredLeft);
    s.append (text, getFont (FontWeight::Medium, 14.0f), colours::ink);
    juce::TextLayout layout;
    layout.createLayoutWithBalancedLineLengths (s, maxWidth);
    return layout;
}
} // namespace

juce::Rectangle<int> MigueloLookAndFeel::getTooltipBounds (const juce::String& text, juce::Point<int> pos, juce::Rectangle<int> parentArea)
{
    const auto layout = layoutTooltip (text, 320.0f);
    const int w = (int) std::ceil (layout.getWidth()) + 18, h = (int) std::ceil (layout.getHeight()) + 12;
    return juce::Rectangle<int> (pos.x > parentArea.getCentreX() ? pos.x - (w + 12) : pos.x + 18,
                                 pos.y > parentArea.getCentreY() ? pos.y - (h + 8) : pos.y + 14, w, h).constrainedWithin (parentArea);
}

void MigueloLookAndFeel::drawTooltip (juce::Graphics& g, const juce::String& text, int width, int height)
{
    g.fillAll (colours::cream);
    g.setColour (colours::ink);
    g.drawRect (0, 0, width, height, 2);
    layoutTooltip (text, (float) width - 18.0f).draw (g, juce::Rectangle<int> (width, height).toFloat().reduced (9.0f, 6.0f));
}

void MigueloLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour& colour, bool isOver, bool isDown)
{
    const auto r = b.getLocalBounds().toFloat().reduced (1.0f);
    g.setColour (isDown ? colour.darker (0.2f) : isOver ? colour.brighter (0.12f) : colour);
    g.fillRoundedRectangle (r, juce::jmin (9.0f, r.getHeight() * 0.5f));
}

void MigueloLookAndFeel::drawComboBox (juce::Graphics& g, int width, int height, bool, int, int, int, int, juce::ComboBox& box)
{
    const auto r = juce::Rectangle<int> (width, height).toFloat();
    g.setColour (box.findColour (juce::ComboBox::backgroundColourId));
    g.fillRoundedRectangle (r, 7.0f);
    const bool hot = box.isMouseOver (true) || box.isPopupActive() || box.hasKeyboardFocus (true);
    g.setColour (box.findColour (hot ? juce::ComboBox::arrowColourId : juce::ComboBox::outlineColourId));
    g.drawRoundedRectangle (r.reduced (0.75f), 7.0f, 1.5f);

    juce::Path arrow;
    arrow.addTriangle (-4.5f, -2.5f, 4.5f, -2.5f, 0.0f, 3.5f);
    g.setColour (box.findColour (juce::ComboBox::arrowColourId));
    g.fillPath (arrow, juce::AffineTransform::translation (r.getRight() - 15.0f, r.getCentreY()));
}

void MigueloLookAndFeel::positionComboBoxText (juce::ComboBox& box, juce::Label& label)
{
    label.setBounds (box.getLocalBounds().withTrimmedLeft (5).withTrimmedRight (24));
    label.setFont (getFont (FontWeight::SemiBold, 15.0f));
}

void MigueloLookAndFeel::fillTextEditorBackground (juce::Graphics& g, int width, int height, juce::TextEditor& t)
{
    g.setColour (t.findColour (juce::TextEditor::backgroundColourId));
    g.fillRoundedRectangle (juce::Rectangle<int> (width, height).toFloat(), 7.0f);
}

void MigueloLookAndFeel::drawTextEditorOutline (juce::Graphics& g, int width, int height, juce::TextEditor& t)
{
    if (t.findParentComponentOfClass<juce::ComboBox>() != nullptr) return; // it has one
    g.setColour (t.findColour (t.hasKeyboardFocus (true) ? juce::TextEditor::focusedOutlineColourId : juce::TextEditor::outlineColourId));
    g.drawRoundedRectangle (juce::Rectangle<int> (width, height).toFloat().reduced (0.75f), 7.0f, 1.5f);
}

void MigueloLookAndFeel::drawScrollbar (juce::Graphics& g, juce::ScrollBar&, int x, int y, int width, int height, bool isVertical, int thumbStart, int thumbSize, bool isOver, bool isDown)
{
    const auto thumb = isVertical ? juce::Rectangle<int> (x, thumbStart, width, thumbSize) : juce::Rectangle<int> (thumbStart, y, thumbSize, height);
    g.setColour (isDown || isOver ? colours::banana : colours::inkLine);
    g.fillRoundedRectangle (thumb.toFloat().reduced (2.0f), 3.0f);
}

void MigueloLookAndFeel::drawAlertBox (juce::Graphics& g, juce::AlertWindow& w, const juce::Rectangle<int>& textArea, juce::TextLayout& layout)
{
    g.fillAll (colours::ink);
    g.setColour (colours::banana);
    g.drawRect (w.getLocalBounds(), 3);
    layout.draw (g, textArea.toFloat());
}

juce::Button* MigueloLookAndFeel::createDocumentWindowButton (int type)
{
    if (type == juce::DocumentWindow::maximiseButton) return LookAndFeel_V4::createDocumentWindowButton (type); // the app has none
    const bool closes = type == juce::DocumentWindow::closeButton;
    juce::Path shape;
    shape.addLineSegment ({ 0.0f, 0.0f, 1.0f, closes ? 1.0f : 0.0f }, 0.17f);
    if (closes) shape.addLineSegment ({ 1.0f, 0.0f, 0.0f, 1.0f }, 0.17f);

    auto button = std::make_unique<juce::ShapeButton> (closes ? "Close" : "Minimise", colours::cream, colours::banana, colours::bananaDeep);
    button->setShape (shape, false, true, false);
    button->setBorderSize (juce::BorderSize<int> (8, 10, 8, 10));
    return button.release();
}

} // namespace miguelo
