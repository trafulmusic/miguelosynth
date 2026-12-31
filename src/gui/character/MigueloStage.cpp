// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt

#include "MigueloStage.h"

namespace miguelo
{
namespace
{
constexpr float kWordsTime = 1.6f; // seconds that something he says can be read
}

MigueloStage::MigueloStage()
{
    setTitle ("Miguelo");
    setRepaintsOnMouseActivity (false);
}

MigueloStage::~MigueloStage() = default;

//==============================================================================
void MigueloStage::advance (const SoundFeatures& features, float frameTime)
{
    const float dt = std::isfinite (frameTime) ? std::clamp (frameTime, 0.0f, 0.1f) : 0.0f;
    watchMouse();
    engine.advance (features, dt);
    if (const auto* words = engine.takeWords()) bubble.show (juce::String (words), kWordsTime);
    bubble.advance (dt);
    particles.advance (engine.pose(), locateMiguelo (layout.sheet, engine.pose()), dt);

    const float target = std::isfinite (features.level) ? std::clamp (features.level, 0.0f, 1.0f) : 0.0f;
    level = target + (level - target) * std::exp (-dt * (target > level ? 40.0f : 9.0f));
    if (target > 0.02f) wave = features.scope;

    sinceDrawn += dt;
    if (! needsPainting()) return;
    drawn = engine.pose();
    isDrawn = true;
    sinceDrawn = 0.0f;
    repaint();
}

bool MigueloStage::needsPainting() const
{
    if (! isDrawn || level > 0.004f) return true;
    if (isWaiting (engine.mood()) && sinceDrawn < 0.025f) return false; // 30 frames per second will do while nobody plays
    return bubble.isVisible() || ! particles.isEmpty() || hasMoved();
}

/** Whether the difference to the picture on screen can be seen. */
bool MigueloStage::hasMoved() const
{
    const auto now = locateMiguelo (layout.sheet, engine.pose()), before = locateMiguelo (layout.sheet, drawn);
    auto apart = [] (juce::Point<float> a, juce::Point<float> b) { return std::max (std::fabs (a.x - b.x), std::fabs (a.y - b.y)); };
    if (std::max ({ apart (now.eyes, before.eyes), apart (now.stem, before.stem), apart (now.belly, before.belly),
                    apart (now.leftHand, before.leftHand), apart (now.rightHand, before.rightHand) }) > 0.12f) return true;

    // Everything else is an amount from 0 to 1 or so, or a position that was compared above; the running phases do not count
    auto a = engine.pose(), b = drawn;
    a.spin = b.spin = a.wavePhase = b.wavePhase = 0.0f;
    const auto x = toValues (a), y = toValues (b);
    return ! std::equal (x.begin(), x.end(), y.begin(), [] (float p, float q) { return std::fabs (p - q) < 0.02f * std::max (1.0f, std::fabs (q)); });
}

void MigueloStage::lookAt (juce::Point<float> where)
{
    const auto way = where - locateMiguelo (layout.sheet, engine.pose()).eyes;
    engine.lookAt (way / std::max ({ 1.0f, 260.0f * layout.unit, std::hypot (way.x, way.y) }));
}

/** His eyes follow the mouse wherever it moves in the window of the plugin. */
void MigueloStage::watchMouse()
{
    if (! isShowing()) return;
    const auto mouse = getMouseXYRelative();
    if (mouse == lastMouse) return;
    lastMouse = mouse;
    const auto* window = getTopLevelComponent();
    if (window->getLocalBounds().contains (window->getLocalPoint (this, mouse))) lookAt (mouse.toFloat());
}

void MigueloStage::say (const juce::String& text)
{
    engine.wakeUp();
    bubble.show (text, kWordsTime);
}

//==============================================================================
void MigueloStage::resized()
{
    layout = StageLayout (getLocalBounds().toFloat());
    particles.clear();
    isDrawn = false;
}

void MigueloStage::paint (juce::Graphics& g)
{
    juce::Path frame;
    frame.addRoundedRectangle (layout.bounds, kStageCorner);
    g.reduceClipRegion (frame);

    backdrop.draw (g, layout, drawn);
    drawStageLights (g, layout, drawn, level);
    drawSoundString (g, layout, wave.data(), (int) wave.size(), level);
    particles.draw (g, false);
    drawMiguelo (g, layout.sheet, drawn);
    particles.draw (g, true);
    bubble.draw (g, layout, locateMiguelo (layout.sheet, drawn));
}

//==============================================================================
bool MigueloStage::isOnHim (juce::Point<float> p) const
{
    const auto onSheet = (p - layout.sheet.getPosition()) / layout.unit;
    return juce::Rectangle<float> (215.0f, 40.0f, 335.0f, 670.0f).contains (onSheet);
}

void MigueloStage::mouseMove (const juce::MouseEvent& e)
{
    setMouseCursor (isOnHim (e.position) ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
}

void MigueloStage::mouseDown (const juce::MouseEvent& e)
{
    if (isOnHim (e.position)) engine.tickle();
    else lookAt (e.position);
}

} // namespace miguelo
