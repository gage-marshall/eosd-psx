/*
 * EoSD for the PlayStation: the main loop. The title screen and main menu; Start begins a game
 * (for now the player on an empty playfield, phase 3).
 */
#include "sound.h"
#include "types.h"
#include "replay.h"
#include "fs.h"
#include "anm.h"
#include "input.h"
#include "title.h"
#include "player.h"
#include "game.h"
#include "note.h"
#include "music.h"
#include "save.h"
#include "ending.h"

void on_stack(void (*fn)(void), u32 *top);     /* scratch.s */

/* The frame's C runs on a stack in the scratchpad: 1 KB, as fast as a register, where main RAM has no
   data cache, so every spill and call frame costs less. Stage 1 with a bomb reaches 772 bytes of the
   992 it has. Below the scratchpad is the expansion port (the board): a stack that ran past its end
   would write there, so its last 128 bytes carry a canary, checked after every update and draw, to
   say so while there is still room. */
#define SCRATCH     ((volatile u32 *)0x1F800000)
#define CANARY      0x5A5A5A5A
#define CANARY_WORDS 32
#define on_scratch(fn)  on_stack(fn, (u32 *)0x1F800400)

static void canary_set(void)
{
    int i;

    for (i = 0; i < CANARY_WORDS; i++)
        SCRATCH[i] = CANARY;
}

static void canary_check(char *where)
{
    static int told;
    int i;

    for (i = 0; i < CANARY_WORDS; i++)
        if (SCRATCH[i] != CANARY) {
            if (!told)
                printf("eosd: the %s's stack came within %d bytes of the scratchpad's end\n", where, 4 * i);
            told = 1;
            canary_set();
            return;
        }
}

int main(void)
{
    static u32 lost_at[128];          /* by 250 frames: 32000 frames, Extra's whole length */
    int i;
    u32 worst_cpu = 0, worst_gpu = 0, frames_played = 0, frames_slow = 0, frames_lost = 0;
    u32 list_peak = 0, list_peak_at = 0;
    int playing = 0, loaded = 0, ending = 0;

    gpu_init();
    canary_set();
    gpu_pipeline(1);            /* the GPU draws a frame while the CPU makes the next */
    fs_init();                  /* the board's host if it serves, else EOSD.DAT on the disc */
    input_init();
    anm_init();
    sound_init();
    music_init();
    save_init();
    printf("eosd: up\n");
    for (;;) {
        if (input_poll())
            break;
        if (playing) {
            on_scratch(game_update);            /* the frame's C on a stack in the scratchpad */
            canary_check("update");
            note_flush();                       /* its messages, printed on the main stack */
            if (game_restart >= 0) {        /* loads run here, off the scratchpad stack */
                replay_record(game_difficulty, game_restart, game_practice, game_practice_stage);
                game_init(game_restart);
                game_restart = -1;
                loaded = 1;
            } else if (game_next_stage) {
                loaded = 1;
                if (game_load_stage())
                    game_over = 1;
            }
            if (game_over && replay_state == REPLAY_PLAY) {
                replay_end();               /* a replay's end: back to the title, nothing recorded */
                playing = 0;
                title_return();
                game_over = 0;
            } else if (game_over)
                replay_end();
            if (game_over == GAME_ENDING) {
                playing = 0;
                ending = 1;
                ending_start();
                game_over = 0;
            } else if (game_over) {
                playing = 0;
                if (game_over == GAME_RESULTS)
                    title_results();
                else
                    title_return();
                game_over = 0;
            }
        } else if (ending) {
            if (ending_update()) {
                ending = 0;
                title_results();
            }
        } else if ((i = title_update()) == TITLE_START) {
            game_difficulty = title_difficulty;
            game_practice = title_practice;
            game_practice_stage = title_stage;
            replay_record(game_difficulty, title_shot, game_practice, game_practice_stage);
            playing = !game_init(title_shot);
            loaded = 1;
        } else if (i == TITLE_REPLAY) {
            int shot;

            if (replay_play(&game_difficulty, &shot, &game_practice, &game_practice_stage)) {
                playing = !game_init(shot);
                loaded = 1;
                if (!playing)
                    replay_end();
            }
        }
        sound_flush();                          /* the frame's sounds start together (PlaySounds) */
        music_update();
        if (playing)
            frame_clear_area(16, 8, 192, 224);  /* the field: the panel round it stays from frame to frame */
        else
            frame_clear_area(0, 0, 320, 240);
        frame_begin(RGB(0, 0, 0));
        anm_frame_begin();
        if (playing) {
            on_scratch(game_draw);
            canary_check("draw");
        }
        else if (ending)
            ending_draw();
        else
            title_draw();
        if ((u32)prim_used() > list_peak)       /* the list's high water: PK_WORDS (build.sh) is sized by it */
            list_peak = (u32)prim_used(), list_peak_at = input_frame;
        frame_end();
        if (frame_cpu_lines > worst_cpu)
            worst_cpu = frame_cpu_lines;
        if (frame_gpu_lines > worst_gpu)
            worst_gpu = frame_gpu_lines;
        if (playing && loaded) {           /* the frame after a load waited for the load: not slowdown */
            loaded = 0;
        } else if (playing) {
            frames_played++;
            if (frame_flip_lines > 263 + 131) {     /* shown for two TV frames or more: slowdown */
                frames_slow++;
                frames_lost += (frame_flip_lines + 131) / 263 - 1;
                game_lost += (frame_flip_lines + 131) / 263 - 1;
                if (input_frame / 250 < 128)
                    lost_at[input_frame / 250] += (frame_flip_lines + 131) / 263 - 1;
            }
        }
    }
    if (playing)
        game_debug();
    for (i = 0; i < 128; i++)
        if (lost_at[i])
            printf("  frames %d-%d: %d lost\n", i * 250, i * 250 + 249, (int)lost_at[i]);
    printf("eosd: %d frames played, %d slow, %d TV frames lost to slowdown\n", (int)frames_played,
           (int)frames_slow, (int)frames_lost);
    printf("eosd: stopped at frame %d; worst frame: cpu %d lines, gpu %d lines (263 a frame)\n",
           (int)input_frame, (int)worst_cpu, (int)worst_gpu);
    printf("eosd: the GPU list's most in a frame: %d words, at frame %d\n", (int)list_peak, (int)list_peak_at);
    return 0;
}
