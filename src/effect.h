/* Particles: the decomp's EffectManager. Their scripts are etama4's (0x29d on), loaded by bullets_init. */
#ifndef EFFECT_H
#define EFFECT_H

#include "types.h"

#define PARTICLE_POP            0
#define PARTICLE_SWIRL          1
#define PARTICLE_POP_LARGE      2
#define PARTICLE_BOMB_FLASH     3
#define PARTICLE_SPARK          4       /* + SPARK_TYPE_ for the coloured and small ones */
#define PARTICLE_SPARK_RED      5
#define PARTICLE_SPARK_GREEN    6
#define PARTICLE_SPARK_BLUE     7
#define PARTICLE_SPARK_SMALL    8
#define PARTICLE_FLASH          12
#define PARTICLE_BOSS_ORBIT     13
#define PARTICLE_SPELL_BG       16
#define PARTICLE_GLOW           17
#define PARTICLE_DIM_GLOW       18
#define PARTICLE_DIM_SPARK      19

#define MAX_EFFECTS             256     /* the PC has 512; past this, sparks are dropped */

typedef struct {
    s32 x, y, vx, vy, ax, ay;
    s32 ox, oy, dx, dy;                 /* offset and direction, for the attracting glows */
    s32 timer;
    s8 used, id, fading, fade_timer;
} EffectState;

extern int effect_count;

void effects_init(void);
/* SpawnParticles: count of them at (x, y) in the game region, tinted 0xAARRGGBB */
void effect_spawn(int id, s32 x, s32 y, int count, u32 tint);
void effects_update(void);
void effects_draw(void);
void effects_debug(void);

#endif
