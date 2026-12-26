/*
 * A game in progress: for now the player alone on an empty playfield (phase 3), with test controls:
 * L2 and R2 take power down and up a level, select changes the shot type.
 */
#ifndef GAME_H
#define GAME_H

int game_init(int shot);
extern int game_restart;        /* a shot type to start again with (the Select test control), or -1 */        /* REIMU_A..MARISA_B: 0, or -1 */
void game_update(void);
void game_draw(void);
void game_debug(void);          /* what's live, to the console: for test runs */

#endif
