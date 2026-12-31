// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt

#include "ParticleCloud.h"
#include "Shapes.h"
#include "gui/Theme.h"

namespace miguelo
{
namespace
{
constexpr size_t kMaxParticles = 40;
const juce::Colour kNoteColours[]  { colours::cream, colours::ink, colours::cream };
const juce::Colour kHeartColours[] { juce::Colour (0xffe8453c), juce::Colour (0xffff9d94), juce::Colour (0xffe8453c) };
const juce::Colour kStarColours[]  { juce::Colour (0xffffe27a), colours::cream, colours::fx };
} // namespace

void ParticleCloud::advance (const MigueloPose& pose, const MigueloAnchors& at, float dt)
{
    for (auto& p : particles)
    {
        const bool isAwake = p.shape == Doodle::Zed && pose.zzz < 0.1f;
        p.age += isAwake ? 8.0f * dt : dt;
        p.velocity = p.velocity * std::exp (-p.drag * dt) + Point (0.0f, p.gravity * dt);
        p.position += (p.velocity + Point (p.sway * std::cos (3.0f * p.age + p.phase), 0.0f)) * dt;
        p.size += p.growth * dt;
    }
    std::erase_if (particles, [] (const Particle& p) { return p.age >= p.life; });

    const float perSecond[NumKinds] = { pose.notes, pose.hearts, pose.stars, pose.zzz, pose.steam, pose.drops };
    for (int kind = 0; kind < NumKinds; ++kind)
    {
        auto& amount = due[(size_t) kind];
        amount = perSecond[kind] > 0.05f ? amount + dt * perSecond[kind] * between (0.6f, 1.4f) : 0.0f;
        if (amount < 1.0f) continue;
        amount = 0.0f;
        if (particles.size() >= kMaxParticles) continue;
        side = -side;
        particles.push_back (make (kind, at));
        particles.back().phase = between (0.0f, 6.28f);
    }
}

ParticleCloud::Particle ParticleCloud::make (int kind, const MigueloAnchors& at)
{
    switch (kind)
    {
        case Note:  return makeNote (at);
        case Heart: return makeHeart (at);
        case Star:  return makeStar (at);
        case Zed:   return makeZed (at);
        case Steam: return makeSteam (at);
        default:    return makeDrop (at);
    }
}

ParticleCloud::Particle ParticleCloud::makeNote (const MigueloAnchors& at)
{
    // Past his head where a raised hand would be in the way
    const float u = at.unit;
    const bool isHandUp = (side < 0.0f ? at.leftHand : at.rightHand).y < at.mouth.y + 30.0f * u;
    const auto velocity = isHandUp ? Point (side * between (190.0f, 240.0f), between (-420.0f, -330.0f)) : Point (side * between (250.0f, 380.0f), between (-190.0f, -110.0f));
    Particle p { random.next01() < 0.5f ? Doodle::Note : Doodle::Notes, kNoteColours[random.nextU32() % 3],
                 at.mouth + Point (side * 60.0f, -10.0f) * u, velocity * u, between (54.0f, 76.0f) * u, between (1.6f, 2.3f) };
    p.drag = 1.9f;
    p.gravity = -110.0f * u;
    p.sway = 50.0f * u;
    p.turning = 0.35f;
    p.inFront = false;
    return p;
}

ParticleCloud::Particle ParticleCloud::makeHeart (const MigueloAnchors& at)
{
    const float u = at.unit;
    Particle p { Doodle::Heart, kHeartColours[random.nextU32() % 3],
                 at.eyes + Point (side * between (130.0f, 230.0f), between (-20.0f, 130.0f)) * u, Point (0.0f, between (-130.0f, -80.0f)) * u, between (40.0f, 68.0f) * u, between (1.8f, 2.6f) };
    p.sway = 60.0f * u;
    p.turning = 0.25f;
    return p;
}

ParticleCloud::Particle ParticleCloud::makeStar (const MigueloAnchors& at)
{
    const float u = at.unit, angle = between (-2.9f, -0.25f);
    const Point direction (std::cos (angle), std::sin (angle));
    Particle p { random.next01() < 0.5f ? Doodle::Star : Doodle::Sparkle, kStarColours[random.nextU32() % 3],
                 at.eyes + direction * (90.0f * u), direction * (between (380.0f, 620.0f) * u), between (44.0f, 74.0f) * u, between (0.9f, 1.4f) };
    p.drag = 1.8f;
    p.gravity = 90.0f * u;
    p.turning = 1.4f;
    p.inFront = false;
    return p;
}

ParticleCloud::Particle ParticleCloud::makeZed (const MigueloAnchors& at)
{
    const float u = at.unit;
    Particle p { Doodle::Zed, colours::cream, at.mouth + Point (70.0f, -40.0f) * u, Point (between (45.0f, 70.0f), between (-85.0f, -65.0f)) * u, 26.0f * u, 3.4f };
    p.growth = 15.0f * u;
    p.sway = 35.0f * u;
    p.turning = 0.2f;
    return p;
}

ParticleCloud::Particle ParticleCloud::makeSteam (const MigueloAnchors& at)
{
    const float u = at.unit;
    Particle p { Doodle::Puff, colours::cream.withAlpha (0.9f),
                 at.eyes + Point (side * 84.0f, -62.0f) * u, Point (side * between (330.0f, 430.0f), between (-150.0f, -90.0f)) * u, 34.0f * u, 0.85f };
    p.drag = 3.0f;
    p.growth = 80.0f * u;
    p.turning = 0.5f;
    p.inFront = false;
    return p;
}

ParticleCloud::Particle ParticleCloud::makeDrop (const MigueloAnchors& at)
{
    const float u = at.unit;
    Particle p { Doodle::Drop, juce::Colour (0xff8fdcf5),
                 at.eyes + Point (side * 78.0f, -70.0f) * u, Point (side * between (130.0f, 230.0f), between (-330.0f, -230.0f)) * u, between (28.0f, 40.0f) * u, 0.85f };
    p.gravity = 900.0f * u;
    return p;
}

void ParticleCloud::draw (juce::Graphics& g, bool inFrontOfHim) const
{
    using shapes::smooth;
    for (const auto& p : particles)
    {
        if (p.inFront != inFrontOfHim) continue;
        const float grown = smooth (0.0f, 0.22f, p.age), fading = 1.0f - smooth (0.65f, 1.0f, p.age / p.life);
        const bool isFalling = p.shape == Doodle::Drop;
        const float angle = isFalling ? std::atan2 (-p.velocity.x, p.velocity.y) * 0.5f : p.turning * std::sin (2.2f * p.age + p.phase);
        juce::Path path;
        addDoodle (path, p.shape, juce::AffineTransform::scale (p.size * grown).rotated (angle).translated (p.position));
        g.setColour (p.colour.withMultipliedAlpha (fading));
        g.fillPath (path);
    }
}

} // namespace miguelo
