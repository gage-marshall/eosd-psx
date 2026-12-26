# EoSD for the PlayStation

A port of Touhou 6 (the Embodiment of Scarlet Devil) to the original PlayStation, in C, built on the
[ice-fairy](https://github.com/gage-marshall/ice-fairy) SDK (`ice-fairy/`, a submodule).

The game logic follows the [GensokyoClub/th06](https://github.com/GensokyoClub/th06) decompilation's
`master` branch, which is CC0. The `portable` branch is GPLv3: don't copy code from it.

## No game data in this repository

This repository holds code only. ZUN's game data never goes in, and neither does anything made from it:
the .DAT archives, music, textures, scripts (ANM, ECL, STD, MSG), sounds or fonts, whether original,
converted or excerpted. Build-time converters read your own copy of the game and write their output to
`gen/` and `build/`, which are ignored. Before committing, check `git status`.

## Credits

The game logic is ported from the reconstructed source of
[GensokyoClub/th06](https://github.com/GensokyoClub/th06), the decompilation of EoSD 1.02h by the
GensokyoClub contributors. It is dedicated to the public domain under CC0, which asks for no attribution:
we credit it anyway, with thanks. The Touhou Project and the Embodiment of Scarlet Devil are by
ZUN / Team Shanghai Alice.

## License

MIT (`LICENSE`), for the code here. It covers none of the game's data, which you must supply from your own copy.

## Making a disc (players)

You need your own copy of EoSD (version 1.02h) with the English patch from
[thcrap](https://www.thpatch.net) installed, and [Python](https://www.python.org/downloads/) 3.8 or newer.
No compiler is needed: the release zip carries the game program, built from this code.

1. Download the release zip from the Releases page and unzip it.
2. Copy your EoSD folder (the one with 紅魔郷ST.DAT, `bgm` and `thcrap` in it) into `your-game/`.
3. Double-click the launcher for your system: `make-disc.bat` (Windows), `make-disc.command` (macOS: the
   first time, right-click it and choose Open) or `make-disc.sh` (Linux). Or run `python3 make-disc.py`.
   If Python lacks Pillow or numpy, it offers to install them.
4. A minute or two later, `output/EoSD-PSX.cue` (with its .bin) is ready: burn it as a disc image, or open
   it in an emulator such as DuckStation.

Everything happens on your computer: nothing is downloaded and nothing is uploaded. The image holds the
game's data, converted from your copy: it is for you alone, please don't share it. A release is built with
`tools/release.py VERSION`.

## Building

```
git clone --recursive <this repo>
ln -s <newscc prefix> ice-fairy/build/newscc     # or export NEWSCC=<absolute prefix>
./build.sh                                        # build/eosd.exe
```

The game's data comes from your own copy, converted into `gen/` (ignored by git, never committed):

```
tools/unpack.py <the game's folder>                               # its archives -> game/
tools/convert.py --thcrap <the game's folder>/thcrap              # game/ -> gen/, in English
tools/music.py --bgm <the game's folder>/bgm                      # the music -> build/music/*.XA
```

During development, run it through the board with the psx MCP server's `psx_run` (files: `gen`): the game
reads its files from the host. For a disc of your own:

```
tools/disc.py                                                     # build/disc/eosd.bin and .cue
```

The image holds the game's data, converted from your copy: it is for your own console and must not be
shared. Booted from the disc, the game reads `EOSD.DAT` (gen/, packed by `tools/pack.py`) and plays the
music from the XA files beside it.
