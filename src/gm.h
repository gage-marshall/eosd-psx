/*
 * The game's running totals: the decomp's GameManager (score, rank, difficulty), and the player's
 * lives, bombs, power and graze. Rank moves with "subrank": 100 subrank to a rank, as the PC.
 */
#ifndef GM_H
#define GM_H

#include "types.h"

#define EASY        0
#define NORMAL      1
#define HARD        2
#define LUNATIC     3
#define EXTRA       4

#define MAX_POWER   128

extern int difficulty, rank, subrank, min_rank, max_rank;
extern s32 game_score, gui_score, next_increment;            /* the real score, and the shown one rolling up to it */
extern int full_power_index, point_items, lives_earned, spells_captured, extend_flash;
extern int bombs_used;              /* GameManager's bombsUsed */
extern s32 gameplay_ticks;          /* GameManager's gameplayTicks: the results' completion */

void gm_start(int diff);            /* a new game: rank and score as the PC's g_DifficultyInfo */
void subrank_up(int amount);        /* IncreaseSubrank */
void subrank_down(int amount);      /* DecreaseSubrank */
void gm_frame(void);
extern s32 region_x, region_y;     /* the game region's top left on the PC's screen, 16.16: (32, 16) */                /* the shown score's roll and the extends, once a frame */
#define add_score(n)    (game_score += (n))

#endif
