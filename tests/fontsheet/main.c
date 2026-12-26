/*
 * Font test: shows gen/test/font8.raw, font10.raw and font11.raw (320x240, 15-bit: a console frame with
 * text drawn over it by the GPU's rules), one at a time; Cross shows the next. The sheets are made from
 * the player's own copy of the game and patch, into the ignored gen/.
 */
#include <stdio.h>
#include "gpu.h"
#include "pad.h"
#include "host.h"

static u32 img[320 * 240 / 2];
static char *names[3] = {"test/font8.raw", "test/font10.raw", "test/font11.raw"};

static int show(int i)
{
    int n = host_load(names[i], img, sizeof img);

    if (n != (int)sizeof img) {
        printf("fontsheet: can't load %s (%d)\n", names[i], n);
        return -1;
    }
    printf("fontsheet: %s\n", names[i]);
    return 0;
}

/* the image, kept in VRAM at (320, 0), as two 15-bit textured rectangles: 256 wide, then 64 */
static void blit(void)
{
    int k, vx, w;
    u32 *p;

    for (k = 0; k < 2; k++) {
        vx = k ? 576 : 320;
        w = k ? 64 : 256;
        p = prim(5);
        p[0] = 0xE1000000 | 1 << 10 | 2 << 7 | (vx / 64);     /* 15-bit page */
        p[1] = 0x65000000;                                      /* textured rectangle, raw */
        p[2] = (u32)(k * 256);
        p[3] = 0;
        p[4] = (u32)240 << 16 | w;
    }
}

int main(void)
{
    int cur = 0;

    gpu_init();
    pad_init();
    if (show(cur))
        return 1;
    upload(320, 0, 320, 240, img);
    for (;;) {
        pad_poll();
        if (pad_pressed & PAD_CROSS) {
            cur = (cur + 1) % 3;
            if (!show(cur))
                upload(320, 0, 320, 240, img);
        }
        frame_begin(RGB(0, 0, 0));
        blit();
        frame_end();
    }
}
