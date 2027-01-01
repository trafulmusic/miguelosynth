// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt
// Miguelo Synth — the complete polyphonic engine: MIDI in, stereo audio out. No JUCE, no allocation
// or locks after prepare().
//
//   keys -> arpeggiator -> voices (oversampled) -> bus -> decimator
//        -> Distortion -> Phaser -> Chorus -> EQ -> Reverb -> Delay -> Compressor -> Main Volume
#pragma once

#include "Arpeggiator.h"
#include "Decimator.h"
#include "Params.h"
#include "Telemetry.h"
#include "Voice.h"
#include "fx/Chorus.h"
#include "fx/Compressor.h"
#include "fx/Distortion.h"
#include "fx/Equalizer.h"
#include "fx/Phaser.h"
#include "fx/Reverb.h"
#include "fx/StereoDelay.h"

#include <array>
#include <atomic>

namespace miguelo
{

class Engine
{
public:
    /** Allocates everything. Not real-time safe. */
    void prepare (double sampleRate, int maxBlockSize);
    /** Silences everything immediately (transport jump, host reset). Real-time safe. */
    void reset();

    //==== Call before each process(), audio thread
    /** Copies kNumParams real values. While notes sound, continuous values glide there in a few ms. One that goes on
        moving from block to block takes the whole time until the next call, also without a note: there may be a tail,
        and automation is a line, not a staircase. */
    void setParams (const float* values, int samplesToNext = 0);
    /** The same values between two calls of process(), when only this one is new. It goes there in a straight line of knob positions, in
        so many samples. A line that is steeper than the whole knob in the time of a glide is a jump: it glides, and not towards its end but
        towards wherever the lines after it are meanwhile. Lists and switches change at once. */
    void moveParam (const float* values, int index, int samples);
    /** Any thread: somebody is about to make the connection with this amount by hand. It will come in from nothing, as nobody has heard yet
        what was left in the amount, and nobody should on the way. What a song does with lists and amounts goes on as it always has. */
    void bringIn (int amountParam) noexcept;
    static constexpr float kGlideSeconds = 0.012f; // of a value that jumps while a note sounds
    void setTransport (const Transport&);
    /** Ultra quality whatever the patch says, from the next setParams() on: a host that writes a file has all the time in the world. */
    void forceUltra (bool shouldBe) { alwaysUltra = shouldBe; }

    //==== MIDI, applied at the start of the next process() call
    void noteOn (int note, float velocity01);
    void noteOff (int note);
    void pitchBend (float bipolar);        // -1..1
    void modWheel (float value01);
    void aftertouch (float value01);
    void expression (float value01);
    void sustainPedal (bool down);
    void allNotesOff();                    // release
    void allSoundOff();                    // everything ends, effect tails included; the next note starts afresh

    /** Renders n samples, replacing the buffers. Any n >= 0; split at MIDI events for sample accuracy. */
    void process (float* left, float* right, int n);

    Telemetry& telemetry() { return telem; }

    /** Seconds the sound can last after the last note-off with the current settings. */
    double tailSeconds() const;

private:
    static constexpr int kChunk = 64;                   // effect block size

    //==== Parameters
    void applyQuality (int quality);
    bool startLine (int index, float value, int samples);
    void startGliding (int index);
    void smoothParams (int n);
    void decodeParams();

    //==== Notes that make sound (after the arpeggiator)
    void startNote (int note, float velocity);
    void stopNote (int note);
    void releaseAllNotes();
    Voice* newestVoice();
    Voice& allocateVoice (int polyphony);

    //==== Rendering
    void renderNotes (float* left, float* right, int n);
    void renderControlBlock (float* left, float* right, int n);
    void updateGlobalModulation (int n);
    void processEffects (float* left, float* right, int n);
    float delayTimeMs (DelayParam division, DelayParam ms) const;
    void publishTelemetry (const float* left, const float* right, int n);
    Transport transportNow() const;

    double sampleRate = 44100.0;
    int oversampling = 2;
    int activeQuality = -1;
    bool alwaysUltra = false;

    std::array<float, (size_t) kNumParams> p {}, target {};   // p glides towards target
    std::array<int, (size_t) kNumParams> gliding {};          // indices of the values on the move
    int numGliding = 0;
    std::array<float, (size_t) kNumParams> glideLeft {};      // samples until they arrive, or are on their line
    std::array<float, (size_t) kNumParams> line {};           // moveParam(): the knob position that p follows
    std::array<int, (size_t) kNumParams> lineLeft {};         // samples until the line is at its target, 0 = there is none
    std::array<bool, (size_t) kNumParams> moved {};           // at the start of the last block
    bool snapParams = true;
    std::atomic<uint32_t> connectionsToCome { 0 };            // bringIn(): a bit for each
    PatchSettings patch;
    ArpSettings arpSettings;

    Transport transport;                                      // at the last setTransport()
    double samplesSinceTransport = 0.0;

    std::array<Voice, (size_t) (2 * kMaxVoices)> voices;      // the spare half lets stolen notes fade out
    uint64_t noteCounter = 0;
    float lastNotePitch = -1.0f;                              // where a glide starts, -1 = no note yet

    struct Key { int note = 0; float velocity = 0.0f; };
    std::array<Key, 128> keys {};                             // sounding keys, oldest first (mono legato stack)
    int numKeys = 0;
    bool sustainDown = false;
    std::array<bool, 128> sustained {};                       // released while the pedal was down

    GlobalModulation global;
    std::array<Lfo, 2> sharedLfo;                             // Mono and Free triggers
    ModSources lastSources {};                                // of the newest note, also after it ended
    ModFrame globalMods;                                      // for the effects and the shared LFOs

    Arpeggiator arp;
    std::array<ArpEvent, (size_t) Arpeggiator::kMaxEvents> arpEvents;

    Decimator decimator;
    std::array<float, (size_t) kMaxInternalBlock> busL {}, busR {};
    Distortion distortion;
    Phaser phaser;
    Chorus chorus;
    Equalizer equalizer;
    Reverb reverb;
    StereoDelay delay;
    Compressor compressor;
    Smoother mainVolume, cut;                                 // cut: 1 to 0 after "all sound off", times cutFrom
    std::array<float, 2> lastOutput {}, cutFrom {};

    Rng rng;
    Telemetry telem;
};

} // namespace miguelo
