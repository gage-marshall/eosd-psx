/*
 * Sound effects (the decomp's SoundPlayer): each of the game's 32 sounds plays one of its 26 recordings
 * at its own volume, restarting itself when played again. Calls during a frame are queued, at most 3
 * distinct sounds, and start together at its end (PlaySoundId, PlaySounds). The recordings are one SPU
 * ADPCM bank, gen/sfx.bin (tools/sfx.py), loaded at start into SPU RAM.
 */
#ifndef SOUND_H
#define SOUND_H

#include "types.h"

#define SOUND_SHOOT                  0
#define SOUND_SHOOT_2                1
#define SOUND_ENEMY_DIE              2
#define SOUND_ENEMY_DIE_2            3
#define SOUND_PICHUN                 4
#define SOUND_CHARGE                 5
#define SOUND_CHARGE_2               6
#define SOUND_BULLET                 7
#define SOUND_BULLET_2               8
#define SOUND_BULLET_3               9
#define SOUND_MENU_SELECT            10
#define SOUND_MENU_CANCEL            11
#define SOUND_MOVE_CURSOR            12
#define SOUND_FANTASY_SEAL_START     13
#define SOUND_SPELLCARD              14
#define SOUND_FANTASY_SEAL_ATTACK    15
#define SOUND_LASER                  16
#define SOUND_LASER_2                17
#define SOUND_BOSS_DIE               18
#define SOUND_MASTER_SPARK           19
#define SOUND_ENEMY_HIT              20
#define SOUND_ITEM_COLLECT           21
#define SOUND_BULLET_4               22
#define SOUND_BULLET_5               23
#define SOUND_BULLET_6               24
#define SOUND_SPARKLE                25
#define SOUND_SPARKLE_2              26
#define SOUND_SPARKLE_3              27
#define SOUND_EXTEND                 28
#define SOUND_TIMER_WARNING          29
#define SOUND_GRAZE                  30
#define SOUND_POWERUP                31

int sound_init(void);       /* the SPU, and the bank from the host: 0, or -1 without it (then silent) */
void sound_play(int id);    /* queue a sound for the frame's end */
void sound_flush(void);     /* start the frame's sounds */
void sound_chime(void);     /* the cheat's chime, on a voice of its own */

#endif
