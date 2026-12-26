/*
 * A game in progress, with test controls: L2 and R2 take power down and up a level; Select while
 * paused starts again with the next shot type.
 */
#ifndef GAME_H
#define GAME_H

extern int game_difficulty;     /* EASY..LUNATIC: what game_init starts at */
int game_init(int shot);        /* a new game, REIMU_A..MARISA_B, from stage 1: 0, or -1 */
int game_load_stage(void);      /* the current stage's files, the player's totals kept: 0, or -1 */
extern int game_restart;        /* a shot type to start again with (Select while paused), or -1 */
extern int game_next_stage;     /* the stage ended: main loads the next with game_load_stage */
extern int game_over;           /* GAME_QUIT: back to the title; GAME_RESULTS: the game's end, to the results */
#define GAME_QUIT       1
#define GAME_RESULTS    2
#define GAME_ENDING     3       /* stage 6 cleared: the ending, then the results */
extern int game_seen_ending;    /* this ending was seen before: it may be hurried (Ending's hasSeenEnding) */
extern int game_completed;      /* the last stage was cleared */
extern int game_practice, game_practice_stage;     /* Practice Start: one stage (0-based); set before game_init */
extern s32 game_lost;           /* TV frames lost to slowdown, this game */
int game_shot(void);            /* REIMU_A..MARISA_B */
int game_stage(void);           /* the stage reached */
int game_continues(void);
void game_spell_bg(int on);
void game_shake(int duration, int from, int to);     /* ScreenEffect_RegisterChain(SCREEN_EFFECT_SHAKE, ...) */     /* a spell card starts (1) or ends (0): its background */
void game_update(void);
void game_draw(void);
void game_debug(void);          /* what's live, to the console: for test runs */

#endif
