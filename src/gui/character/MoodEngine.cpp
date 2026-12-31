// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt

#include "MoodEngine.h"
#include "Shapes.h"

namespace miguelo
{
namespace
{
using shapes::mix;
using shapes::saturate;
using shapes::smooth;

constexpr float kTurn = juce::MathConstants<float>::twoPi;

/** Moves a value towards its target; time is how long it takes to get two thirds of the way. */
void follow (float& value, float target, float time, float dt)  { value = target + (value - target) * std::exp (-dt / time); }
void follow (float& value, float target, float rise, float fall, float dt) { follow (value, target, target > value ? rise : fall, dt); }

float clean (float x, float low, float high)   { return std::clamp (std::isfinite (x) ? x : 0.0f, low, high); }

//==== Springs: how each part of him moves
enum Tissue { Face, Lips, Body, Stem, Arms, Hands, Feet, Prop, Light, LightsOut, NumTissues };
struct Spring { float frequency, damping; };
constexpr Spring kSprings[NumTissues] =
{
    { 6.0f, 0.75f }, { 11.0f, 0.85f }, { 2.7f, 0.42f }, { 1.9f, 0.28f }, { 3.4f, 0.60f }, { 6.0f, 0.80f }, { 4.5f, 0.70f }, { 2.6f, 0.45f }, { 0.7f, 1.0f }, { 1.5f, 1.0f }
};

/** A pose whose values say what tissue each value belongs to. */
MigueloPose anatomy()
{
    PoseValues all;
    all.fill ((float) Face);
    auto p = toPose (all);

    p.x = p.lift = p.squash = p.lean = p.bend = p.tilt = p.turn = p.nod = p.wave = (float) Body;
    p.stem = (float) Stem;
    for (auto* arm : { &p.leftArm, &p.rightArm })
    {
        arm->handX = arm->handY = arm->elbow = arm->palm = (float) Arms;
        arm->wrist = arm->size = arm->thumb = arm->index = arm->middle = arm->pinky = arm->spread = (float) Hands;
    }
    for (auto* leg : { &p.leftLeg, &p.rightLeg }) leg->footX = leg->footUp = leg->turn = leg->knee = (float) Feet;
    p.mouthOpen = p.mouthWidth = p.mouthRound = p.teeth = p.tongue = p.clench = (float) Lips;
    p.sunglasses = p.microphone = p.nightcap = p.snoreBubble = p.vein = p.dizzyStars = p.juggling = (float) Prop;
    p.blush = p.fever = p.night = p.party = p.alarm = p.dream = (float) Light;
    return p;
}

/** One step of a damped spring, exact for any step size: x and v are relative to the target. */
struct SpringStep
{
    SpringStep() = default;
    SpringStep (Spring s, float dt)
    {
        const float omega = kTurn * s.frequency, decay = omega * s.damping, e = std::exp (-decay * dt);
        const float ringing = omega * std::sqrt (std::max (1.0e-4f, 1.0f - s.damping * s.damping));
        const float c = std::cos (ringing * dt), si = std::sin (ringing * dt) / ringing;
        xx = e * (c + decay * si);
        xv = e * si;
        vx = -e * omega * omega * si;
        vv = e * (c - decay * si);
    }
    void apply (float& x, float& v) const
    {
        const float before = x;
        x = xx * before + xv * v;
        v = vx * before + vv * v;
    }
    float xx = 1.0f, xv = 0.0f, vx = 0.0f, vv = 1.0f;
};

//==== Judgement
/** Seconds that a mood lasts at least. */
float shortest (Mood m)
{
    return isWaiting (m) ? 0.0f : m == Mood::Singing ? 0.35f : m == Mood::Surprised ? 0.95f : m == Mood::Scared ? 1.6f : 1.2f;
}

//==== Words
constexpr const char8_t* kHappyWords[]     = { u8"\u00a1Hola!", u8"Play me!", u8"Peel good!", u8"Let's jam!" };
constexpr const char8_t* kBoredWords[]     = { u8"Hmm...", u8"Hello?", u8"Tic, tac..." };
constexpr const char8_t* kSleepyWords[]    = { u8"Yaaawn" };
constexpr const char8_t* kSingingWords[]   = { u8"La la la!", u8"Do re mi!", u8"Peel good!", u8"Lo lo lo!", u8"Na na na!" };
constexpr const char8_t* kBassWords[]      = { u8"WUB", u8"BRRR", u8"\u00a1Grave!", u8"DUUUM", u8"Oof!" };
constexpr const char8_t* kHighWords[]      = { u8"Aaaah!", u8"\u00a1Bravo!", u8"Liiii!" };
constexpr const char8_t* kEuphoricWords[]  = { u8"\u00a1Temazo!", u8"Potassium!", u8"\u00a1Ol\u00e9!", u8"Wooo!" };
constexpr const char8_t* kAngryWords[]     = { u8"RAAAH!", u8"METAL!", u8"GRRR!" };
constexpr const char8_t* kDizzyWords[]     = { u8"Wooah...", u8"\u00a1Uy, uy!", u8"@_@" };
constexpr const char8_t* kDreamyWords[]    = { u8"Mmmm...", u8"Aaah...", u8"So smooth" };
constexpr const char8_t* kCoolWords[]      = { u8"Oh yeah", u8"Funky!", u8"Groovy" };
constexpr const char8_t* kSweatingWords[]  = { u8"Uf, uf!", u8"So many!", u8"\u00a1Ay!" };
constexpr const char8_t* kSurprisedWords[] = { u8"Oh!", u8"\u00a1Uy!", u8"What?!" };
constexpr const char8_t* kScaredWords[]    = { u8"Too loud!", u8"\u00a1Ay, ay!", u8"Clip!!" };
constexpr const char8_t* kTickledWords[]   = { u8"Ha ha ha!", u8"Hi hi hi!", u8"\u00a1Para!" };
constexpr const char8_t* kAnnoyedWords[]   = { u8"\u00a1Basta!", u8"Hmpf!" };

struct Vocabulary { const char8_t* const* words = nullptr; int count = 0; };
template <size_t n> constexpr Vocabulary vocabulary (const char8_t* const (&list)[n]) { return { list, (int) n }; }

Vocabulary vocabularyOf (Mood m)
{
    static constexpr Vocabulary all[] =
    {
        vocabulary (kHappyWords), vocabulary (kBoredWords), vocabulary (kSleepyWords), {},
        vocabulary (kSingingWords), vocabulary (kBassWords), vocabulary (kHighWords), vocabulary (kEuphoricWords), vocabulary (kAngryWords),
        vocabulary (kDizzyWords), vocabulary (kDreamyWords), vocabulary (kCoolWords), vocabulary (kSweatingWords),
        vocabulary (kSurprisedWords), vocabulary (kScaredWords), vocabulary (kTickledWords), vocabulary (kAnnoyedWords)
    };
    static_assert (std::size (all) == (size_t) kNumMoods);
    return all[(size_t) m];
}

constexpr float kBeats = 64.0f; // the beat counter wraps here
float wrapped (float phase, float period) { return phase - period * std::floor (phase / period); }
} // namespace

//==============================================================================
MoodEngine::MoodEngine (uint32_t seed)
{
    random.seed (seed);
    enter (Mood::Happy);
    gestureIn = 0.7f; // hello!
    position = toValues (poseFor (current, moment));
    drawn = toPose (position);
}

void MoodEngine::advance (const SoundFeatures& features, float frameTime)
{
    const float dt = clean (frameTime, 0.0f, 0.1f);
    listen (features, dt);
    if (ear.noteNow) feelNote();
    keepTime (clean (features.bpm, 40.0f, 300.0f), dt);
    chooseMood (dt);
    chooseGesture (dt);
    talk (dt);

    move (poseFor (current, moment), dt);
    drawn = toPose (position);
    turnThings (dt);
    bendWith (clean (features.pitchBend, -1.0f, 1.0f), dt);
    glance (dt);
    blink (dt);
    tremble (dt);
    drawn.squash = std::clamp (drawn.squash, -0.55f, 0.60f);
    drawn.bend = std::clamp (drawn.bend, -1.1f, 1.1f);
}

//==============================================================================
void MoodEngine::listen (const SoundFeatures& f, float dt)
{
    const float level = clean (f.level, 0.0f, 1.0f);
    ear.noteNow = f.newNotes > 0;
    ear.velocity = clean (f.lastVelocity, 0.0f, 1.0f);
    ear.silence = ear.noteNow ? 0.0f : clean (f.silentFor, 0.0f, 1.0e6f);
    ear.playing = ear.noteNow || level > 0.04f || (f.activeNotes > 0 && ear.silence < 1.5f);

    follow (ear.voice, level, 0.02f, 0.08f, dt);
    follow (ear.loudness, level, 0.10f, 0.35f, dt);
    if (level > 0.03f) // silence has no colour
    {
        follow (ear.bass, clean (f.bass, 0.0f, 1.0f), 0.16f, dt);
        follow (ear.brightness, clean (f.brightness, 0.0f, 1.0f), 0.08f, dt);
    }
    follow (ear.energy, ear.playing ? mix (level, ear.velocity, 0.65f) : 0.0f, 0.15f, 0.5f, dt);
    follow (ear.rate, clean (f.notesPerSecond, 0.0f, 60.0f), 0.12f, dt);
    follow (ear.chord, (float) std::clamp (f.heldNotes, 0, 128), 0.02f, 0.8f, dt); // stabs are chords, too
    follow (ear.wheel, clean (f.modWheel, 0.0f, 1.0f), 0.10f, dt);
    follow (ear.clipping, clean (f.clipping, 0.0f, 1.0f), 0.02f, 0.4f, dt);
    ear.distortion = clean (f.distortion, 0.0f, 1.0f);
    ear.space = clean (f.space, 0.0f, 1.0f);
    ear.load = f.activeNotes >= 6 ? clean (f.voiceLoad, 0.0f, 1.0f) : 0.0f;
    ear.holding = ear.playing && f.heldNotes > 0;
    ear.note = std::clamp (f.lastNote, 0, 127);

    ear.sinceNote = ear.noteNow ? 0.0f : ear.sinceNote + dt;
    ear.grooving = ear.playing && ear.rate > 1.4f && ear.rate < 9.6f ? ear.grooving + dt : 0.0f;
    ear.performed = std::max (0.0f, ear.performed + (ear.playing ? dt : -2.0f * dt));
}

/** Every note shakes the jelly he is made of. */
void MoodEngine::feelNote()
{
    moment.hit = std::max (moment.hit, 0.4f + 0.6f * ear.velocity);
    moment.side = -moment.side;

    const float force = (0.35f + 0.65f * ear.velocity) / (1.0f + 0.22f * ear.rate); // no hammering during arpeggios
    auto kick = toPose (velocity);
    kick.squash += 5.5f * force;
    kick.lift -= 150.0f * force;
    kick.bend += 1.1f * force * moment.side;
    kick.stem -= 2.6f * force * moment.side;
    velocity = toValues (kick);

    // The host tells the tempo but not where the beat is: notes pull it towards the nearest eighth
    const float eighth = 2.0f * moment.beat;
    moment.beat = wrapped (moment.beat - 0.12f * (eighth - std::round (eighth)), kBeats);
}

void MoodEngine::keepTime (float bpm, float dt)
{
    // His legs are short: he dances to every other beat when the music is fast
    while (bpm > 150.0f) bpm *= 0.5f;
    const float beats = dt * bpm / 60.0f;
    moment.beat = wrapped (moment.beat + beats, kBeats);
    beatsInMood += beats;

    moment.time += dt;
    moment.hit *= std::exp (-6.5f * dt);
    moment.voice = ear.voice * (1.0f - 0.7f * std::exp (-16.0f * ear.sinceNote)); // the lips close between notes: la, la
    moment.vowel = saturate ((ear.brightness - 0.15f) / 0.9f); // an open filter gets to "ah", a high note to "ee"
    moment.energy = ear.energy;
    moment.sustain = ear.holding ? smooth (0.2f, 2.4f, ear.sinceNote) : 0.0f;
    moment.variation = (int) (beatsInMood / 16.0f);
    follow (moment.dance, ear.playing ? mix (0.35f, 1.0f, smooth (0.3f, 2.2f, ear.rate)) : 0.0f, 0.5f, dt);
}

//==============================================================================
Mood MoodEngine::moodForMusic() const
{
    const float loud = ear.loudness, rate = std::max (0.1f, ear.rate);
    const float ringing = current == Mood::Dreamy ? 1.0f : ear.sinceNote / 0.8f;
    const bool deepInTheGroove = std::fmod (ear.grooving, 30.0f) > 20.0f; // now and then, without the wheel
    const bool isUsedToClipping = current == Mood::Scared ? moment.time > 3.5f : braveFor > 0.0f;

    // How well each mood fits, 1 being enough to get into it. From the most to the least remarkable: the first one wins
    const struct { Mood mood; float strength; } fits[] =
    {
        { Mood::Scared,   isUsedToClipping ? 0.0f : ear.clipping / 0.18f },
        { Mood::Sweating, ear.load / 0.92f },
        { Mood::Dizzy,    std::min (rate / 11.0f, loud / 0.05f) },
        { Mood::Angry,    std::min ({ ear.distortion / 0.40f, loud / 0.22f, ear.brightness / 0.12f }) }, // a dark rumble is no roar
        { Mood::Dreamy,   std::min ({ ear.space / 0.30f, ringing, 2.2f / rate, 0.62f / std::max (0.1f, ear.brightness) }) },
        { Mood::Euphoric, std::min (ear.chord / 4.95f + 0.25f * smooth (0.55f, 0.85f, loud), loud / 0.28f) },
        { Mood::Cool,     std::min ({ deepInTheGroove ? 1.0f : ear.wheel / 0.25f, rate / 1.1f, 9.6f / rate }) },
        { Mood::HighNote, std::min (1.0f + (float) (ear.note - 84) / 12.0f, loud / 0.10f) },
        { Mood::BassFace, std::min (ear.bass / 0.55f, loud / 0.25f) }
    };
    for (const auto& fit : fits)
        if (fit.strength >= (fit.mood == current ? 0.8f : 1.0f)) return fit.mood; // easier to stay than to begin
    return Mood::Singing;
}

Mood MoodEngine::moodForSilence() const
{
    const float quiet = std::min (ear.silence, sincePoke);
    return quiet < 8.0f ? Mood::Happy : quiet < 15.0f ? Mood::Bored : quiet < 25.0f ? Mood::Sleepy : Mood::Asleep;
}

void MoodEngine::chooseMood (float dt)
{
    sincePoke += dt;
    sinceFright += dt;
    laughFor -= dt;
    braveFor = current == Mood::Scared ? 15.0f : braveFor - dt; // one fright is funny, a nervous wreck is not
    tickles = std::max (0.0f, tickles - 0.45f * dt);
    moment.exhaustion = saturate (tickles / 6.0f);
    if ((current == Mood::Tickled && laughFor > 0.0f) || (current == Mood::Annoyed && moment.time < 3.8f)) return;

    // Any note makes him jump when he is about to fall asleep, otherwise only a loud one that he did not expect
    const bool isDozing = current == Mood::Sleepy || current == Mood::Asleep;
    const bool isUnprepared = isWaiting (current) && moment.time > 2.5f && sinceFright > 30.0f;
    if (ear.noteNow && (isDozing || (isUnprepared && ear.velocity > 0.78f)))
    {
        sinceFright = 0.0f;
        enter (Mood::Surprised);
        return;
    }

    const auto wanted = ear.playing ? moodForMusic() : moodForSilence();
    candidateFor = wanted == candidate ? candidateFor + dt : 0.0f;
    candidate = wanted;
    if (wanted == current || moment.time < shortest (current)) return;

    const float patience = isWaiting (current) || wanted == Mood::Scared ? 0.0f : isWaiting (wanted) ? 0.9f : 0.14f;
    if (candidateFor >= patience) enter (wanted);
}

void MoodEngine::enter (Mood next)
{
    current = next;
    beatsInMood = moment.time = moment.gestureTime = 0.0f;

    const bool deservesBow = next == Mood::Happy && ear.performed > 6.0f;
    moment.gesture = deservesBow ? Gesture::Bow : Gesture::None;
    gestureIn = 3.0f + 3.0f * random.next01();
    blinkIn = std::max (blinkIn, 1.2f); // let the new face be seen

    const bool isReaction = next == Mood::Surprised || next == Mood::Scared || next == Mood::Tickled || next == Mood::Annoyed;
    wordsIn = isReaction ? 0.0f : 0.5f + 0.8f * random.next01();
    if (isReaction) sinceWords += 6.0f; // cannot wait
}

//==============================================================================
void MoodEngine::tickle()
{
    sincePoke = 0.0f;
    if (current == Mood::Annoyed) return;
    tickles += 1.0f;
    laughFor = 1.5f;
    if (tickles > 6.0f)
    {
        tickles = 0.0f;
        enter (Mood::Annoyed);
    }
    else if (current != Mood::Tickled) enter (Mood::Tickled);

    auto kick = toPose (velocity);
    kick.squash += 4.0f;
    kick.bend += random.nextBipolar() < 0.0f ? -2.2f : 2.2f;
    velocity = toValues (kick);
}

void MoodEngine::lookAt (juce::Point<float> direction)
{
    interest = { clean (direction.x, -1.0f, 1.0f), clean (direction.y, -1.0f, 1.0f) };
    attention = 1.8f;
}

void MoodEngine::talk (float dt)
{
    sinceWords += dt;
    wordsIn -= dt;
    if (wordsIn > 0.0f) return;

    wordsIn = 16.0f + 16.0f * random.next01();
    const auto choice = vocabularyOf (current);
    if (choice.count == 0 || sinceWords < 9.0f) return;
    const bool isGreeting = ! std::exchange (greeted, true) && current == Mood::Happy;
    words = choice.words[isGreeting ? 0 : random.nextU32() % (uint32_t) choice.count];
    sinceWords = 0.0f;
}

const char8_t* MoodEngine::takeWords() { return std::exchange (words, nullptr); }

void MoodEngine::chooseGesture (float dt)
{
    if (current != Mood::Happy) return;
    if (moment.gesture != Gesture::None)
    {
        moment.gestureTime += dt;
        if (moment.gestureTime > gestureLength (moment.gesture)) moment.gesture = Gesture::None;
        return;
    }
    gestureIn -= dt;
    if (gestureIn > 0.0f) return;

    constexpr Gesture repertoire[] = { Gesture::LookAround, Gesture::Wave, Gesture::Whistle, Gesture::Wave, Gesture::Stretch }; // waving is what he is known for
    moment.gesture = greeted ? repertoire[random.nextU32() % std::size (repertoire)] : Gesture::Wave;
    moment.gestureTime = 0.0f;
    gestureIn = 2.5f + 3.5f * random.next01();
}

//==============================================================================
void MoodEngine::move (const MigueloPose& target, float dt)
{
    static const PoseValues tissue = toValues (anatomy());
    std::array<SpringStep, NumTissues> steps;
    std::transform (std::begin (kSprings), std::end (kSprings), steps.begin(), [dt] (Spring s) { return SpringStep (s, dt); });

    const auto goal = toValues (target);
    for (size_t i = 0; i < goal.size(); ++i)
    {
        float offset = position[i] - goal[i];
        auto kind = (size_t) tissue[i];
        if (kind == Light && offset > 0.0f) kind = LightsOut;
        steps[kind].apply (offset, velocity[i]);
        position[i] = goal[i] + offset;
    }
}

void MoodEngine::turnThings (float dt)
{
    const float speed = current == Mood::Dizzy || current == Mood::Tickled ? 4.4f : current == Mood::Sweating ? 5.2f : 2.6f;
    spin = wrapped (spin + speed * dt, 2.0f * kTurn);
    wavePhase = wrapped (wavePhase - 7.5f * dt, kTurn);
    drawn.spin = spin;
    drawn.wavePhase = wavePhase;
}

/** The pitch wheel holds him by the head; the stem swings after it. */
void MoodEngine::bendWith (float pitchWheel, float dt)
{
    follow (wheelNow, pitchWheel, 0.035f, dt);
    follow (wheelLate, wheelNow, 0.14f, dt);
    drawn.bend += 0.62f * wheelNow;
    drawn.lean += 0.10f * wheelNow;
    drawn.stem -= 0.6f * (wheelNow - wheelLate);
}

void MoodEngine::glance (float dt)
{
    wanderIn -= dt;
    if (wanderIn <= 0.0f)
    {
        const bool looksAtYou = random.next01() < 0.4f;
        wander = looksAtYou ? juce::Point<float>() : juce::Point<float> (0.65f * random.nextBipolar(), 0.35f * random.nextBipolar());
        wanderIn = 0.7f + 2.3f * random.next01();
    }
    attention -= dt;
    follow (focus, attention > 0.0f ? 1.0f : 0.0f, 0.07f, 0.35f, dt);
    follow (eyes.x, mix (wander.x, interest.x, focus), 0.04f, dt);
    follow (eyes.y, mix (wander.y, interest.y, focus), 0.04f, dt);

    const bool isBusy = current == Mood::Sweating || current == Mood::Asleep || current == Mood::Dizzy;
    const float interested = isBusy ? 0.0f : focus;
    drawn.gazeX = mix (drawn.gazeX, 0.0f, interested) + eyes.x;
    drawn.gazeY = mix (drawn.gazeY, 0.0f, interested) + eyes.y;
    drawn.turn += 0.55f * interest.x * interested;
    drawn.nod -= 0.45f * interest.y * interested;
}

void MoodEngine::blink (float dt)
{
    constexpr float length = 0.17f;
    blinkIn -= dt;
    blinkTime += dt;
    if (blinkIn <= 0.0f)
    {
        const bool twice = random.next01() < 0.2f;
        blinkTime = 0.0f;
        blinkIn = twice ? 0.3f : 1.8f + 3.2f * random.next01();
    }
    const float lid = blinkTime < length ? std::sin (0.5f * kTurn * blinkTime / length) : 0.0f;
    drawn.leftEye.lid = std::max (drawn.leftEye.lid, lid);
    drawn.rightEye.lid = std::max (drawn.rightEye.lid, lid);
}

void MoodEngine::tremble (float dt)
{
    const float target = current == Mood::Angry ? 0.5f + 0.5f * moment.energy : current == Mood::Scared ? 0.8f : current == Mood::Sweating ? 0.2f : 0.0f;
    follow (shaking, target, 0.12f, dt);
    clock = wrapped (clock + dt, kTurn); // whole multiples of the clock below, so that it may wrap
    drawn.x += 4.5f * shaking * std::sin (61.0f * clock);
    drawn.lift += 2.5f * shaking * std::sin (73.0f * clock + 1.0f);
    drawn.tilt += 0.012f * shaking * std::sin (47.0f * clock);
}

} // namespace miguelo
