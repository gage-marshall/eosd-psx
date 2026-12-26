# EoSD for the PlayStation

**Touhou 6, *the Embodiment of Scarlet Devil* (2002), running on an original PlayStation: every stage,
every spell card, from a disc you burn yourself.**

![EoSD on the PSX](assets/demo.PNG)

This is a port of ZUN's bullet-hell shooter to Sony's first console, written in C for its 33 MHz MIPS CPU and
2 MB of RAM. The game logic is ported from the PC game's reconstructed source, so patterns, scoring, rank and
spell cards behave as they do on PC; the graphics, sound and music are rebuilt for the PlayStation's hardware.
It runs on a real console from a burned CD-R, and in emulators such as DuckStation.

This repository contains no game data. You bring your own copy of the game; a script converts it into a disc
image on your computer.

## What you get

- **The whole game:** Stages 1 to 6 and Extra, all four shot types (Reimu A/B, Marisa A/B), all four
  difficulties, Practice Start, the endings and the staff roll.
- **In English,** with the dialogue, spell card names and menus taken from the
  [thcrap](https://www.thpatch.net) English patch and set in its Touhou Biolinum font.
- **The original music,** streamed from the disc as CD-XA audio and looping where the PC loops.
- **Faithful gameplay.** Bullets, hitboxes and patterns are the PC's, at exactly half scale for the
  PlayStation's 320×240 picture: nothing was made bigger or easier to fit.
- **Everything around it:** high score tables and name entry, spell card history, the music room, a replay of
  your last game, options with key config, and saving to a memory card.

### How close is it?

A full Lunatic run on real hardware slows down for about 8% of its length, mostly in the densest spell cards.
A few things differ from the PC, by necessity:

- The picture is the PC's at half scale (320×240). Translucent sprites the PlayStation can't blend exactly
  fade with a fine dither instead.
- Flandre's background sparkle on Extra is capped at 150 sparks, which keeps her fight moving at the cost of a
  slightly thinner haze. The game's patterns are unaffected.
- Text is set at 11 pixels, a little larger than half scale, so it stays readable on a TV.

## Playing it

You need:

- **Your own copy of EoSD, version 1.02h,** with the English patch from [thcrap](https://www.thpatch.net)
  installed in its folder.
- **[Python](https://www.python.org/downloads/) 3.8 or newer.** No compiler is needed.
- To play on a console: a PlayStation that runs burned discs, and a CD-R. Otherwise, an emulator such as
  [DuckStation](https://www.duckstation.org).

Then:

1. Download the zip from [Releases](https://github.com/gage-marshall/eosd-psx/releases) and unzip it.
2. Copy your EoSD folder (the one with `紅魔郷ST.DAT`, `bgm` and `thcrap` in it) into `your-game/`.
3. Run the launcher for your system:
   - Windows: `make-disc.bat`
   - macOS: `make-disc.command`. The first time, macOS may refuse it: right-click it and choose Open.
   - Linux: `make-disc.sh`

   If Python is missing Pillow or numpy, it offers to install them.
4. About a minute later, `output/EoSD-PSX.cue` (with its `.bin`) is ready. Burn it as a disc image, or open
   the `.cue` in your emulator.

Everything happens on your computer: nothing is downloaded and nothing is uploaded. The disc image holds the
game's data, converted from your copy, so it is for you alone: please don't share it.

### Controls

| | In play | In menus |
|---|---|---|
| × | shoot | confirm |
| □ | bomb | |
| R1 or L1 | focus (slow movement) | |
| ○ | | back |
| Start | pause | confirm |
| Select | skip dialogue | |

The play buttons can be changed under Options → Key Config.

### Invincibility

Haven't played in years, or just want to see Flandre's spell cards? Pause with Start, enter
↑ ↑ ↓ ↓ ← → ← → ○ ×, then press Start to resume. A chime confirms it and "Invincible" appears in the side
panel. Enter it again to turn it off.

## Building from source

For working on the port itself. You need the MIPS compiler
[newscc](https://github.com/gage-marshall/newscc), which has prebuilt releases for macOS (Apple silicon) and
Linux.

```
git clone --recursive https://github.com/gage-marshall/eosd-psx
ln -s <newscc prefix> ice-fairy/build/newscc     # or export NEWSCC=<absolute prefix>
./build.sh                                        # build/eosd.exe
```

The game's data comes from your own copy, converted into `gen/` (ignored by git, never committed):

```
tools/unpack.py <the game's folder>                               # its archives -> game/
tools/convert.py --thcrap <the game's folder>/thcrap              # game/ -> gen/, in English
tools/music.py --bgm <the game's folder>/bgm                      # the music -> build/music/*.XA
tools/disc.py                                                     # build/disc/eosd.bin and .cue
```

`make-disc.py` runs the same steps; with no prebuilt `bin/eosd.exe` it builds the program from source when it
finds newscc. During development the game also runs straight from the computer through a PSX-PIO board on the
console's parallel port ([ice-fairy](https://github.com/gage-marshall/ice-fairy)), reading its files from
`gen/`. A release zip is made with `tools/release.py VERSION`.

`docs/roadmap.md` is the project's working log: how each part was ported, what was measured on the console,
and why things are the way they are.

### How it works

- **The game logic** (`src/`) follows the decompilation's C++ closely, rewritten in C89 for a 1990s compiler
  and in fixed-point arithmetic, since the PlayStation has no floating point. The game's own script
  interpreters (ANM for sprites, ECL for enemies, STD for backgrounds, MSG for dialogue) run the original
  scripts, converted ahead of time.
- **The hot paths** (bullet movement and drawing, sprite effects) are hand-written MIPS assembly, and the C
  stack lives in the CPU's 1 KB scratchpad: main RAM has no data cache, so every spill to it is slow.
- **The stage backgrounds** are the PC's 3D scenes, projected on the PlayStation's geometry coprocessor.
- **The converters** (`tools/`, Python) turn the game's textures into 4- and 8-bit palettes, its scripts into a
  compact fixed-point form, its sounds into SPU ADPCM and its music into CD-XA, and render the English text
  from the thcrap patch.

## No game data in this repository

This repository holds code only. ZUN's game data never goes in, and neither does anything made from it: the
.DAT archives, music, textures, scripts (ANM, ECL, STD, MSG), sounds or fonts, whether original, converted or
excerpted. The converters read your own copy of the game and write their output to `gen/`, `build/` and
`output/`, which are ignored. Before committing, check `git status`.

## Credits

The game logic is ported from the reconstructed source of
[GensokyoClub/th06](https://github.com/GensokyoClub/th06), the decompilation of EoSD 1.02h by the GensokyoClub
contributors. It is dedicated to the public domain under CC0, which asks for no attribution: we credit it
anyway, with thanks. Use its `master` branch only: the `portable` branch is GPLv3.

The English text and the Touhou Biolinum font come from your own installation of the
[Touhou Patch Center](https://www.thpatch.net)'s thcrap patches, by its translators.

The Touhou Project and *the Embodiment of Scarlet Devil* are by ZUN / Team Shanghai Alice. This is an
unofficial fan project, not affiliated with or endorsed by them.

Built on [ice-fairy](https://github.com/gage-marshall/ice-fairy), a PlayStation SDK and development board, and
compiled with [newscc](https://github.com/gage-marshall/newscc).

## License

MIT (`LICENSE`), for the code here. It covers none of the game's data, which you must supply from your own
copy.
