/* The game's running totals: see gm.h. */
#include "gm.h"

int difficulty = NORMAL, rank = 16, subrank, min_rank = 10, max_rank = 32;
s32 game_score;
int full_power_index, point_items;

/* g_DifficultyInfo: rank, min, max */
static s8 info[5][3] = {{16, 12, 20}, {16, 10, 32}, {16, 10, 32}, {16, 10, 32}, {16, 14, 18}};

void gm_start(int diff)
{
    difficulty = diff;
    rank = info[diff][0];
    min_rank = info[diff][1];
    max_rank = info[diff][2];
    subrank = 0;
    game_score = 0;
    full_power_index = 0;
    point_items = 0;
}

void subrank_up(int amount)
{
    subrank += amount;
    while (subrank >= 100) {
        rank++;
        subrank -= 100;
    }
    if (rank > max_rank)
        rank = max_rank;
}

void subrank_down(int amount)
{
    subrank -= amount;
    while (subrank < 0) {
        rank--;
        subrank += 100;
    }
    if (rank < min_rank)
        rank = min_rank;
}
