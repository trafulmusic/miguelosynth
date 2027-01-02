Miguelo Synth is a virtual analogue synthesizer with a banana inside. Created by Traful and given away on <https://traful.store>.

## New in version 1.1.1

**Eight new sounds**, deep and dark: the basses *Gliding Ape*, *Heavy Canopy* and *Rolling Root*, the pads *Dark Orchard* and *Long Shadows*, the pluck *Dotted Grove*, the sequence *Night Train*, and *Slow Smoke* for chords of your own. They come after the other 128 in the list, as numbers 129 to 136, so the program changes in your songs go on choosing the same sounds. Nothing else is different from version 1.1.0.

## New in version 1.1

- **You can see the modulation.** An arc inside a knob shows how far the modulation takes it, and a dot where it is now. Drag the title of an LFO or of an envelope onto a knob to connect the two, or use the right mouse button for every other source.
- **Pulse width** for the pulse waves of each oscillator, also as a destination of the modulation (PWM).
- **Favourites**: a star in the preset browser, and a list of all that have one.
- **Locks** keep a control or a whole module as it is while you try other presets or *Randomise*.
- **Swing** for the arpeggiator.
- **Link** makes one amplitude envelope count for both parts.
- **Ultra quality while exporting**, by itself, with music programs that say that they are exporting.
- **Automation at its exact time** with VST3 and CLAP, whatever the size of the audio buffer, if the music program sends the times.

Smaller things:

- In an export, automation and moves of the modulation wheel right after a program change no longer go missing, and neither does automation after a MIDI controller has moved the same control.
- MIDI assignments no longer get lost when another program has `midi-map.json` open, and a damaged one is kept as `midi-map (damaged).json` instead of being overwritten.
- The import can read files of a newer format that only adds values at the end of each preset: it leaves those out, and the comment of the preset says so.

The [manual](https://github.com/trafulmusic/miguelosynth/blob/v%VERSION%/docs/manual.en.md) explains everything, also [in Spanish](https://github.com/trafulmusic/miguelosynth/blob/v%VERSION%/docs/manual.md).

## Coming from version 1.0

- Install it over the old one. Your presets, your songs, their automation and your MIDI assignments stay, and sound as before.
- Three things are different on purpose. With VST3 and CLAP, automation no longer comes up to one buffer early. New songs export in *Ultra*; those made with version 1.0 keep their quality until you turn on *Menu → Quality → Ultra when exporting* in each Miguelo Synth of the song. And while the preset browser is open, the arrows `<` and `>` go through what its list shows.
- Version 1.0 does not know everything that songs and presets of this version can contain. A song that it saves again loses the locks and *Ultra when exporting*, and a sound that is saved there as a preset loses its pulse width, its swing and *Link*, often in the song, too. Update all your computers.

## Downloads

| System | Installer | The same files, to copy by hand | Needs |
| --- | --- | --- | --- |
| Windows | `MigueloSynth-%VERSION%-Windows.exe` | `MigueloSynth-%VERSION%-Windows.zip` | 64-bit Windows 10 (version 1709) or later |
| macOS | `MigueloSynth-%VERSION%-macOS.pkg` | `MigueloSynth-%VERSION%-macOS.zip` | macOS 11 or later, Apple Silicon or Intel |
| Linux | `MigueloSynth-%VERSION%-Linux.tar.gz`, with `install.sh` | `MigueloSynth-%VERSION%-Linux.zip` | x86-64 and glibc 2.35 or later: Ubuntu 22.04, Debian 12, Fedora 36… |

All of them contain VST3, CLAP, LV2 and the standalone app; those for macOS, the Audio Unit as well. The README says [where to copy the files](https://github.com/trafulmusic/miguelosynth/blob/v%VERSION%/README.md#installing).

The packages are not signed:

- **Windows** warns about an unknown publisher: choose *More info*, then *Run anyway*. If Smart App Control is switched on, as it may be on newer PCs with Windows 11, it blocks all unsigned programs and plug-ins and makes no exceptions.
- **macOS** only opens them after they have been allowed in *System Settings → Privacy & Security*.

## Licence

Miguelo Synth is free software. Use it in any music, also to sell, and copy, change and share it under the AGPLv3, as long as the credit to Traful stays and the code is offered, too. The terms are in [COPYRIGHT.txt](https://github.com/trafulmusic/miguelosynth/blob/v%VERSION%/COPYRIGHT.txt) and [LICENCE.txt](https://github.com/trafulmusic/miguelosynth/blob/v%VERSION%/LICENCE.txt).
