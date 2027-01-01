# Sylenth1 presets in Miguelo Synth

[Versión en español](sylenth1.md)

Miguelo Synth reads the presets (`.fxp`) and the banks (`.fxb`) of LennarDigital Sylenth1 and turns them into presets of its own.

## Importing

1. Drag the files, or the folder that contains them, onto the window, or use *Import…* in the preset browser. On
   Linux, most music programs do not pass files on to the window of a plug-in: only *Import…* works there.
2. An `.fxb` becomes a bank with the same name; an `.fxp`, a preset of your own. From a folder everything is imported, even what is
   in its subfolders: the `.fxp` files of each one make up a bank.
3. They are saved in the [presets folder](manual.en.md#presets-and-banks) and no longer depend on the original file. Importing the
   same thing again does not create copies.

The category is guessed from the name (`BS` → *Bass*, `LD` → *Lead*, `PL` → *Pluck*…). The empty places of a bank are skipped.

**Where to get the files.** From Sylenth1, in its menu: save the preset or the bank. Banks that you buy or download usually come as
`.fxb` or `.fxp` already. The formats of versions 2 and 3 can be read. If a file is of a newer version that only adds values
at the end of each preset, everything else is imported, and the comment of the preset says so. If anything else has changed, the
window says that it does not know that version.

## What is translated

Nearly everything that the file contains: the four oscillators, the two filters and the control that they share, the envelopes,
the two LFOs, the modulation matrix, the arpeggiator with its 16 steps, the seven effects, the mixer, the polyphony, the portamento,
the range of the pitch wheel and the position of the modulation wheel.

The file has a single *Sync* switch for the LFOs, the arpeggiator, the phaser and the delay. Here each one has its own: when a
preset is imported, all of them take its value, except an LFO in *Free* mode, which stays unsynchronized.

Three formulas for reading the files, the one of the cutoff and those of the delay's two filters, are the ones of
[AudioVSTToolbox](https://github.com/perivar/AudioVSTToolbox) by Per Ivar Nerseth.

## After importing

An imported preset is a starting point: listen to it, and touch it up if it needs it.

## Good to know

- **The destination *DistAmnt*** becomes *None* on import. If you want to modulate the distortion, choose *Distort Amount*.
- **Main Volume** is a *fader*: halfway, it turns the sound down by 12 dB. On import, the position is converted and turned down by
  10 dB, so that loud presets do not clip the output.
- **LFO.** Its modulated rate goes up to 700 Hz.
- **Polyphony** goes from 1 to 16 notes; a preset with 0 sounds here with 1.
- **Free and synchronized values** are remembered separately when *Sync* is switched on and off.

## Rights

Miguelo Synth contains no code, presets or graphics of Sylenth1, and is not connected with LennarDigital. You may import the presets
that you own, in order to use them; their authors keep the rights. A converted commercial bank may not be handed out or sold, just
like the original.
