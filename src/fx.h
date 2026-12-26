/*
 * Fixed-point math for the game's floats. Positions, speeds and the scripts' float variables are
 * 16.16; angles as the game keeps them (radians) are 16.16 radians too, so a script's arithmetic on
 * them works unchanged. Drawing and sine/cosine want binary angles (2^32 a turn): fx_ba converts.
 */
#ifndef FX_H
#define FX_H

#include "types.h"

#define FX_PI       205887          /* ZUN_PI in 16.16 */
#define FX_2PI      411775
#define FX_HALF_PI  102944

s32 fxmul(s32 a, s32 b);            /* a * b, 16.16 (fxmath.s) */
s32 fxdiv(s32 a, s32 b);            /* a / b, 16.16; 0 for b 0 */
u32 fx_ba(s32 rad);                 /* radians 16.16 to a binary angle */
s32 fx_sin(u32 ba);                 /* 16.16, interpolated */
s32 fx_cos(u32 ba);
void fx_sincosmul(s32 *x, s32 *y, s32 rad, s32 m);  /* sincosmul: x = cos(rad) m, y = sin(rad) m */
s32 fx_atan2(s32 y, s32 x);
void fx_dir8_init(void);            /* builds fx_dir8's table (item.c) */
void fx_dir8(s32 *vx, s32 *vy, s32 dx, s32 dy);    /* (vx, vy) = 8 (dx, dy) / |(dx, dy)|; (0, 8) at 0 */         /* radians 16.16, in (-pi, pi] */
s32 fx_reduce(s32 rad);             /* ReduceAngle: into [-pi, pi] the PC's way (16 tries at most) */
s32 fx_reduce_add(s32 rad, s32 add);
s32 fx_length(s32 x, s32 y);        /* sqrt(x^2 + y^2), for distances up to about 1000 pixels */
u32 fx_isqrt(u32 v);
s32 fx_rand(s32 range);             /* Rng::GetRandomF32InRange: range times [0, 1] */
s32 fx_float_bits(s32 v);           /* the IEEE single that 16.16 v is, as its bits */

#endif
