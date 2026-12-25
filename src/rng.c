#include "rng.h"

u16 rng_seed;
u32 rng_count;

u16 rng_u16(void)
{
    u16 a = (u16)((rng_seed ^ 0x9630) - 0x6553);

    rng_seed = (u16)(((a & 0xC000) >> 14) + a * 4);
    rng_count++;
    return rng_seed;
}

/* The PC computes GetRandomU16() << 16 | GetRandomU16(); which call comes first is up to its compiler.
   Taken here as left to right: to be checked against the binary before replays depend on it. */
u32 rng_u32(void)
{
    u32 hi = rng_u16();

    return hi << 16 | rng_u16();
}
