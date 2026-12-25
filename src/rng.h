/* The game's random numbers (the decomp's Rng): the same sequence as the PC, for replays. */
#ifndef RNG_H
#define RNG_H

#include "types.h"

extern u16 rng_seed;
extern u32 rng_count;
u16 rng_u16(void);
u32 rng_u32(void);
#define rng_u16_range(n)    ((n) ? rng_u16() % (n) : 0)
#define rng_u32_range(n)    ((n) ? rng_u32() % (n) : 0)

#endif
