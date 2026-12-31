// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt
// Miguelo Synth — the choreography: what Miguelo does in each mood, as a function of time and music.
#pragma once

#include "MigueloPose.h"

namespace miguelo
{

enum class Mood
{
    Happy, Bored, Sleepy, Asleep,                                                    // silence, for longer and longer
    Singing, BassFace, HighNote, Euphoric, Angry, Dizzy, Dreamy, Cool, Sweating,     // music
    Surprised, Scared, Tickled, Annoyed,                                             // events
    Count
};
constexpr int kNumMoods = (int) Mood::Count;
/** The moods of somebody who waits for the next note. */
constexpr bool isWaiting (Mood m)   { return m == Mood::Happy || m == Mood::Bored || m == Mood::Sleepy || m == Mood::Asleep; }

const char* moodName (Mood);

/** Small things he does while waiting. */
enum class Gesture { None, Wave, Bow, LookAround, Whistle, Stretch, Count };

/** Everything a pose may depend on. All values are smooth already. */
struct Moment
{
    float time = 0.0f;          // seconds in this mood
    float beat = 0.0f;          // position in beats
    float dance = 0.0f;         // 0..1, how much he moves to the beat
    float voice = 0.0f;         // 0..1, loudness, quick enough for lip sync
    float vowel = 0.5f;         // 0 dark "oo" .. 1 bright "ee"
    float energy = 0.0f;        // 0..1, how vigorously he is being played
    float hit = 0.0f;           // 1 at every note-on, then fading
    float side = 1.0f;          // -1 or 1, alternates with the notes
    float sustain = 0.0f;       // 0..1, how long the last note has been ringing
    float exhaustion = 0.0f;    // 0..1, repeated tickling
    int   variation = 0;        // changes every few bars, to keep long passages interesting
    Gesture gesture = Gesture::None;
    float gestureTime = 0.0f;   // seconds since it began
};

float gestureLength (Gesture);
MigueloPose poseFor (Mood, const Moment&);

} // namespace miguelo
