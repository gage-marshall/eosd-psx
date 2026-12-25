/*
 * EoSD for the PlayStation: entry point. For now, proof that the build and the board work.
 */
#include "psx.h"

int main(void)
{
    gpu_init();
    pad_init();
    printf("eosd: up\n");
    for (;;) {
        pad_poll();
        frame_begin(RGB(0, 0, 0));
        text(40, 100, "EOSD PSX", 2, RGB(255, 80, 80), RGB(140, 0, 30), BLEND_NONE);
        text(40, 130, "NOTHING HERE YET", 1, RGB(200, 200, 220), RGB(120, 120, 150), BLEND_NONE);
        frame_end();
    }
}
