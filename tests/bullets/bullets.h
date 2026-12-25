/*
 * The benchmark's bullets: the fields the common case touches, laid out for hand-written assembly
 * (bullets_s.s uses these offsets). Each bullet keeps its quad's corner offsets, worked out when its
 * heading changes, so drawing one is additions.
 */
#ifndef BULLETS_H
#define BULLETS_H

#include "types.h"
#include "anm.h"

#define MAX_BULLETS 640

#define BF_GRAZED   1
#define BF_ROTATE   2

typedef struct {
    s32 x, y;           /*  0  game region, PC pixels, 16.16 */
    s32 vx, vy;         /*  8 */
    s32 angle;          /* 16  heading, binary angle */
    AnmSprite *spr;     /* 20 */
    s32 hw, hh;         /* 24  half the sprite's PC size, 16.16 (bounds) */
    s32 g;              /* 32  half the hit size, 16.16 */
    s32 off[4];         /* 36  quad corners from the centre, PSX pixels, as XY words (Y * 65536 + X) */
    u16 timer;          /* 52 */
    u8 state;           /* 54  0 free */
    u8 flags;           /* 55  BF_ */
} Bullet;               /* 56 bytes */

typedef struct {
    s32 x, y;           /*  0  the player's hitbox centre, 16.16 */
    s32 hw, hh;         /*  8  its half size */
    s32 graze, hits;    /* 16 */
} Player;

void bullet_corners(Bullet *b);         /* after the heading or sprite changes */

/* move, bounds, graze and hit: the number of bullets alive afterwards */
int bullets_update_c(Bullet *b, int n, Player *pl);
int bullets_update_s(Bullet *b, int n, Player *pl);

/* write each drawn bullet as its own list node at p (a rectangle 5 words, a quad 10, tags linked to
   the next node), for prim_close; *last is the last tag written, or 0. Returns the word after. */
u32 *bullets_pack_c(Bullet *b, Bullet *end, u32 *p, u32 **last);
u32 *bullets_pack_s(Bullet *b, Bullet *end, u32 *p, u32 **last);

#endif
