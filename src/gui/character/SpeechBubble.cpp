// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt

#include "SpeechBubble.h"
#include "gui/Theme.h"

namespace miguelo
{

void SpeechBubble::show (const juce::String& words, float seconds)
{
    if (words.isEmpty()) return;
    text = words;
    remaining = std::clamp (seconds, 0.3f, 10.0f);
    size = std::min (size, 0.35f);
    velocity = 0.0f;
}

void SpeechBubble::advance (float dt)
{
    remaining = std::max (0.0f, remaining - dt);
    if (remaining <= 0.0f)
    {
        size *= std::exp (-18.0f * dt);
        velocity = 0.0f;
        return;
    }
    constexpr float stiffness = 420.0f, friction = 20.0f, step = 1.0f / 240.0f;
    for (float left = dt; left > 0.0f; left -= step)
    {
        const float h = std::min (left, step);
        velocity += h * (stiffness * (1.0f - size) - friction * velocity);
        size += h * velocity;
    }
}

void SpeechBubble::draw (juce::Graphics& g, const StageLayout& s, const MigueloAnchors& him) const
{
    using shapes::Point;
    if (! isVisible()) return;

    const float left = std::max (s.centre.x + 105.0f * s.unit, him.stem.x + 45.0f * s.unit), room = s.bounds.getRight() - left;
    float height = std::clamp (0.074f * s.bounds.getHeight(), 13.0f, 60.0f);
    float width = juce::GlyphArrangement::getStringWidth (getFont (FontWeight::Bold, height), text) + 1.3f * height;
    const float squeeze = std::min (1.0f, 0.94f * room / width);
    height *= squeeze;
    width = std::max (width * squeeze, 2.3f * height);

    const auto margin = 0.03f * s.bounds.getHeight();
    const Point centre (std::min (left + 0.62f * width, s.bounds.getRight() - margin - 0.5f * width), s.bounds.getY() + margin + 1.05f * height);
    const auto balloon = juce::Rectangle<float> (width, 1.75f * height).withCentre (centre);

    // The tail leaves from the lower left and points at his mouth
    const Point root (balloon.getX() + 0.28f * width, balloon.getBottom() - 0.35f * height);
    const auto towards = him.mouth - root;
    const float distance = std::max (1.0f, std::hypot (towards.x, towards.y));
    const auto direction = towards / distance, across = Point (-direction.y, direction.x) * (0.34f * height);
    const auto tip = root + direction * std::min (0.55f * distance, 2.0f * height);

    juce::Path shape;
    shape.addRoundedRectangle (balloon, 0.80f * height);
    shape.startNewSubPath (root - across);
    shape.quadraticTo (root + direction * (0.8f * height) - across * 0.3f, tip);
    shape.quadraticTo (root + direction * (0.8f * height) + across * 1.2f, root + across * 1.6f);
    shape.closeSubPath();

    juce::Graphics::ScopedSaveState state (g);
    g.addTransform (juce::AffineTransform::scale (size, size, tip.x, tip.y).rotated (0.10f * (1.0f - size), tip.x, tip.y));
    g.setColour (colours::ink.withAlpha (0.22f));
    g.fillPath (shape, juce::AffineTransform::translation (0.10f * height, 0.14f * height));
    g.setColour (colours::cream);
    g.fillPath (shape);
    drawLabel (g, text, balloon.translated (0.0f, -0.02f * height), FontWeight::Bold, height, colours::ink);
}

} // namespace miguelo
