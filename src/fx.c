/* Fixed-point math for the game's floats: see fx.h. */
#include "fx.h"
#include "rng.h"

extern short sin14tab[4096];
extern long atan16tab[257];

s32 fxdiv(s32 a, s32 b)
{
    u32 ua, ub, q, r;
    int neg = 0, i;

    if (!b)
        return 0;
    if (a < 0)
        ua = (u32)-a, neg = 1;
    else
        ua = (u32)a;
    if (b < 0)
        ub = (u32)-b, neg ^= 1;
    else
        ub = (u32)b;
    q = ua / ub;                    /* the whole part, then 16 bits of fraction by long division */
    r = ua % ub;
    for (i = 0; i < 16; i++) {
        r <<= 1;
        q <<= 1;
        if (r >= ub) {
            r -= ub;
            q |= 1;
        }
    }
    return neg ? -(s32)q : (s32)q;
}

u32 fx_ba(s32 rad)                  /* rad * 2^32 / (2 pi 65536) = rad * 10430.378 */
{
    return (u32)rad * 10430u + (u32)((rad * 387) >> 10);
}

s32 fx_sin(u32 ba)
{
    u32 i = ba >> 20, f = (ba >> 4) & 0xFFFF;
    s32 a = sin14tab[i], b = sin14tab[(i + 1) & 4095];

    return (a << 2) + (((b - a) * (s32)f) >> 14);
}

s32 fx_cos(u32 ba)
{
    return fx_sin(ba + 0x40000000u);
}

void fx_sincosmul(s32 *x, s32 *y, s32 rad, s32 m)
{
    u32 ba = fx_ba(rad);

    *x = fxmul(fx_cos(ba), m);
    *y = fxmul(fx_sin(ba), m);
}

/* 2^31 / sqrt(i 2^22) for i in 64..256: an inverse square root over [2^28, 2^30], interpolated */
static u32 rsq[193];

void fx_dir8_init(void)
{
    u32 i, n, r, b;

    for (i = 64; i <= 256; i++) {
        n = i << 22;                    /* sqrt of n, bit by bit */
        r = 0;
        for (b = 1u << 15; b; b >>= 1)
            if ((r + b) * (r + b) <= n)
                r += b;
        rsq[i - 64] = (u32)(0x80000000u / r);
    }
}

/* A speed-8 velocity along (dx, dy), as fx_sincosmul(fx_atan2(dy, dx), 8) without the angle: the vector
   scaled to 14 significant bits, its squared length brought to [2^28, 2^30) by an even shift, and the
   table's inverse square root. Within 0.002 pixels a frame of exact. */
void fx_dir8(s32 *vx, s32 *vy, s32 dx, s32 dy)
{
    s32 ex, ey, m, n = 0, sh = 11;
    u32 s, i, f, r;

    if (!dx && !dy) {
        *vx = 0;
        *vy = 8 << 16;
        return;
    }
    m = dx < 0 ? -dx : dx;
    if ((dy < 0 ? -dy : dy) > m)
        m = dy < 0 ? -dy : dy;
    while (m >= 1 << 14)
        m >>= 1, n++;
    while (m < 1 << 13)
        m <<= 1, n--;
    ex = n >= 0 ? dx >> n : dx << -n;
    ey = n >= 0 ? dy >> n : dy << -n;
    s = (u32)(ex * ex + ey * ey);       /* [2^26, 2^29) */
    if (s < 1u << 28)
        s <<= 2, sh = 10;
    i = (s >> 22) - 64;
    f = (s >> 14) & 255;
    r = (rsq[i] + (((s32)(rsq[i + 1] - rsq[i]) * (s32)f) >> 8)) >> 1;
    *vx = (ex * (s32)r) >> sh;
    *vy = (ey * (s32)r) >> sh;
}

/* atan of 0..1 (16.16) from the table, interpolated */
static s32 atan01(u32 r)
{
    u32 i = r >> 8, f = r & 255;

    if (i >= 256)
        return atan16tab[256];
    return atan16tab[i] + (((atan16tab[i + 1] - atan16tab[i]) * (s32)f) >> 8);
}

s32 fx_atan2(s32 y, s32 x)
{
    u32 ax = (u32)(x < 0 ? -x : x), ay = (u32)(y < 0 ? -y : y), mx, mn;
    s32 a;

    if (!ax && !ay)
        return 0;
    mx = ax > ay ? ax : ay;
    mn = ax > ay ? ay : ax;
    while (mx >= 32768) {           /* so mn << 16 fits */
        mx >>= 1;
        mn >>= 1;
    }
    a = atan01(mx ? (mn << 16) / mx : 0);
    if (ay > ax)
        a = FX_HALF_PI - a;
    if (x < 0)
        a = FX_PI - a;
    return y < 0 ? -a : a;
}

s32 fx_reduce_add(s32 a, s32 add)
{
    int i = 0;

    a += add;
    while (a > FX_PI) {
        a -= FX_2PI;
        if (i++ > 16)
            break;
    }
    while (a < -FX_PI) {
        a += FX_2PI;
        if (i++ > 16)
            break;
    }
    return a;
}

s32 fx_reduce(s32 a)
{
    return fx_reduce_add(a, 0);
}

u32 fx_isqrt(u32 v)
{
    u32 r = 0, b = 1UL << 30;

    while (b > v)
        b >>= 2;
    while (b) {
        if (v >= r + b) {
            v -= r + b;
            r = (r >> 1) + b;
        } else
            r >>= 1;
        b >>= 2;
    }
    return r;
}

s32 fx_length(s32 x, s32 y)         /* in 1/64 pixels: (1000 * 64)^2 * 2 fits */
{
    x >>= 10;
    y >>= 10;
    return (s32)fx_isqrt((u32)(x * x) + (u32)(y * y)) << 10;
}

s32 fx_rand(s32 range)
{
    return fxmul(range, (s32)(rng_u32() >> 16));
}

s32 fx_float_bits(s32 v)
{
    u32 m = (u32)(v < 0 ? -v : v);
    int e = 127 + 15;               /* 16.16: bit 16 is 2^0 */

    if (!m)
        return 0;
    while (m & 0xFF000000u) {
        m >>= 1;
        e++;
    }
    while (!(m & 0x00800000u)) {
        m <<= 1;
        e--;
    }
    return (s32)((v < 0 ? 0x80000000u : 0) | (u32)e << 23 | (m & 0x7FFFFF)) ;
}
