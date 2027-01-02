# Miguelo Synth manual

[Versión en español](manual.md)

Miguelo Synth is a polyphonic virtual analogue synthesizer: four oscillators with up to 8 unison voices each, two filters,
seven effects, an arpeggiator with a sequencer… and a banana that listens to everything you play.

![Miguelo Synth](imagenes/miguelo-synth.png)

- [Start in a minute](#start-in-a-minute)
- [How the sound travels](#how-the-sound-travels)
- [Using the controls](#using-the-controls)
- [Top bar](#top-bar)
- [Oscillators](#oscillators)
- [Filters](#filters)
- [Amplitude envelopes](#amplitude-envelopes)
- [Modulation](#modulation)
- [Arpeggiator and sequencer](#arpeggiator-and-sequencer)
- [Effects](#effects)
- [Mixer and keyboard](#mixer-and-keyboard)
- [Presets and banks](#presets-and-banks)
- [MIDI](#midi)
- [Quality and CPU use](#quality-and-cpu-use)
- [Miguelo](#miguelo)

## Start in a minute

1. Install the plug-in and let your music program look for new ones. Miguelo Synth appears among the instruments. The
   standalone app (*Standalone*) works without any other program; choose the audio device and the MIDI keyboard in its
   *Options* menu. In Ableton Live for Mac, Audio Units are switched on in the preferences (*Use Audio Units*, in *File
   Folder* or in *Plug-Ins*); versions before 10.1 do not read VST3.
2. Play some notes, on a MIDI keyboard or on the one in the window. The first sound that you hear is *Going Bananas*.
3. Click the name of the preset to open the browser, or use the arrows `<` and `>` to go from one to the next.
4. Do you have Sylenth1 presets? Drag the `.fxp` or `.fxb` files onto the window. The details are in the
   [guide to Sylenth1 presets](sylenth1.en.md). On Linux, most music programs do not pass files on to the window of a plug-in:
   use *Import…* in the browser there, or drop them onto the standalone app.

## How the sound travels

```
Osc A1 ┐                                    ┌ Mix A ┐
       ├─ Filter A ── Envelope A ───────────┤       │   Distortion → Phaser → Chorus → EQ
Osc A2 ┘    ▲                               │       ├─  → Reverb → Delay → Compressor → Main
Osc B1 ┐    │ Filter Ctrl (both)            │       │
       ├─ Filter B ── Envelope B ───────────┤       │
Osc B2 ┘                                    └ Mix B ┘
```

The synthesizer has two equal parts, **A** and **B**. Each one has two oscillators, a filter and an amplitude envelope. The
buttons **A** and **B** at the top choose which one the window shows; you always hear both. Each filter can take the
oscillators of its own part, those of the other one, those of both, or nothing.

## Using the controls

| Action | Result |
| --- | --- |
| Drag up or down | Changes the value |
| `Shift` + drag | Fine adjustment |
| `Alt` + drag in a circle | Turns the knob like a real one |
| Mouse wheel | Changes the value little by little; with `Shift`, even less |
| Double click, or `Ctrl`/`Cmd` + click | Goes back to the initial value |
| Right click | Type a value, go back to the initial one, [modulate it](#modulation), *MIDI Learn*, forget the CC, [lock it](#locking-controls), and the options of the host program |

While a control moves, its name and its value appear at Miguelo's feet. The **C** and **P** buttons of oscillators, filters,
envelopes, arpeggiator and effects copy their settings and paste them into another one of the same kind: from oscillator A1 to
B2, for example.

In the VST3 and CLAP versions, automation follows the curve of the music program with blocks (buffers) of any size, and a jump
sounds exactly where it is drawn, if the program sends every value with its exact time. Some send only one per block, and the AU
and LV2 versions never get more than one: in those cases, the smaller the block, the closer to the curve.

On Linux, a click on the plug-in takes the keyboard away from the music program: click on that before you use its shortcuts.

## Top bar

- **A / B** — the part that you edit. **Solo** lets only that part sound.
- **`<` `>`** and the name — previous preset, next preset, and the browser. While it is open, the arrows go through what its
  list shows. An asterisk means that there are unsaved changes; a padlock, that there are
  [locked controls](#locking-controls).
- **Save** — saves the sound as a preset of your own.
- **A/B** — compares two versions of the sound: each one remembers its changes.
- **Undo / Redo** — undoes and redoes any change, even loading a preset.
- **MIDI Learn** — assigns a control of the MIDI keyboard to one on the screen ([see below](#midi)).
- **Poly** — how many notes can sound at once, from 1 to 16. Next to it, the voices that sound now and those that fit: notes ×
  unison.
- **Menu** — *Init*, *Randomise* (a random sound, always playable) and its wild version, which moves everything; *Revert*,
  locked controls, presets folder, quality, window size, factory CCs and *About*.

You can also change the size of the window by dragging its bottom right corner.

## Oscillators

Each oscillator sounds with up to 8 voices at once, so a note can have 32.

| Control | What it does |
| --- | --- |
| Waveform | *Saw*, *Pulse* (50%), *Half Pulse* (25%), *Quarter Pulse* (12.5%), *Triangle*, *Sine*, *Tri-Saw*, *Noise* (about 10 dB louder than the others) and *Banana*, a wave of our own. Drag the drawing, or use its arrows or the mouse wheel |
| Voices | Unison voices, from 1 to 8. *Off* switches the oscillator off, and then it uses no CPU |
| Oct / Note / Fine | Tuning: ±4 octaves, ±12 semitones, ±100 cents |
| Volume | Level into the filter. More level also drives the filter further into saturation |
| Detune | How far apart the voices are in pitch |
| Stereo | How widely the voices are spread between left and right |
| Pan | Position of the whole oscillator |
| Phase | The point of the wave at which the note starts, if *Retrig* is on |
| Width | Pulse width, only for the three *Pulse* waves. At zero it is the one in their name; at −100% only a needle is left, and at 100% it has doubled (for *Pulse*, which is half already, that is another needle). With an LFO moving it, one oscillator sounds like several |
| Retrig | On, every note starts at the same phase, so the attack is always the same. Off, the phase runs freely, as in an analogue synthesizer |
| Inv | Inverts the polarity |

## Filters

Two four-pole ladder filters, with saturation and without delay in their feedback.

- **- / A / B / AB** — which oscillators go into this filter.
- **Byp / LP / BP / HP** — no filter, low-pass, band-pass, high-pass.
- **12 / 24** — slope in dB per octave. The high-pass of 24 is somewhat gentler than its name (18 dB), and both high-passes
  leave a trace of bass.
- **Cutoff**, **Reso**, **Drive** — cutoff frequency, resonance and saturation. *Drive* also brings soft sounds closer to loud
  ones: a soft sound gains up to about 14 dB.

**Filter Ctrl** moves both filters at once: its *Cutoff* and its *Reso* are added to those of each filter. That makes it the
ideal place for the cutoff that you play live. With both resonances high, the filter's and this one, the filter oscillates on
its own. There are two more controls:

- **Keytrack** — how closely the cutoff follows the note. At 100% it does so exactly: you can play a filter that oscillates
  (with *Warm Drive* it is almost half a semitone flat, evenly across the keyboard).
- **Warm Drive** — all four stages of each filter saturate, not only the first and the last one: rounder and warmer.

## Amplitude envelopes

Each part has its own: **A**ttack, **D**ecay, **S**ustain and **R**elease, with times from 0 to 30 seconds. You can drag the
points of the drawing. The curves are exponential and act twice, on the oscillators and after the filter: that is why a
*Sustain* of 70% sounds at half the level. With the attack or the release at zero, the cut is immediate and you hear a click;
that is intended, and very useful for basses and percussion.

**Link** joins them: the one of A counts for both parts, and a single panel moves them. The one of B keeps its values for when
you switch it off.

## Modulation

Everything that modulates is added to the value of the destination's knob. Each source has two destinations, and its amount can
be negative.

**Mod Env 1 and 2** — two free ADSR envelopes.

**LFO 1 and 2** — *Rate* (0.01 to 200 Hz or, with *Sync*, from dotted 8/1 to 1/256 triplets), *Gain* (intensity), *Offset*
(shifts the wave) and the mode:

- *Poly* — each note has an LFO of its own, which starts with it.
- *Mono* — one for all the notes, which starts again with every new note.
- *Free* — one that never starts again; with *Sync* it follows the position in the song.

Waves: *Sine*, *Saw*, *Ramp*, *Triangle*, *Pulse*, *Half Pulse*, *Quarter Pulse*, *Tri-Saw*, *Lorenz* (gentle chaos), *Random*
(smooth) and *S&H* (random in steps).

**Mod Matrix** — four more sources, to be chosen among *Velocity*, *Mod Wheel*, *Key Track*, *Aftertouch*, *Pitch Bend*,
*Expression*, the amplitude envelopes, the modulation envelopes, the LFOs, the velocity and the *Hold* of the arpeggiator's
current step, and *Note Random*, a random value for each note.

**Destinations** — volume, pan, pitch, phase, detune and pulse width of the oscillators; cutoff and resonance of the filters;
level of *Mix*; rate and intensity of the LFOs; amount of distortion, frequency of the phaser, and mix of delay and reverb.
Those of the parts can be chosen for A, for B or for both (*AB*). The list that music programs show with the AU version does
not go as far as the pulse width: choose that in the window.

### Connecting by dragging

Drag the title of an LFO or of an envelope onto the control that it should move: whatever lights up will do, also the tabs of
*Distort*, *Phaser*, *Reverb* and *Delay*. With `Shift`, the connection counts for both parts. It takes a free place of that
source or of the matrix, where you can then set the amount, and never overwrites one that is there. *Undo* takes it back.

A right click on a control does the same with every source, also velocity or the wheel: *Modulate … with*. Below that is
whatever moves it already, to change its amount or to remove it.

### Seeing the modulation

The inner arc of a knob shows how far the modulation takes it, and the dot where it is now. *Oct*, *Note* and *Fine* share a
line, at the edge of *Fine*. The two oscillators of a part are modulated together, and whatever is connected to *Filter Ctrl*
shows on both filters. A green dot on the tab of an effect means that something modulates it.

### How far it goes

With an amount of 100% and the source at its maximum:

| Destination | Range |
| --- | --- |
| *Cutoff* | 10 octaves: every 10% is an octave |
| *Pitch* | 10 octaves, very fine at the beginning: 5% is 0.3 semitones; 10%, 1.2; 32%, an octave |
| *Volume*, *Mix*, *Reso* | 100, 70 and 80% of the knob. *Volume* and *Mix* can go beyond their maximum |
| *Pan*, *Width* | From one side to the other |
| *Phase* | A whole turn of the wave |
| *Rate* / *Gain* of an LFO | 10 octaves / twice the knob |

Envelopes, velocity and the wheel go from 0 to 1. LFOs swing to both sides of the value, and with *Gain* at 100% they reach half
of those figures: a natural vibrato needs 5 or 8% of *Pitch*.

> *Volume* acts before the filter, and *Mix* after the filter and the envelope. *Mix* is better for a clean tremolo; *Volume*, to
> let the saturation breathe.

## Arpeggiator and sequencer

The light of *Arp* switches it on. With *Sync*, its steps are locked to the song.

| Control | What it does |
| --- | --- |
| Mode | *Up*, *Down*, *Up/Down* (its variant *2* repeats the notes at both ends), *Down/Up*, *Random*, *Ordered* (the order in which the notes were played), *Step Seq* (the note that you play follows the sequence) and *Step Chord* (the whole chord follows the sequence) |
| Time / Gate | Length of the step, and how much of it sounds |
| Swing | Delays every second step: at 67% they sound like triplets, and at 100% it comes half a step late. With *Sync*, the pairs are counted from the start of the song |
| Octave | How many octaves it covers, from 1 to 4 |
| Wrap | The sequence starts again after this many steps |
| Velocity | Where the velocity comes from: *Key* (each key), *Hold* (the last one that was played), *Step* (the one of the step) and mixtures of them |

The 16 steps have three rows: **Velocity** (0 is a rest), **Transp.** (transposition, in *Step Seq* and *Step Chord*) and
**Hold** (the note lasts until it touches the next one; with *Mono*, it joins it).

## Effects

They always come in this order: *Distortion → Phaser → Chorus → EQ → Reverb → Delay → Compressor*. Each one is switched on with
its light and, when it is off, uses no CPU.

- **Distortion** — *Overdrive*, *Foldback*, *Clip*, *Decimate* (lowers the sample rate) and *Bitcrush* (lowers the resolution).
  The drawing shows its curve. It acts on all the notes together, so chords get dirtier.
- **Phaser** — *Center* and *Spread* place the notches, *L/R Offset* shifts those of the right side, the LFO moves them, and
  *Feedback* sharpens the peaks between them. *Dry/Wet* is the depth: at its maximum and without *Feedback*, the notches reach
  silence.
- **Chorus** — also a *flanger*, with short delays and feedback. *Dual* uses four delays instead of two. *Depth* grows very
  slowly at the beginning: below 30% you can hardly hear it. With *Dry/Wet* at its maximum, no direct signal is left.
- **EQ** — bass and treble, with 1 or 2 poles. At zero it changes nothing; when it boosts, it turns the whole down so that the
  volume does not shoot up.
- **Reverb** — *Predelay*, *Size* (from a room to a tail of minutes), *Damp* (dulls the treble of the tail), *Width* and
  *Dry/Wet*.
- **Delay** — different times on each side, in notes or in milliseconds; *Low Cut* and *High Cut* filter every repeat, *Smear*
  blurs them until they resemble a reverb, and *Ping Pong* makes them jump from side to side, as far apart as *Spread* says.
- **Compressor** — *Threshold*, *Ratio* (at 100:1 it is a limiter), *Attack* and *Release*. It makes up by itself for the volume
  that it takes away; *Gain* corrects that to your taste.

## Mixer and keyboard

- **Mix A / Mix B** — level of each part, after its filter and its envelope. **Main** — overall volume. It is a *fader*: halfway,
  it turns the sound down by 12 dB; at 70%, its initial value, by 6 dB.
- **Pitch / Mod** — pitch wheel and modulation wheel. *Bend* is the range of the first one, in semitones.
- **Porta** — time of the glide between notes. *Normal* only glides between legato notes; *Slide*, between all of them.
- **Mono** — monophonic mode: legato notes do not restart the envelopes, and when you let go of one, the previous one comes back.
- **Tune** — overall tuning.

## Presets and banks

A click on the name of the preset opens the browser. At the top you choose the bank and search (by name, category, author or
comment); the categories are on the left. The arrow keys change the preset while you listen.

- **Favourites** — this bank gathers the presets that have a star. A click on the star at the left of a preset, factory ones
  included, switches it on and off; `F3` does the same for the one that sounds. In this bank, the delete keys only take the
  star away. Each one keeps its number in its own bank, and MIDI program changes go on choosing from that bank, not from the
  favourites.
- **Save as…** — name, category, author, comment and bank. Typing the name of a bank that does not exist creates it. **Revert** —
  goes back to what was saved.
- **Right click** on a preset — give it a star or take it away, and copy it. If it is your own, also rename it (or press `F2`),
  delete it, and paste another one: in a bank that is a single file, before it or in its place; in the others, as a new preset.
- **Delete** — deletes a preset of your own or, if a bank of your own other than *My presets* is chosen, also the whole bank. In
  *Favourites* it can take away just the star.
- **Copy / Paste** — a complete preset, also between two windows of Miguelo Synth or in a message: it travels as text.
- **Import…** — presets and banks of Miguelo Synth, and the `.fxp` and `.fxb` files of Sylenth1: single files or a whole folder.
  You can also drag them onto the window.
- **Export…** saves the preset to a file, and **Export list…** the whole visible list as a bank.
- **Random** — a random sound, always playable. **Init** — the starting point.

The number of each preset is its place in the bank, and the one that MIDI program changes use. The factory sounds that a new version
brings come at the end, after those that were there already, so your songs go on choosing the same ones.

### Locking controls

With a right click, *Lock* leaves a control as it is while you try other sounds: when you load a preset, paste one or use
*Init*, *Revert* or *Randomise*, it keeps its value. *Lock all of…* does the same with the whole module (*Voice* stands for
*Poly*, *Porta*, *Bend*, *Tune* and *Mono*). That is how you take an arpeggio from preset to preset, for example, or let
*Randomise* change everything except the oscillators. A time is locked together with its *Sync*, and an amp envelope together
with *Link*, because what you hear depends on them.

Whatever is locked wears a padlock, and you can still move it, also with the **P** button of its module; that does not bring up
the asterisk. The padlock in the top bar shows the list, and unlocks them one by one or all together. *Undo* and *A/B* take no
notice: they bring back exactly what was there. The locks are saved with the song, not with the preset.

### The folder

Your own presets are ordinary files, which you can copy, sort into folders and share. Every subfolder and every `.miguelobank`
file is a bank.

| System | Folder |
| --- | --- |
| Windows | `Documents\Miguelo Synth\Presets` |
| macOS | `~/Library/Application Support/Miguelo Synth/Presets` |
| Linux | `~/.local/share/Miguelo Synth/Presets` |

The stars are in the file `favourites.json`, next to this folder: if you take only *Presets* to another computer, they stay
behind. A preset keeps its star when you move or rename its file, as long as no other one of yours has the same name.

## MIDI

**MIDI Learn**: press the button, touch a control on the screen and move one on the MIDI keyboard (or the other way round). The
assignment holds for all your projects and is kept for good, in `midi-map.json`, next to the presets folder. With a right click
you teach or forget a single control.

Fixed functions: note, velocity, *aftertouch*, pitch wheel, CC 1 (modulation wheel), CC 11 (expression), CC 64 (sustain pedal)
and program change, which chooses among 128 presets of the current bank: the first ones or, if the one that sounds is further
on, those of its stretch (from 129 to 256…). With the VST3 version, it is the music program that decides whether it translates
these messages. Its own list of programs also shows those of the current bank and changes with it; with the AU and LV2
versions, where it is read only once, it always shows the factory ones. What is automated after a program change counts for the
new sound; what comes at that very moment, still for the one before. While you play, so does what comes in the first hundredths
of a second, until the new sound has loaded.

The factory assignment:

| CC | Control | CC | Control |
| --- | --- | --- | --- |
| 5 | Portamento | 7, 8, 9 | Main, Mix A, Mix B |
| 10, 12–14 | Osc A1: Volume, Detune, Stereo, Pan | 15–19 | Osc A2: Volume, Phase, Detune, Stereo, Pan |
| 20–24 | Osc B1: like A2 | 25–29 | Osc B2: like A2 |
| 67, 68 | Drive of filters A and B | 69, 70 | Reso of filters A and B |
| 72, 73 | Cutoff of filters A and B | 74, 71, 75 | Filter Ctrl: Cutoff, Reso, Keytrack |
| 76–79 | Amp Env A: A, D, S, R | 80–83 | Amp Env B: A, D, S, R |
| 84–86 | LFO 1: Rate, Gain, Offset | 87–89 | LFO 2: Rate, Gain, Offset |
| 93, 94 | Distortion: Amount, Dry/Wet | 96, 97, 114–118, 95 | Phaser: Center, Spread, L/R Offset, Width, LFO Rate, LFO Gain, Feedback, Dry/Wet |
| 65, 66 | Chorus: Delay, Dry/Wet | 119 | EQ: Bass |
| 102–105, 91 | Reverb: Predelay, Damp, Size, Width, Dry/Wet | 106–113, 92 | Delay: L, R, Low Cut, High Cut, Smear, Spread, Feedback, Width, Dry/Wet |
| 124, 125, 127 | Compressor: Threshold, Attack, Release | | |

## Quality and CPU use

*Menu → Quality* chooses the oversampling of oscillators and filters: *Eco* (1×), *Standard* (2×) or *Ultra* (4×). *Standard*
is almost always enough; *Ultra* makes sense when you export heavily saturated sounds, and so it comes on by itself while the
music program exports (*Ultra when exporting*, in the same menu). Some do not say that they are exporting: choose *Ultra*
yourself there. Songs made with version 1.0 come with this switched off, to sound as they did: switch it on in each Miguelo
Synth of the song.

The voices take the most: 4 oscillators × 8 voices × 16 notes are 512. Whatever is off costs nothing: oscillators at *Off*,
effects without light, notes that have ended.

## Miguelo

Miguelo reacts to what he hears, not to single buttons: volume, bass, brightness, speed of the notes, chords, distortion, reverb,
both wheels (the pitch wheel bends him)… Some of his faces:

![The faces of Miguelo](imagenes/caras.png)

| Face | When |
| --- | --- |
| Singing, and his lips follow the volume and the brightness | Any melody |
| Bass face | A lot of bass |
| Soprano | Very high notes |
| Euphoric, with stars in his eyes | Big chords |
| Angry | A lot of distortion, unless the sound is very dark |
| Dizzy | Extremely fast notes |
| Dreamy | Long pads with reverb |
| Cool, with sunglasses | Modulation wheel, or a good while of groove |
| Sweating | Almost all the notes that *Poly* allows are sounding |
| Scared | The output clips: better turn *Main* down |
| Bored, yawning, asleep | Nobody is playing |

You can click on him. Better not overdo it.
