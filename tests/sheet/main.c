/*
 * sheet: draw a converted sprite sheet the way the game will, from files served by the host, so a
 * screenshot can be checked against tools/preview.py's rules.
 *
 *   tools/convert.py etama3 && tests/sheet/layout.py etama3
 *   ./build.sh tests/sheet, then run build/sheet.exe with the host serving gen/
 *   screenshot, then tests/sheet/layout.py etama3 --check SHOT.png
 *
 * Reads test/name.txt (the sheet's path), anm/NAME.spt and test/layout.bin (host files, under gen/), uploads the texels and CLUTs, draws
 * every layout entry as a textured, semi-transparent sprite (GP0 66h) with its palette's CLUT variant
 * (normal and fade in mode B/2+F/2, additive in B+F), for a few frames, then stops at a break.
 */
#include "psx.h"

#define TEX_X   768                     /* 8bpp texture page 12: u, v straight from the file */
#define TEX_Y   0
#define CLUT_Y  480                     /* CLUT n at (0, 480 + n) */

static u32 spt[48 * 1024 / 4];
static u16 lay[1 + 4 * 512];

#define U16(p, o)   (*(u16 *)((u8 *)(p) + (o)))
#define U32(p, o)   (*(u32 *)((u8 *)(p) + (o)))

int main(void)
{
    int n, i, f, flags, nspr, tw, th, nclut, abr, last;
    u32 o_spr, o_clut, o_tex, *p;
    u8 *s;
    char name[32];

    gpu_init();
    if (host_load("test/name.txt", name, sizeof name - 1) < 1) {   /* which sheet: layout.py writes it */
        printf("sheet: no test/name.txt\n");
        return 1;
    }
    name[sizeof name - 1] = 0;
    n = host_load(name, spt, sizeof spt);
    if (n < 48 || spt[0] != 0x31545053) {           /* 'SPT1' */
        printf("sheet: can't load %s (%d)\n", name, n);
        return 1;
    }
    flags = U16(spt, 6);
    nspr = U16(spt, 8);
    tw = U16(spt, 12);
    th = U16(spt, 14);
    nclut = U16(spt, 16);
    o_spr = U32(spt, 24);
    o_clut = U32(spt, 28);
    o_tex = U32(spt, 32);
    if (flags & 3) {
        printf("sheet: %s is not an 8bpp sheet (flags %d)\n", name, flags);
        return 1;
    }
    if (host_load("test/layout.bin", lay, sizeof lay) < 2) {
        printf("sheet: no test/layout.bin\n");
        return 1;
    }
    upload(TEX_X, TEX_Y, tw / 2, th, (u32 *)((u8 *)spt + o_tex));
    for (i = 0; i < nclut; i++)
        upload(0, CLUT_Y + i, 256, 1, (u32 *)((u8 *)spt + o_clut + 512 * i));
    printf("sheet: %s, %d sprites, %dx%d texels, %d CLUTs, %d to draw\n", name, nspr, tw, th, nclut, lay[0]);

    for (f = 0; f < 4; f++) {
        frame_begin(RGB(24, 32, 64));
        last = -1;
        for (i = 0; i < lay[0]; i++) {
            u16 *e = &lay[1 + 4 * i];
            int x = e[0], y = e[1], var = e[3] & 3, quad = e[3] & 4;
            u32 clut, tpage;
            int u, v, w, h;

            s = (u8 *)spt + o_spr + 16 * e[2];
            abr = var == 1 ? 1 : 0;
            if (abr != last) {                      /* texture page, blend mode, no dither */
                p = prim(1);
                p[0] = 0xE1000000 | (TEX_X / 64) | (TEX_Y / 256) << 4 | abr << 5 | 1 << 7 | 1 << 10;
                last = abr;
            }
            u = s[10]; v = s[11]; w = s[12]; h = s[13];
            clut = (u32)((CLUT_Y + U16(s, 14) * 3 + var) << 6);
            if (quad) {                             /* the same, as a textured 4-point polygon */
                tpage = (TEX_X / 64) | (TEX_Y / 256) << 4 | abr << 5 | 1 << 7;
                p = prim(9);
                p[0] = 0x2E808080;
                p[1] = (u32)y << 16 | x;
                p[2] = clut << 16 | v << 8 | u;
                p[3] = (u32)y << 16 | (x + w);
                p[4] = tpage << 16 | v << 8 | (u + w);
                p[5] = (u32)(y + h) << 16 | x;
                p[6] = (v + h) << 8 | u;
                p[7] = (u32)(y + h) << 16 | (x + w);
                p[8] = (v + h) << 8 | (u + w);
            } else {
                p = prim(4);
                p[0] = 0x66808080;                  /* textured rectangle, semi-transparent, neutral */
                p[1] = (u32)y << 16 | x;
                p[2] = clut << 16 | v << 8 | u;
                p[3] = (u32)h << 16 | w;
            }
        }
        frame_end();
    }
    printf("sheet: drawn\n");
    return 0;
}
