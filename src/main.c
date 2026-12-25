/*
 * EoSD for the PlayStation: the main loop. The title screen and main menu; Start begins a game
 * (for now the player on an empty playfield, phase 3).
 */
#include "types.h"
#include "anm.h"
#include "input.h"
#include "title.h"
#include "player.h"
#include "game.h"

int main(void)
{
    u32 worst_cpu = 0, worst_gpu = 0;
    int playing = 0;

    gpu_init();
    input_init();
    anm_init();
    printf("eosd: up\n");
    for (;;) {
        if (input_poll())
            break;
        if (playing)
            game_update();
        else if (title_update() == TITLE_START)
            playing = !game_init(REIMU_A);
        frame_begin(RGB(0, 0, 0));
        anm_frame_begin();
        if (playing)
            game_draw();
        else
            title_draw();
        frame_end();
        if (frame_cpu_lines > worst_cpu)
            worst_cpu = frame_cpu_lines;
        if (frame_gpu_lines > worst_gpu)
            worst_gpu = frame_gpu_lines;
    }
    if (playing)
        game_debug();
    printf("eosd: stopped at frame %d; worst frame: cpu %d lines, gpu %d lines (263 a frame)\n",
           (int)input_frame, (int)worst_cpu, (int)worst_gpu);
    return 0;
}
