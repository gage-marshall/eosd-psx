/*
 * The results screen (result.c): the decomp's ResultScreen. From the main menu, the high score tables
 * and the spell card history; after a game, the name entry for a new high score and the game's stats.
 */
#ifndef RESULT_H
#define RESULT_H

int result_open(int from_game);     /* ResultScreen_AddedCallback: 0, or -1 */
int result_update(void);            /* ResultScreen_OnUpdate: 1 once it is done (to the main menu) */
void result_draw(void);             /* ResultScreen_OnDraw */

#endif
