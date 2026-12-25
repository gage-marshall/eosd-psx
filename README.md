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

## Building

```
git clone --recursive <this repo>
ln -s <newscc prefix> ice-fairy/build/newscc     # or export NEWSCC=<absolute prefix>
./build.sh                                        # build/eosd.exe
```

Run it through the board with the psx MCP server's `psx_run`, or ice-fairy's tools.
