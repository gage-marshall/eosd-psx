/*
 * Replays: the last game's buttons, played back from the same start.
 *
 * Everything in a game follows from its start (the random numbers' state, the difficulty, the shot, the
 * stage, the lives and bombs options) and the buttons of each of its frames: fixed point and one random
 * number generator make it repeat exactly. So a replay is that start and the buttons, kept as runs
 * (a button word and how many frames it was held): about a run every few frames, 48 KB for 12,288.
 *
 * Recorded at the start of each frame of play (game_update, after the pause and the continue menu: those
 * frames don't advance the game), the pause button left out. The pause code's invincibility rides along
 * as bit 15. A continue ends the recording (the PC keeps no replay of a continued game either), and so
 * does running out of room. Played back, the buttons replace the pad's; Start on the pad stops it.
 *
 * Only in RAM for now: the last finished game, until the next starts.
 */
#include <stdio.h>
#include "types.h"
#include "replay.h"
#include "input.h"
#include "rng.h"
#include "config.h"
#include "player.h"
#include "gm.h"

#define MAX_RUNS    12288
#define INVINCIBLE  0x8000

typedef struct {
    u16 seed;
    u32 count;
    int difficulty, shot, practice, stage, lives, bombs;
} Head;

static u16 run_held[MAX_RUNS], run_len[MAX_RUNS];
static int nruns, run, left, broken;
static u32 frames;
static Head head, rec;
static int keep_lives, keep_bombs;
static u16 prev;                        /* the last frame's buttons: presses are what's new in them */
int replay_state;
int replay_ready;                       /* a finished recording to play */

void replay_record(int difficulty, int shot, int practice, int stage)
{
    rec.seed = rng_seed;
    rec.count = rng_count;
    rec.difficulty = difficulty;
    rec.shot = shot;
    rec.practice = practice;
    rec.stage = stage;
    rec.lives = cfg_lives;
    rec.bombs = cfg_bombs;
    replay_state = REPLAY_RECORD;
    replay_ready = 0;                   /* the buffer is the new game's from here */
    nruns = 0;
    broken = 0;
    frames = 0;
    prev = 0;
}

void replay_put(void)
{
    u16 h = (u16)((input_held & ~BTN_MENU) | (player_invincible ? INVINCIBLE : 0));

    if (replay_state != REPLAY_RECORD)
        return;
    /* the game sees the presses a playback will make of these frames: what's held now and wasn't on
       the last frame of play (a button pressed during a pause counts on the first frame after it) */
    input_pressed = (u16)((input_pressed & BTN_MENU) | (input_held & ~BTN_MENU & ~prev));
    prev = (u16)(input_held & ~BTN_MENU);
    if (broken)
        return;
    frames++;
    if (nruns && run_held[nruns - 1] == h && run_len[nruns - 1] < 0xFFFF) {
        run_len[nruns - 1]++;
        return;
    }
    if (nruns == MAX_RUNS) {
        broken = 1;                     /* out of room: no replay of this game */
        return;
    }
    run_held[nruns] = h;
    run_len[nruns] = 1;
    nruns++;
}

void replay_abandon(void)
{
    if (replay_state == REPLAY_RECORD)
        broken = 1;
}

/* the game ends: a recording becomes the replay; a playback gives the options back */
void replay_end(void)
{
    if (replay_state == REPLAY_RECORD) {
        if (!broken && nruns) {
            head = rec;
            replay_ready = 1;
            printf("replay: recorded %d frames in %d runs; score %d, %d random numbers\n", (int)frames,
                   nruns, (int)game_score, (int)rng_count);
        }
    } else if (replay_state == REPLAY_PLAY) {
        printf("replay: played %d frames; score %d, %d random numbers\n", (int)frames, (int)game_score,
               (int)rng_count);
        cfg_lives = keep_lives;
        cfg_bombs = keep_bombs;
    }
    replay_state = REPLAY_OFF;
}

/* the start the replay needs, for the game about to begin; 0 when there is none */
int replay_play(int *difficulty, int *shot, int *practice, int *stage)
{
    if (!replay_ready)
        return 0;
    *difficulty = head.difficulty;
    *shot = head.shot;
    *practice = head.practice;
    *stage = head.stage;
    keep_lives = cfg_lives;
    keep_bombs = cfg_bombs;
    cfg_lives = head.lives;
    cfg_bombs = head.bombs;
    rng_seed = head.seed;
    rng_count = head.count;
    replay_state = REPLAY_PLAY;
    run = 0;
    left = nruns ? run_len[0] : 0;
    prev = 0;
    frames = 0;
    return 1;
}

/* a frame's buttons from the replay, in place of the pad's: 0 when it has run out */
int replay_next(void)
{
    u16 h;

    if (replay_state != REPLAY_PLAY)
        return 1;
    while (!left) {
        if (++run >= nruns)
            return 0;
        left = run_len[run];
    }
    left--;
    frames++;
    h = run_held[run];
    player_invincible = (h & INVINCIBLE) != 0;
    h &= (u16)~INVINCIBLE;
    input_held = h;
    input_pressed = (u16)(h & ~prev);
    prev = h;
    return 1;
}
