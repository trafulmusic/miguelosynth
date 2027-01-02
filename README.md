# Miguelo Synth

A virtual analogue synthesizer with a banana inside. It runs on Windows, macOS and Linux as VST3, Audio Unit, CLAP, LV2 and
standalone app, and it opens Sylenth1 presets. Created by [Traful](https://traful.store).

![The window of Miguelo Synth](docs/imagenes/miguelo-synth.png)

- **Two parts, four oscillators**, each with up to 8 unison voices: 512 voices with 16 notes, without audible aliasing. The width
  of the pulse waves can be modulated.
- **Two ladder filters** without delay in their feedback, which saturate like analogue ones and oscillate on their own.
- **Two amplitude envelopes, two modulation envelopes, two LFOs** and a matrix with four more sources. Drag an LFO or an
  envelope onto a knob to connect the two, and see how far the knob moves.
- **Arpeggiator and sequencer** with swing and 16 steps of velocity, transposition and hold.
- **Seven effects**: distortion, phaser, chorus/flanger, equalizer, reverb, delay and compressor.
- **Favourites**, and locks that keep what you like while you try other presets.
- **Sylenth1 presets** (`.fxp` and `.fxb`): drag them onto the window, and they are translated into Miguelo's own.
- **Miguelo**, who sings, dances, gets dizzy, takes fright or falls asleep, depending on what he hears.

Documentation: [manual](docs/manual.en.md) and [guide to Sylenth1 presets](docs/sylenth1.en.md). En español:
[manual](docs/manual.md) y [guía de presets de Sylenth1](docs/sylenth1.md).

## Installing

Download a package from [Releases](https://github.com/trafulmusic/miguelosynth/releases).

| System | Package | Requirements |
| --- | --- | --- |
| Windows | `.exe` installer or `.zip` | 64-bit Windows 10 (version 1709) or later |
| macOS | `.pkg` installer or `.zip` | macOS 11 or later, Intel and Apple Silicon |
| Linux | `.tar.gz` with `install.sh` | x86-64 and glibc 2.35 or later: Ubuntu 22.04, Debian 12, Fedora 36… |

The installers put everything in its place, and so does `install.sh`. From a `.zip`, copy the formats that you need:

| Format | Windows | macOS | Linux |
| --- | --- | --- | --- |
| VST3 | `C:\Program Files\Common Files\VST3` | `/Library/Audio/Plug-Ins/VST3` | `~/.vst3` |
| Audio Unit | | `/Library/Audio/Plug-Ins/Components` | |
| CLAP | `C:\Program Files\Common Files\CLAP` | `/Library/Audio/Plug-Ins/CLAP` | `~/.clap` |
| LV2 | `C:\Program Files\Common Files\LV2` | `/Library/Audio/Plug-Ins/LV2` | `~/.lv2` |
| Standalone app | wherever you like | `/Applications` | wherever you like |

Without administrator rights, use the same folders in `~/Library` on a Mac, and on Windows `%LOCALAPPDATA%\Programs\Common\VST3`,
`%LOCALAPPDATA%\Programs\Common\CLAP` and `%APPDATA%\LV2`. Some music programs have to be told about those.

The packages are not signed:

- **Windows** warns about an unknown publisher: choose *More info*, then *Run anyway*. If Smart App Control is switched on, as it
  may be on newer PCs with Windows 11, it blocks all unsigned programs and plug-ins and makes no exceptions.
- **macOS** only opens them after they have been allowed in *System Settings → Privacy & Security*.

## Building

You need CMake 3.22 or later, a C++20 compiler (Visual Studio 2022, Xcode 14.3 or GCC 11) and, on Linux, the libraries listed in
[`build.yml`](.github/workflows/build.yml). JUCE is downloaded automatically and patched by
[`cmake/patch-juce.cmake`](cmake/patch-juce.cmake).

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release -DMIGUELO_COPY_AFTER_BUILD=ON
```

```bash
cmake --build build --config Release --parallel 4
```

```bash
ctest --test-dir build -C Release --output-on-failure
```

| Option | Effect |
| --- | --- |
| `MIGUELO_COPY_AFTER_BUILD` | Installs the plug-ins in the user's folders at the end of the build; AAX goes into the one of Pro Tools, which on Windows takes an administrator console |
| `MIGUELO_BUILD_TOOLS` | Builds the tools in `tools/` as well |
| `MIGUELO_ASIO` | Adds ASIO to the standalone app on Windows. Its SDK is used under the GPLv3 or with a signed agreement with Steinberg |
| `MIGUELO_BUILD_AAX` | Builds AAX; Pro Tools also requires PACE's signature. Its SDK is used under the GPLv3 or with Avid's licence |

## The code

| Folder | Contents |
| --- | --- |
| `src/engine` | The sound engine, in C++20 without dependencies. `Params.cpp` is the only list of parameters: those of the plug-in, the presets and the MIDI controls all come from it |
| `src/import` | Reads Sylenth1 presets and translates them into our parameters |
| `src/plugin` | The JUCE plug-in: state, presets, MIDI, automation |
| `src/gui` | The window. Miguelo lives in `src/gui/character`: `SoundFeatures` listens, `MoodEngine` decides and `MigueloPainter` draws |
| `presets/factory` | The factory presets, a bank for each category. `Series2` has those of version 1.1.1: songs choose the sounds by their numbers, so new ones come after the others |
| `tests` | Tests of the engine (`tests/*.cpp`), the plug-in (`tests/plugin`), its VST3 and CLAP on Linux (`tests/host`) and the Audio Unit (`tests/mac`) |
| `tools` | `miguelo_render` plays, measures and films presets without opening a music program; `miguelo_shot` and `miguelo_face` take pictures |

## Licences and trademarks

- **Miguelo Synth** is made by Traful and given away on <https://traful.store>. It is free software under the
  [AGPLv3](LICENCE.txt), with three more terms in [`COPYRIGHT.txt`](COPYRIGHT.txt): the credit to Traful stays, changed versions
  say that they are, and the names are not given away as trademarks.
- **JUCE** is used under the AGPLv3, too.
- The VST3 SDK and CLAP are used under the MIT licence, and the fonts Fredoka and Lilita One under the SIL OFL. The packages
  include the texts of all the licences.
- *Sylenth1* is a trademark of LennarDigital, and *VST* is one of Steinberg. This project is not connected with either of them. It
  contains no code, graphics or presets of Sylenth1, and of Steinberg only the VST3 SDK.
