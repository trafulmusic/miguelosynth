// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt
// Miguelo Synth — notes, hearts, stars, zZz, steam and sweat flying around Miguelo.
#pragma once

#include "MigueloPainter.h"
#include "engine/Types.h"

#include <vector>

namespace miguelo
{

class ParticleCloud
{
public:
    /** The pose says how many of each kind come out per second, the anchors where. */
    void advance (const MigueloPose&, const MigueloAnchors&, float dt);
    void draw (juce::Graphics&, bool inFrontOfHim) const;
    void clear()            { particles.clear(); }
    bool isEmpty() const    { return particles.empty(); }

private:
    using Point = juce::Point<float>;
    struct Particle
    {
        Doodle shape;
        juce::Colour colour;
        Point position, velocity;       // in pixels and pixels per second
        float size, life;
        float gravity = 0.0f, drag = 0.0f, growth = 0.0f, sway = 0.0f, turning = 0.0f;
        bool inFront = true;
        float age = 0.0f, phase = 0.0f;
    };

    enum Kind { Note, Heart, Star, Zed, Steam, Drop, NumKinds };
    Particle make (int kind, const MigueloAnchors&);
    Particle makeNote (const MigueloAnchors&);
    Particle makeHeart (const MigueloAnchors&);
    Particle makeStar (const MigueloAnchors&);
    Particle makeZed (const MigueloAnchors&);
    Particle makeSteam (const MigueloAnchors&);
    Particle makeDrop (const MigueloAnchors&);
    float between (float low, float high)   { return low + (high - low) * random.next01(); }

    std::vector<Particle> particles;
    std::array<float, NumKinds> due {}; // fractions of particles
    float side = 1.0f;                  // alternates
    Rng random;
};

} // namespace miguelo
