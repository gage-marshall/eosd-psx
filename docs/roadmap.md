# Roadmap

How EoSD gets from the decomp's C++ (Direct3D 8, floats, 640×480) to C on a PlayStation (no FPU, 2 MB RAM,
1 MB VRAM, 320×240). Numbers come from surveying a 1.02h copy with `tools/unpack.py` and the decomp's
struct sizes (2026-12-25).

## What the game is made of

- **Textures:** 100 images (PNG and JPG; most PNGs come with a separate `_a` alpha PNG). That's 11.9 M texels:
  5.8 MB even at 4 bpp, against about 724 KB of VRAM left after two 320×240 framebuffers. 78 are 256×256
  sprite sheets described by `.anm` files. 22 are 640×480 (or 640×780) JPG backdrops for menus, results
  and the ending.
- **Texture formats the game asks for** (the `.anm` header): A4R4G4B4 for bullets, the player, enemies,
  the menus and the text; A8R8G8B8 for faces and stage backgrounds; R5G6B5 for the full-screen effects.
  So the game itself keeps only 16 alpha levels for most sprites.
- **Sprite coverage:** many sheets are a third to three quarters used (stg5bg 12%, eff00 20%, player
  40%), so packing only the sprite rectangles saves a lot.
- **Scripts and data:** 447 KB in all: `.anm` (sprites and animation), `.ecl` (enemies and patterns),
  `.std` (3D backgrounds), `msgN.dat` (dialogue), `.end` (ending), `.pos` (music loop points).
- **Sound:** 26 WAV effects (22 kHz). The music comes as 17 MIDI files (`MD`) or 17 streamed WAVs in `bgm/`
  (44.1 kHz stereo, 310 MB, about 29 minutes), with `.pos` giving each track's loop start and end in samples.
- **Object pools on PC:** the managers alone are about 2.5 MB, more than the console's RAM:
  BulletManager 1006 KB (640 bullets of 1476 bytes, 64 lasers), EnemyManager 976 KB (256 enemies of
  3784 bytes), EffectManager 195 KB, ItemManager 166 KB, AnmManager 135 KB. Every one of those objects
  embeds one or more `AnmVm`s (272 bytes each: float state and D3D matrices).

## Decisions so far

- **C on the ice-fairy SDK** (newscc, MIPS compilers 2.11): no C++, no FPU, so the logic moves to fixed
  point. That means we don't aim for replay or RNG compatibility with the PC version; play should
  feel the same, not reproduce PC replays bit for bit.
- **The decomp's `master` (CC0) is the reference.** We don't use the GPLv3 `portable` branch.
- **No game data in the repo.** Every converter reads the player's copy and writes to the ignored `gen/`;
  the disc image is built locally the same way.
- **Screen: 320×240 (240p), everything at exactly half scale** (decided 2026-12-25). The 384×448 playfield
  becomes 192×224, with square pixels. The HUD gets the remaining 128 px on the right. Bullets and
  hitboxes keep their true scaled sizes: enlarging bullets would change the difficulty, so the 8 px
  pellets become 4×4. A stage's textures at half scale are about 250 KB at 8 bpp, well within the 724 KB
  free. 480i was measured and rejected for this game (below).
- **Alpha in three levels per texel.** On the PSX, a semi-transparent textured primitive blends only the
  texels that have the STP bit set; the rest draw opaque, and 0x0000 is not drawn at all. So each texel
  can be transparent, half-blended (50/50) or opaque. Additive sprites (glows, the big bullets, whose
  centres are black) use the GPU's add mode directly, with colour premultiplied by alpha offline. The
  contact sheet showed 1-bit alpha leaves jagged rims on glowing bullets; three levels don't.

- **Music as XA from the `bgm/` WAVs** (decided 2026-12-25), looped at the `.pos` points by re-seeking the
  stream.
- **Converted data comes over the board during development** (decided 2026-12-25): programs read `gen/`
  through `host.h` (`psx_run` with `files` set to `gen/`), so a changed converter shows up on the next run
  without building a disc. CD loading comes later with the same file layout.
- **Item icons get a plain letter stamped on them** (decided 2026-12-25): theirs don't survive halving.
  The box and colours come from the game at build time; the 3×5 letters are ours, in `tools/convert.py`.

## Measured on the console

`tests/i480` on the SCPH-5501 (2026-12-25), etama3's bullets (8 to 32 px, 8 bpp, three-level alpha) moving
over the playfield. Scanlines per field (263 = 1/60 s), CPU and GPU measured one after the other:

| What | 480i, full size | 240p, half size |
|---|---|---|
| 640 bullets as sprites (GP0 66h), half-blended | 147 | 22 |
| 640 bullets as rotated quads (GP0 2Eh), half-blended | 251 | 116 |
| one background layer (1:1 tiles) over the playfield | 98 | 39 |
| two background layers | 189 | 70 |
| 320 rotated bullets + one layer | 212 | 94 |

- **480i field rendering** (one 640×480 buffer, E1 bit 10 clear) draws only the hidden field's lines, for
  sprites and polygons alike; drawing all lines costs 1.4 to 2× more. Still about twice 240p's pixel
  work, 384 KB of VRAM free instead of 724, and an overrun tears the single buffer where 240p would just
  slow down. Rejected for EoSD; worth having in the SDK for lighter programs.
- **Quads cost about 0.18 lines each at 240p, whatever their size** (two triangles' setup each). Round
  bullets look the same unrotated, so they are drawn as sprites; only pointed bullets (rice, kunai,
  arrowheads) and scaled spawn effects need quads.
- **Textured rectangles (GP0 64h–67h) that start at an odd U are wrong in 8bpp:** every texel whose U is a
  multiple of 8 is drawn as U−1. Polygons are exact, and so is a rectangle at an even U, at any screen X.
  The converter puts every sprite at an even U. (`tests/sheet`, 2026-12-25.)
- **The CPU is the real limit:** moving 640 bullets and writing their packets took 177 lines (about 600
  cycles a bullet) in newscc's C, before any game logic, at either resolution. The hot loops will be
  hand-written assembly in `.s` files (the 2.11 compiler has no inline assembly), with hot data in the
  1 KB scratchpad.

## Phases

Each phase ends with something that runs on the SCPH-5501 and a screenshot taken through the board.

### 1. Asset pipeline
- `tools/unpack.py` (done).
- `tools/convert.py` (done): every ANM sheet to `gen/anm/NAME.spt` and every picture to `gen/bd/NAME.bd`,
  in 15 s. Overlapping sprites are halved together and packed at even U; four alpha levels; 8bpp with up
  to eight palettes a sheet (the bullets need eight to reach 37 dB) and three CLUT variants each (normal,
  additive, fade); stamped items. The scripts go along unconverted until phase 2 decides their form.
- `tools/preview.py` (done): draws a `.spt` by the GPU's rules.
- `tests/sheet` (done): the console loads a sheet over the board and draws it with rectangles or polygons;
  its screenshot matched the preview to the pixel for etama3 and stg6enm, at even and odd X.
- Not yet: 4bpp (VRAM is ample at 240p, so it waits for a need), 16bpp is written but no sheet uses it.

### 2. Sprites on screen
- `src/anm.c` (done for 2D): `AnmManager`/`AnmVm` in fixed point. The converter compiles each script's
  floats ahead of time (positions and scales 16.16, angles as binary angles, 2^32 a turn), so the
  interpreter is a straight port of `RunAnm`. Positions stay in PC pixels and are halved when drawn.
  Sprites at scale 1 draw as rectangles; scaled, flipped or rotated ones as quads.
- Colour: modulation by vertex colour; the colour op add (menu highlights) by tinted copies of the CLUT,
  made on first use. Screen fades darken the backdrop instead of drawing a black rectangle over it,
  which is the same and costs nothing.
- Alpha: additive sprites scale their vertex colour, which is exact. Normal sprites can only be drawn
  three ways (not at all, 50%, opaque), and any scheme that switches between them makes the background
  jump by half somewhere in a fade (simulated against exact blending). So a fading sprite mixes two of
  them pixel by pixel: a first rectangle marks an 8x8 ordered pattern with the GPU's mask bit, and the
  sprite's passes skip or cover the marked pixels. 16 levels, averaging to the exact alpha, no flicker;
  one or two extra rectangles a fading sprite. Caveat: a semi-transparent texel drawn earlier leaves the
  mask bit set where it lands, so a later fading sprite gets its 50% pass there instead of opaque.
- `src/title.c` (done): the title screen and main menu from `MainMenu`, with the cursor, highlight, fades
  and exit animations, on the console at 16-33 lines of CPU and 130-139 of GPU a frame. Choosing an item
  plays the exit and returns to the title until the next screens are ported.
- `tools/padscript.py` scripts the pad from the host and can end a run at a given frame, for screenshots.
- Controls (decided 2026-12-25): in play, cross shoots, square bombs, R1/L1 focus, start pauses, select
  skips; in menus, cross or start confirms, circle goes back. Two layouts in `src/input.c`.
- Not yet: 3D sprites (the stage backgrounds' `Draw3D`), texture scroll, text drawn into textures.

### 3. Playable stage 1 (no background, no sound)
- Port `Player`, `BulletManager` (bullets, lasers), `EclManager` and `EnemyEclInstr`, `EnemyManager`,
  `ItemManager`, `EffectManager`, collision, `Rng`, `GameManager`.
- **Slim the pools** to fit RAM: drop the embedded per-object `AnmVm`s where a sprite index and a frame
  counter do, and size pools from what the scripts really spawn (measured, with an on-screen high-water
  mark).
- Budget: 60 fps with 640 bullets means about 880 CPU cycles per bullet per frame, if the bullets took
  the whole frame; the bare loop in C already takes 600. The bullet and laser update, collision and the
  packet writer are assembly from the start, measured against the C version with a bullet-storm test.
- **Bullet-storm test (`tests/bullets`), measured:** about 628 bullets in the game's common case (move,
  bounds, graze and hit box, timer; drawn as sprites, rice bullets as rotated quads). Lines of 263:

  | | C | assembly |
  |---|---|---|
  | update | 44.5 | 32.2 |
  | packets | 40.9 | 32.0 |
  | worst CPU frame | 88 | 65 |
  | GPU | ~90-110 | ~90-110 |

  Both versions compute the same results, checked byte for byte on the console. The assembly gains
  only about 25%: at about 110 cycles a bullet both wait on main RAM (the CPU has no data cache).
  The next gains are a smaller hot struct and the 1 KB scratchpad, not instruction scheduling.
  Bullets keep their quad's corner offsets, worked out when they turn, so drawing is additions; sprites
  carry ready-made packet words (`AnmSprite.tex_rect` and the rest).
- **The player (`src/player.c`), done:** a port of `Player.cpp` in fixed point: movement with the PC's
  direction rules and speeds, focus, the options' focus animation, the spawn and invulnerability states,
  and all four shot types' tables, generated from the decomp's `BulletData.cpp` by `tools/genshot.py`
  into `src/shotdata.c` (code, not game data). Velocities and angles are worked out on the host, so
  firing needs no trigonometry. Start on the main menu begins a game on an empty, clipped playfield
  (`src/game.c`); test controls until items and the character select exist: L2/R2 power down/up a
  level, select changes the shot type.
  Not yet: bombs, death (needs enemy bullets), homing on enemies, Marisa B's lasers, shot sounds.
- **Enemies, bullets, lasers, items, effects, done** (`src/enemy.c`, `bullet.c`, `item.c`, `effect.c`,
  `gm.c`): the ECL interpreter and enemy manager, all bullet aim modes and effects, lasers with their
  rotated hit test, items with the PC's collection rules and rank changes, particles. Stage 1 plays to
  the end of Rumia's fight with no opcode left unhandled.
- **Bombs, done** (`src/bomb.c`, from `BombData.cpp`): all four, with the death-bomb window, bullets in
  a bomb's reach turned into stars, the damage rules during spell cards, and drops pulled straight in.
  The playfield darkens in steps (50%, then 75% for the PC's 69%): the GPU's blend can only halve.
  Not yet: the bomb's name and portrait (HUD), sounds, the screen shake.
- Not yet in phase 3: later stages' special moves (`EX_INS_CALL`, from Stage 2), spell card names and
  bonuses (with the HUD), the boss orbit effect, sounds.
- **Measured in the game (Stage 1, Hard midboss spell card, the heaviest so far):** the PC-style sprite
  path costs about 400 cycles for the shortest case and 900 for the general one, so a frame with 136
  bullets, mostly spawning or rotated, took about 390 lines of CPU, and a burst of 200 spawning bullets
  took 315 lines of GPU. Those frames show as slowdown, as heavy moments do on the PC. Done so far: spawn
  flares (big, faint, short-lived) draw additively with their colour scaled by alpha, one primitive
  instead of a dithered pair (exact over dark backgrounds); opaque unrotated sprites take a short path;
  the bullet layers are sorted in one walk; each bullet keeps its rotated corners until it turns (checked
  pixel for pixel against the long way).
- **Stage 1's rules, done:** the shown score rolls up to the real one and extends go by it (10, 20, 40
  and 60 million); spell card capture bonus (the card's score plus a tenth per second left); dialogue
  scripts run for their timing and effects (`src/msg.c`; no shooting or bombing during them, the timeline
  waits on them, Select skips, x advances), with the words and portraits left for phase 5 and a
  placeholder line meanwhile; the stage clear with its bonus, then the next stage with lives, bombs,
  power and score kept; the continue menu (3 credits, the score restarting at the number used; No goes
  back to the title). Checked on the console: Stage 1 clear at frame 9111 with the expected bonus, Stage
  2 loading after it, a continue, and No. The stage clear and continue menu are drawn in the SDK's text
  until the HUD's sprites come; the continue menu's darkening lands under the sprites. Shot types
  change with Select while paused (Select alone now skips dialogue).
- **Stage 1's visuals, done:** Marisa B's lasers (from her options to the top, fading on their timer);
  the boss's orbiting lights (Effect_BossOrbit as a 2D rotation about the tilted axis; Rumia's are
  black and greys, so all but invisible, as on the PC); the spell card background (one tile of effN,
  repeated and scrolled by `anm_draw_tiled`, the converter rolling a lone over-size sprite's texture to
  one tile); the screen shake (the PC moves the game's viewport: here the region's origin moves by half
  that and the clip follows; the bullet packer takes the origin from its context, checked pixel for
  pixel).
- **Dialogue, done (Stage 1 checked):** text in English from the player's thcrap patch, in its OFL font
  Touhou Biolinum at 11 px (chosen on the TV over 8 and 10; the PC's 15 px is 7.5 here and illegible).
  `tools/msgtext.py` renders each line at build time (4x, box-filtered, 3 alpha levels, the PC's
  shadow) to a 4bpp bank, gen/msg/msgN.txb, and the converted script names a line by its index.
  thcrap keys a box by its first line's time and order (`135_0`, intro lines `135_h1_0`); every line of
  all 7 stages matched. Run the converter with `--thcrap DIR` or `$EOSD_THCRAP`. At run time msg.c
  uploads a line to one of four VRAM slots and draws it with a text CLUT whose entries carry their own
  50% (STP) bit. The box is wider and taller than the PC's (180x28 against 144x24 at half scale) to
  hold 11 px lines; lines in stages 4-6 run to 204 px and will need squeezing. Portraits load per stage
  (Gui::LoadMsg's sheets); CLUTs now have three columns at y 480 (96 rows) to hold them.
- **HUD, done (Stage 1 checked):** `src/hud.c`, from Gui::DrawGameScene, UpdateStageElements, Gui_OnDraw
  and AsciiManager: the frame and side panel (front.anm) with the logo, labels, stars and power gauge;
  numbers in the ascii font; the boss's name, bar, life count and timer in the PC's colours; the BONUS,
  Full Power Mode and Spell Card Bonus banners; score popups (128 of them against the PC's 515); the
  stage clear in the ascii font. The panel keeps the PC's own economy: drawn whole while its scripts
  run and for two frames after a shake or the cheat's toggle, otherwise only the rows that change, each
  over its strip of clean background. frame_clear_area (SDK) clears only the field so the rest stays.
  With `--thcrap` the converter takes the English patch's replacement images (front, ascii, title,
  select, result and others, 25 in all), colour and alpha both, as thcrap does.
  VRAM: the sheets now have eight texture pages: two under the text slots (x 512-767, y 256-479) and
  two that share the title's backdrop area (x 512-767, y 0-255), which the game doesn't use.
- **Stage background, Stage 1 checked (phase 4):** `src/stage.c` (+ `stageasm.s`), from Stage.cpp and
  SetupCamera. `tools/std.py` turns the .std into gen/st/stageN.stb (all its geometry is whole numbers in
  16 bits; the camera script 16.16). The GTE projects the quads with the PC's camera (30 degree view,
  836 px off, turned by the script's facing); the PC's projection, worked in Python, lands on the
  console's tile edges. Fog is the PC's linear table fog on eye depth, as the corners' colours going to
  black (exact for a black fog; Stage 1's is (16,0,32)); a coloured fog wants a second, additive pass.
  Cost, Stage 1 Normal: about 70-85 lines a frame (cull 11-15, GTE 17-21, packets 30-36, ~200 quads).
  What made it so: quads' scripts are static, so every quad's corners and texture words are worked out
  once per object and the GTE's translation places each copy; placements wholly beyond the far plane
  are skipped before any projection, quads beyond it after (both the fog's colour, as the cleared field
  is); the packet loop is assembly. Left: textures are the half-scale sheets, magnified about 2x near
  the bottom; no depth sort within a layer (the PC has a z-buffer). If it must get cheaper: draw it
  every other frame into the free VRAM at (320,0), 192x240, and copy it to the (shaken) field.
- **Name banners, done (Stage 1 checked):** `src/banner.c`, from ShowBombNamePortrait, ShowSpellcard,
  DrawStageElements and MSG_MUSIC: the bomb's and spell card's names on their bars with the portraits,
  the stage's title with "STAGE N", the songs' titles. `tools/names.py` renders them per stage into
  gen/msg/namesN.txb from the patch's spells.js, stages.js, themes.js and stringdefs.js (only the
  stage's own spell cards, found in its ECL, to keep the bank under 24 KB); lines wider than the field
  are squeezed (two of Extra's). text.anm's scripts move them as on PC; anm_load now takes render-target
  sheets (scripts only). Draw2D sprites are in screen coordinates, Draw3D ones in the game region's: the
  titles follow the shake, the banners don't (as the PC). The text fades in three steps (a CLUT pair).
- **Sound effects, done:** the 26 WAVs become one SPU ADPCM bank (`tools/sfx.py`, 354 KB, in gen/),
  uploaded in 16 KB pieces at start. `src/sound.c` keeps the PC's rules: 32 sounds, each its own
  recording and volume (g_SoundEffects, centibels to linear), restarting itself on its own voice; at
  most 3 distinct sounds queued a frame, started together at its end. Voices 0-22 are the sounds',
  23 the cheat's chime. Not yet: the bosses' special moves' sounds (those moves aren't ported).
- **Never call printf from the frame's code:** it runs on the scratchpad stack, and the BIOS printf deep
  in a script ran it into the expansion port (a crash, sp 0x1F7FFFD8). `note()` queues a message and
  the main loop prints it.
- **Performance, done (measured on Lunatic, invincible, the whole stage):** TV frames lost to slowdown
  went from 569 to 82, nearly all of those in a bomb during Rumia's fight; the worst frame from 719 lines
  of CPU to 277. What did it, biggest first:
  - **The C stack in the scratchpad** (`src/scratch.s`, `on_stack`): with no data cache, every spill,
    saved register and call frame costs a trip to RAM; on the scratchpad, one cycle. The frame's update
    and draw run there. Stage 1 with a bomb reaches 772 of 992 bytes; below the scratchpad is the
    expansion port (the board), so a canary in its last 128 bytes is checked every frame.
  - **Pipelining:** the GPU draws a frame while the CPU makes the next (before, the frame cost the sum).
  - **The common bullet by hand** (`src/bulletasm.s`): fired bullets without moving extras moved and
    tested against the player, and plain ones written into the list, each stopping at the first bullet
    it cannot finish for the C to take. Pixel for pixel the same as the C. Offsets checked at start.
  - **The C's quick tests:** a fired bullet is tested against the player's graze box inline before any
    call (the calls looped over the bomb regions for every bullet, every frame); the spawn-effect bits
    no longer send bullets the long way.
  - **Flares and fade-outs** stacked where they coincide (one draw at the stack's alpha) and drawn
    additively, from kept corners; dithered sprites' mask commands folded into two or three list nodes.
- **What costs now** (Rumia on Lunatic, 392 bullets): turning bullets the long way (~1,000 cycles each:
  a sine, a cosine and two divisions a frame), the C loop's own share, the player's homing amulets
  (they turn every frame), effects. A bomb on a full screen (every bullet to a star at once) still costs
  about 50 TV frames.
- **Measuring:** the game's profile prints at a pad script's stop: the worst frame by part, and frames
  lost to slowdown per 250-frame stretch. Root counter 2 counts CPU cycles for closer looks (the 16-bit
  counter wraps at 65,536: count in eighths for anything longer).
- **Constant alpha below 50% shows as a stipple grid** (the dither, made to hide fades, is permanent on
  a sprite that stays faint; e.g. Reimu A's homing amulets). To decide: keep it, or draw such sprites
  additively with scaled colour like the spawn flares (smooth, but too bright over a light background).
- **A list node must be at most 16 words.** Larger linked-list nodes are corrupted on the SCPH-5501
  (64 words drew nothing; 252 drew garbage and hung the GPU). Hand-written loops write one node per
  primitive with the SDK's `prim_open`/`prim_close`.

### 4. Stage backgrounds
- `.std` stages: the 3D scenery with the GTE, fog with its depth cueing, scrolling camera as in `Stage`.

### 5. HUD, dialogue and text
- `Gui` (score, lives, bombs, power, boss bar, spell card names), `AsciiManager`, the `msg` dialogue with
  faces, the stage title cards.
- Japanese text: the game draws some strings with GDI (`TextHelper`, `text.anm` render targets).
  Those need prerendering by the converter, or a font of our own.

### 6. Sound
- Effects: the 26 WAVs to SPU ADPCM (ice-fairy's encoder), on the SPU like Freeze the Frogs.
- Music: XA streams with loops, the SDK's `cd_stream`. The music room needs the comment text (`musiccmt.txt`).

### 7. The whole game
- All six stages and Extra, bosses and spell cards, continues, the ending, staff roll, results, music room,
  practice. High scores and unlocks on the memory card in place of `score.dat`.
- **Replays, in RAM (`src/replay.c`):** the last game, played back from the main menu's Replay (refused
  with the cancel sound until a game has been played since power-on). A replay is the game's start (the
  random numbers' state, difficulty, shot, practice stage, the lives and bombs options) and each frame of
  play's buttons, as runs: 12,288 runs in 48 KB. Recorded in `game_update` after the pause and continue
  menu, the pause button left out; the pause code's invincibility rides as bit 15. While recording, the
  game sees the presses a playback will make (a button pressed during a pause counts on the first frame
  after). A continue ends the recording, as on PC. Start on the pad stops a playback; nothing it does is
  recorded as a result. Checked on the console: a Stage 1 game with moves, focus, a bomb and a pause,
  quit from the pause menu, then replayed: 1,448 frames, score 127,130 and 1,728 random numbers, both
  times. Not yet: keeping replays on the memory card.
- **Done: Extra Start and the endings.** Extra unlocks when a shot type has cleared Normal or harder without
  a continue (the PC's rule), and starts the Extra stage with 2 lives, 3 bombs and no extends.
  Clearing stage 6 plays the shot type's ending (or the bad one, on Easy or after a continue), then the
  staff roll, then the results (`src/ending.c`, from `Ending.cpp`). `tools/ending.py` turns each `.end`
  script into ASCII commands with its lines in English from the patch's `.end.jdiff`, rendered at 10 px;
  thcrap's `<c$Name:$12345678>` becomes a speaker column. The ending reads the game's keys: Shot hurries a
  line, Skip runs it fast once that ending has been seen. Fades to white dim the picture and add white
  (exact for the picture); fades to black subtract.
- The backdrop's VRAM is a 256-row ring at (320, 0): the staff roll's 320x390 picture shows its bottom 240
  rows first and uploads the rows above as it scrolls, from the load buffer. The fade dither moved to
  (320, 256) to make room.
- **Performance pass, bullet clears.** A clear (spell card start, end or timeout) used to copy each bullet's
  172-byte despawn animation (about 400 cycles a bullet, uncached) and run it per bullet: Flandre's first
  card change on Extra took 816 lines. Bullets of a type cleared in the same update now share one
  animation (`DGroup`, 24 of them, run once a frame, freed when it ends or when no bullet has run it for two
  updates) and keep only their own sprite; they draw straight into the open batch (`draw_despawn`), additive
  with their colour scaled by alpha. Same frame: 480 lines (the cancel 197 to 29, the bullet update 266 to
  77). Spawning costs about 1,500 cycles a bullet (the template copy, divides, calls); not yet worth
  hand-written code. Popup digits divide by multiplying; a full item pool stops scanning for the frame.
- **Item floods.** A card's end or timeout turns every bullet into a star item (up to the pool's 512), all
  flying to the player. Each item's steering went through an angle and back (atan2, then sine and cosine,
  about 490 cycles); `fx_dir8` scales the vector to 14 significant bits and multiplies by a tabled inverse
  square root (within 0.002 pixels a frame of exact). Items draw through `anm_draw_fast`'s rectangle. At 512
  items: update 178 lines to 102, draw 152 to 79; frames lost to Patchouli's first timeout, 33 to 4.
- **Copying a vm is dear.** 172 bytes through uncached memory with the write buffer full: about 610 cycles,
  measured, against 480 for restarting its script (`anm_set_script`), which leaves the same state when the
  script's first frame draws no random numbers (no bullet or item script does). Items restart theirs;
  bullet spawns copy the template after all, because a spawn runs deep inside an enemy's script and the
  restart's three extra call frames took the scratchpad stack within 116 bytes of its end in Stage 6.
- **The I-cache decides as much as the code.** It is 4 KB and direct-mapped: a loop and a function it calls
  every pass, at addresses equal modulo 4 KB, evict each other on every call. A change in `anm.c` that only
  moved code took the effect update from 53 lines a frame to 75. The hot sprite loops and their callees
  (`anm_run_quick`, `effects_update`, `effects_draw`, the quad writer `anm_quads_*`, `lasers_draw`) now sit
  together in `effect.c`, under 3 KB; `tools/icache.py`, run after each link, warns when a listed pair
  shares lines.
- **Remilia's first card** (Stage 6): bat sparks fill the 256-slot effect pool, and up to 48 lasers each
  draw a body and a glow. `anm_run_quick` does a sprite script's idle frame (nothing due; the per-frame
  steps; an alpha-only fade) without `anm_run`; additive sprites, scaled or turned, are written straight
  into one list run, word for word as `emit` would. Frames 6750-7150 on Normal: effect update 73 lines to
  53, effect draw 72 to 47, bullet draw (lasers included) 70 to 53; frames 0-7160 lost 260 to 17, and
  0-9000 694 to 30. `run_ecl`'s frame went from 272 bytes to 184 (the laser and
  enemy-creation instructions' locals moved out).
- **Spawn flares in streams** (Sakuya's knives, Stage 5): bullets fired one after another spawn a pixel or
  two apart at different points of their fade, so their flares don't stack, and each went the long way
  (`draw_one`). A faint flare is the same additive quad a fading-out bullet is (`draw_addq`), so lone and
  stacked flares now go into the open bullet batch; stacking is tried before the batch is closed (a
  closed batch sent the next plain bullet the long way too). Stage 5 Normal, frames 0-2900: 112 TV frames
  lost to 69, the frame at 2900 pixel-identical.
- **Spawning bullets on the quick path.** Their spawn animation shrinks them by a scale interpolation, which
  sent every one through `anm_run`'s full frame. `anm_run_quick` now does that interpolation as `anm_run`
  does (`anmquick.h`, a static copy beside each caller: effects, player shots, bullets). Stage 5 Normal,
  frames 0-2900: 71 TV frames lost to 49; the frames at Stage 5's 2900 and Stage 6's 7160 pixel-identical.
- **Turned sprites' corners** take four products instead of sixteen (hw cos, hh sin, hh cos, hw sin, then
  sums with signs: the same integers), in `anm_corners`, `anm_draw_2d_rotated` and `anm_quads_add`; the
  background's per-copy cull keeps its corner arrays on the (scratchpad) stack. Stage 6 Normal, frames
  0-7160: 28 TV frames lost to 20; Stage 5, 0-2900: 49 to 47; both reference frames pixel-identical.
- **Extra** (Normal, 0-17000, measured before those two): 491 TV frames lost, about 300 of them in
  16000-16500 under Flandre, where the effect pool sits full of dim sparks (255: 54 lines to update, 48 to
  draw), 377 bullets (126 lines) and the background (62): about 360 lines of 263.
- **Where it stands** (Normal, invincible, scripted, TV frames lost to slowdown): Stage 4 0-9000: 30.
  Stage 5 0-9000: 108 (370 before this pass), the worst stretch 42 at 7750, where 280 bullets spawn in a
  frame. Stage 6 0-7160: 20. Extra 0-9000: 12; 16000-16500 (Flandre): about 300, the effect pool full of
  her dim sparks (see above). Left: the effects' loop by hand, the spawning bullets' draw, the
  background's projection.
- **Flandre's dim sparks, capped at 150** (`DIM_SPARK_CAP`, effect.c). Agreed as a downport trade-off.
  A dropped effect (the cap, or a full pool) still draws the random numbers a kept one would (its script's
  random sprite at once, its movement's in the next update), so the patterns don't shift: before that,
  the capped run's spell cards ended on other frames. Extra, invincible, 0-16240, same timeline both ways:
  333 TV frames lost to 202; 15750-15999 120 to 58, 16000-16249 96 to 41; effects in the worst frame 59/46
  lines (update/draw) to 45/37. Frame 16240: 3,582 pixels differ (4.7%), all in the haze above and about
  her, 35/255 on average; bullets, enemies and HUD identical. About 100 frames of slowdown remain there,
  mostly her bullets.
- **Memory.** The SDK's GPU list was 256 KB (two pipelined halves); the busiest frame measured used 7,300
  words. `build.sh` sets 80 KB halves (`SDK_CFLAGS=-DPK_WORDS=40960`): 96 KB back, the program now ending
  near 0x801D8000. `main.c` prints the list's high water after a test run.
- **Stage 5's background** is the steady cost there: 145 copies of its objects, 36 near enough to test and
  16 visible, 125 quads with the fog pass: 70-78 lines a frame. The cull's eight-corner test runs cold in
  the I-cache for each copy. (Its timers dropped readings across a counter reset only from now on: the
  earlier cull numbers in test output were unreliable.)
- Measuring: `padscript.py --window=A-B` averages each part of the frame over frames A to B, and counts
  which path each bullet took (C, the packer, flares) in the window and in the worst frame.

### 8. The disc
- **Done, tested in PCSX-Redux:** `tools/disc.py` writes `build/disc/eosd.bin`/`.cue` (about 29 minutes,
  131,600 sectors) with ice-fairy's `mkdisc.py`: SYSTEM.CNF, EOSD.EXE, EOSD.DAT and MUSIC1-3.XA. Built
  locally only, from the player's copy; never distributed.
- `tools/pack.py` packs `gen/` (less `gen/test/`) into EOSD.DAT: an index of (FNV-1a hash of the path,
  first sector, size), each file on whole sectors of its own; 175 files, 6.1 MB.
- `src/fs.c` is every load's way in (`fs_load`, `fs_open`/`fs_read`/`fs_seek`): the host over the board
  while one serves, else the disc. Whole sectors go by DMA straight into place, pieces through a one-sector
  buffer. A read while music plays pauses the XA stream and starts it again where it was (`music_hold`,
  `music_release`): a gap of a second or so, at loads. The music's Pause now waits for its second answer:
  a read sent before it took that INT2 for its own and came back short.
- `padscript.py --disc` makes the files come from the disc in the drive although the host serves: a disc
  build tested with the monitor's pad scripts and screenshots, on the console or in Redux.
- Still to check on the console: a burned disc booted by itself, and the music's resume after a read.

## Upstream, in ice-fairy

- **A 480i mode in the SDK**, chosen at build time (an `#ifdef`), for programs lighter than this one: field
  rendering as in `tests/i480`, with the clear done by a primitive (GP0(02) ignores the field restriction).

- **Done:** `prim_open`/`prim_close`, and the 16-word node limit noted in `gpu.h` (ice-fairy 8e39bd9).

## Risks to retire early

- **CPU time** for bullets plus the ECL interpreter at 60 fps (phase 3): 640 bullets cost about 65 lines
  of 263 in assembly, leaving about 200 for everything else.
- **RAM**: the pools, the scripts (about 450 KB raw), the EXE and the CD buffers in 2 MB (phase 3).
- **The decomp's coverage** is not a risk: `config/implemented.csv` lists 509 functions against 507 game
  functions in `config/mapping.csv` (the rest of the mapping is the C runtime and libraries).
