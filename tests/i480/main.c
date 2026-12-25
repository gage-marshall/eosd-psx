/*
 * i480: what does EoSD cost the GPU at 640x480 interlaced, against 320x240 at half scale?
 *
 * 480i uses field rendering: one 640x480 framebuffer with drawing to the displayed area prohibited
 * (E1 bit 10 = 0), so in interlaced mode the GPU writes only the lines of the field not being shown. The
 * whole scene is drawn again every field (60 Hz).
 *
 * Bullets are etama3's sprites (8bpp, three-level alpha): full size at 480i, the half-scale conversion at
 * 240p. They move and spin over the playfield (384x448 at 480i, 192x224 at 240p). Each configuration runs
 * for 130 fields and prints the average and worst CPU and GPU time per field in scanlines (263 = one field),
 * measured one after the other. Background layers are textured tiles mapped 1:1, covering the playfield.
 *
 * Results on the SCPH-5501 (2026-12-25) are in docs/roadmap.md, "Measured on the console".
 *
 * Needs gen/etama3.h and gen/etama3h.h:
 *   tools/mktex.py game/CM/etama3.anm gen/etama3.h --name etama3
 *   tools/mktex.py game/CM/etama3.anm gen/etama3h.h --name etama3h --half
 */
#include "psx.h"
#include "etama3.h"
#include "etama3h.h"

#define GP0     (*(volatile u32 *)0x1F801810)
#define GP1     (*(volatile u32 *)0x1F801814)
#define GPUSTAT (*(volatile u32 *)0x1F801814)
#define D2_MADR (*(volatile u32 *)0x1F8010A0)
#define D2_BCR  (*(volatile u32 *)0x1F8010A4)
#define D2_CHCR (*(volatile u32 *)0x1F8010A8)
#define I_STAT  (*(volatile u32 *)0x1F801070)

/* VRAM: framebuffer at (0,0); full-size sheet at (768,0), half-size at (896,0); CLUTs on line 480/481 */
#define TPAGE(x)    ((x) / 64 | 1 << 7)                 /* 8bpp, y 0, ABR 0 (half) */
#define CLUT(y)     ((y) << 6)

#define MAXB    1280
#define PKW     (MAXB * 10 + 2048)

static u32 pk[PKW];
static u32 *pp, *plast;

static u32 *pkt(int words)
{
    u32 *p = pp;

    *p = (u32)words << 24 | 0x00FFFFFF;
    if (plast)
        *plast = (*plast & 0xFF000000) | ((u32)p & 0x00FFFFFF);
    plast = p;
    pp += words + 1;
    return p + 1;
}

static void gpu_idle_wait(void)
{
    while (D2_CHCR & 0x01000000)
        ;
    while (!(GPUSTAT & 0x04000000))
        ;
}

static void field_wait(void)
{
    while (!(I_STAT & 1))
        ;
    I_STAT = ~1;
}

/* the screen being tested */
typedef struct {
    char *name;
    int hires, skip, semi, rect, n, bg;
} Cfg;

static int pfx, pfy, pfw, pfh, scr_w, scr_h, tpage, clut;
static short (*spr)[4];
static int nspr, pick[ETAMA3_NSPR];

typedef struct {
    int x, y, vx, vy;                   /* 16.16 */
    int ang, spin, spr;
} Bullet;

static Bullet b[MAXB];

static void spawn(Bullet *p, int scale)
{
    int a = rnd() & 255, s = 0x8000 + (rnd() & 0x1FFFF);

    s >>= scale;                        /* half speed at half scale */
    p->x = (pfx + pfw / 2) << 16;
    p->y = (pfy + pfh / 3) << 16;
    p->vx = (icos(a) * (s >> 8)) >> 4;
    p->vy = (isin(a) * (s >> 8)) >> 4;
    p->ang = a;
    p->spin = (rnd() & 3) - 1;
    p->spr = pick[rnd() % nspr];
}

static void draw_bullet(Bullet *p, Cfg *c)
{
    short *s = spr[p->spr];
    int cs = icos(p->ang), sn = isin(p->ang), hw = s[2] >> 1, hh = s[3] >> 1;
    int ax = (cs * hw) >> 12, ay = (sn * hw) >> 12, bx = -(sn * hh) >> 12, by = (cs * hh) >> 12;
    int cx = p->x >> 16, cy = p->y >> 16;
    int u0 = s[0], v0 = s[1], u1 = s[0] + s[2] - 1, v1 = s[1] + s[3] - 1;
    u32 *q;

    if (c->rect) {                          /* an unrotated sprite: GP0(64h)/(66h) */
        q = pkt(4);
        q[0] = (c->semi ? 0x66808080 : 0x64808080);
        q[1] = (u32)((cy - hh) & 0xFFFF) << 16 | ((cx - hw) & 0xFFFF);
        q[2] = (u32)clut << 16 | v0 << 8 | u0;
        q[3] = (u32)s[3] << 16 | s[2];
        return;
    }
    q = pkt(9);
    q[0] = (c->semi ? 0x2E808080 : 0x2C808080);
    q[1] = (u32)((cy - ay - by) & 0xFFFF) << 16 | ((cx - ax - bx) & 0xFFFF);
    q[2] = (u32)clut << 16 | v0 << 8 | u0;
    q[3] = (u32)((cy + ay - by) & 0xFFFF) << 16 | ((cx + ax - bx) & 0xFFFF);
    q[4] = (u32)tpage << 16 | v0 << 8 | u1;
    q[5] = (u32)((cy - ay + by) & 0xFFFF) << 16 | ((cx - ax + bx) & 0xFFFF);
    q[6] = v1 << 8 | u0;
    q[7] = (u32)((cy + ay + by) & 0xFFFF) << 16 | ((cx + ax + bx) & 0xFFFF);
    q[8] = v1 << 8 | u1;
}

/* background layers: 1:1 tiles of the sheet (128 texels at 480i, 64 at 240p) over the playfield; the
   first layer opaque, the rest half-blended */
static void draw_bg(int layers, int t)
{
    int l, x, y, ts = scr_w == 640 ? 128 : 64;
    u32 *q;

    for (l = 0; l < layers; l++)
        for (y = 0; y < pfh; y += ts)
            for (x = 0; x < pfw; x += ts) {
                q = pkt(4);
                q[0] = l ? 0x66404040 : 0x64606060;
                q[1] = (u32)(pfy + y) << 16 | (pfx + x);
                q[2] = (u32)clut << 16 | ((l * 32) & 0xFF) << 8;
                q[3] = (u32)(pfh - y < ts ? pfh - y : ts) << 16 | (pfw - x < ts ? pfw - x : ts);
            }
}

static void setup(Cfg *c)
{
    int i;

    gpu_idle_wait();
    if (c->hires) {
        GP1 = 0x08000027;                       /* 640 wide, 480 lines interlaced, NTSC, 15-bit */
        scr_w = 640; scr_h = 480;
        pfx = 32; pfy = 16; pfw = 384; pfh = 448;
        spr = etama3_spr; tpage = TPAGE(768); clut = CLUT(480);
    } else {
        GP1 = 0x08000001;                       /* 320 wide, 240 lines, NTSC, 15-bit */
        scr_w = 320; scr_h = 240;
        pfx = 16; pfy = 8; pfw = 192; pfh = 224;
        spr = etama3h_spr; tpage = TPAGE(896); clut = CLUT(481);
    }
    GP1 = 0x05000000;
    GP0 = 0x02000000;                           /* clear the whole framebuffer */
    GP0 = 0;
    GP0 = (480 << 16) | 640;
    gpu_idle_wait();
    nspr = 0;
    for (i = 0; i < ETAMA3_NSPR; i++)           /* bullets, not the item icons in the top row */
        if (etama3_spr[i][2] >= 8 && etama3_spr[i][2] <= 32 && etama3_spr[i][1] >= 16)
            pick[nspr++] = i;
    for (i = 0; i < c->n; i++)
        spawn(&b[i], !c->hires);
}

static void run(Cfg *c, int fields, int report)
{
    int f, i, cpu, gpu, cmax = 0, gmax = 0;
    long csum = 0, gsum = 0;
    u32 t0, t1, *q;
    Bullet *p;

    setup(c);
    for (f = 0; f < fields; f++) {
        field_wait();
        t0 = HBLANKS();
        pp = pk;
        plast = 0;
        q = pkt(5);
        /* 240p draws the one buffer it shows: simpler, and the GPU cost is the same as with two */
        q[0] = 0xE1000000 | tpage | (c->skip && c->hires ? 0 : 1 << 10);
        q[1] = 0xE3000000;
        q[2] = 0xE4000000 | (u32)(scr_h - 1) << 10 | (scr_w - 1);
        q[3] = 0xE5000000;
        q[4] = 0xE6000000;
        q = pkt(3);                             /* clear the playfield with a primitive: GP0(02) would
                                                   ignore the field restriction */
        q[0] = 0x60100818;
        q[1] = pfy << 16 | pfx;
        q[2] = pfh << 16 | pfw;
        draw_bg(c->bg, f);
        for (i = 0, p = b; i < c->n; i++, p++) {
            p->x += p->vx;
            p->y += p->vy;
            p->ang += p->spin;
            if ((p->x >> 16) < pfx - 16 || (p->x >> 16) > pfx + pfw + 16 ||
                (p->y >> 16) < pfy - 16 || (p->y >> 16) > pfy + pfh + 16)
                spawn(p, !c->hires);
            draw_bullet(p, c);
        }
        *plast |= 0x00FFFFFF;
        t1 = HBLANKS();
        D2_MADR = (u32)pk;
        D2_BCR = 0;
        D2_CHCR = 0x01000401;
        gpu_idle_wait();
        cpu = (t1 - t0) & 0xFFFF;
        gpu = (HBLANKS() - t1) & 0xFFFF;
        if (f >= 10) {
            csum += cpu; gsum += gpu;
            if (cpu > cmax) cmax = cpu;
            if (gpu > gmax) gmax = gpu;
        }
    }
    if (report)
        printf("i480: %-26s n=%4d bg=%d  cpu %3d/%3d  gpu %3d/%3d\n", c->name, c->n, c->bg,
               (int)(csum / (fields - 10)), cmax, (int)(gsum / (fields - 10)), gmax);
}

/*                 name                     hires skip semi rect    n  bg */
static Cfg cfgs[] = {
    { "480i quads semi (base)",                 1, 1, 1, 0,  640, 0 },
    { "480i quads semi, all lines",             1, 0, 1, 0,  640, 0 },
    { "480i quads opaque",                      1, 1, 0, 0,  640, 0 },
    { "480i rects semi",                        1, 1, 1, 1,  640, 0 },
    { "480i rects semi, all lines",             1, 0, 1, 1,  640, 0 },
    { "480i rects opaque",                      1, 1, 0, 1,  640, 0 },
    { "240p half quads semi",                   0, 0, 1, 0,  640, 0 },
    { "240p half rects semi",                   0, 0, 1, 1,  640, 0 },
    { "480i bg only",                           1, 1, 1, 0,    0, 1 },
    { "480i bg only, all lines",                1, 0, 1, 0,    0, 1 },
    { "480i bg only",                           1, 1, 1, 0,    0, 2 },
    { "240p bg only",                           0, 0, 1, 0,    0, 1 },
    { "240p bg only",                           0, 0, 1, 0,    0, 2 },
    { "480i quads semi",                        1, 1, 1, 0,  320, 1 },
    { "240p half quads semi",                   0, 0, 1, 0,  320, 1 },
};
static Cfg hold = { "hold", 1, 1, 1, 0, 640, 1 };

int main(void)
{
    int i;

    gpu_init();
    upload(768, 0, ETAMA3_W / 2, ETAMA3_H, etama3_tex);
    upload(896, 0, ETAMA3H_W / 2, ETAMA3H_H, etama3h_tex);
    upload(0, 480, 256, 1, etama3_clut);
    upload(0, 481, 256, 1, etama3h_clut);
    printf("i480: lines per field (263 = one field), average/worst, CPU then GPU\n");
    for (i = 0; i < sizeof cfgs / sizeof cfgs[0]; i++)
        run(&cfgs[i], 130, 1);
    printf("i480: done; holding 480i, 640 bullets, one background layer, for a screenshot\n");
    for (;;)
        run(&hold, 600, 0);
}
