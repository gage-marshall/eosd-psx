/* The game's running totals: see gm.h. */
#include "sound.h"
#include "gm.h"
#include "fx.h"
#include "player.h"

int difficulty = NORMAL, rank = 16, subrank, min_rank = 10, max_rank = 32;
s32 game_score, gui_score, next_increment;
s32 region_x = FX(32), region_y = FX(16);
int full_power_index, point_items, lives_earned, spells_captured, bombs_used;
s32 gameplay_ticks;
int extend_flash;                   /* frames left of the extend's notice (the HUD shows it) */

#define MAX_SCORE       999999999
#define GUI_SCORE_STEP  78910
#define MAX_LIVES       8
static s32 extra_lives[] = {10000000, 20000000, 40000000, 60000000, 1900000000};

/* g_DifficultyInfo: rank, min, max */
static s8 info[5][3] = {{16, 12, 20}, {16, 10, 32}, {16, 10, 32}, {16, 10, 32}, {16, 14, 18}};

void gm_start(int diff)
{
    difficulty = diff;
    rank = info[diff][0];
    min_rank = info[diff][1];
    max_rank = info[diff][2];
    subrank = 0;
    game_score = gui_score = next_increment = 0;
    lives_earned = spells_captured = bombs_used = 0;
    gameplay_ticks = 0;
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

/* GameManager_OnUpdate's score: the shown score rolls up to the real one, a 32nd of the gap a frame
   (10 to 78,910, in tens), and extends go by the shown score, as the PC */
void gm_frame(void)
{
    u32 inc;

    gameplay_ticks++;               /* EnemyManager's, once a frame of play */
    if (game_score >= MAX_SCORE + 1)
        game_score = MAX_SCORE - 9;
    if (extend_flash)
        extend_flash--;
    if (gui_score == game_score)
        return;
    if (game_score < gui_score)
        game_score = gui_score;
    inc = (u32)(game_score - gui_score) >> 5;
    if (inc >= GUI_SCORE_STEP)
        inc = GUI_SCORE_STEP;
    else if (inc < 10)
        inc = 10;
    inc -= inc % 10;
    if ((u32)next_increment < inc)
        next_increment = (s32)inc;
    if (gui_score + next_increment > game_score)
        next_increment = game_score - gui_score;
    gui_score += next_increment;
    if (gui_score >= game_score) {
        next_increment = 0;
        gui_score = game_score;
    }
    if (lives_earned >= 0 && extra_lives[lives_earned] <= gui_score) {
        if (player_lives < MAX_LIVES) {
            player_lives++;
            extend_flash = 120;
            sound_play(SOUND_EXTEND);
        }
        lives_earned++;
        subrank_up(200);
    }
}
