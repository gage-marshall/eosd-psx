/*
 * A game in progress: the playfield and what runs in it. The PC draws the game region at (32, 16) of
 * its 640x480 screen, 384x448; here at (16, 8), 192x224, and everything in it is clipped to it, as the
 * PC's viewport does.
 */
#include "types.h"
#include "anm.h"
#include "input.h"
#include "player.h"
#include "game.h"

#define FIELD_X 16
#define FIELD_Y 8
#define FIELD_W 192
#define FIELD_H 224

static char *shot_names[4] = {"Reimu A", "Reimu B", "Marisa A", "Marisa B"};

int game_init(int shot)
{
    anm_unload_all();
    input_mode = INPUT_PLAY;
    if (player_init(shot)) {
        printf("game: no player sprites\n");
        return -1;
    }
    return 0;
}

void game_update(void)
{
    /* test controls, until items and the character select exist */
    if ((input_pad_pressed & PAD_R2) && player_power < 128)
        player_power = player_power < LEVEL_1 ? LEVEL_1 : (player_power + POWER_PER_LEVEL) & ~(POWER_PER_LEVEL - 1);
    if ((input_pad_pressed & PAD_L2) && player_power > 0)
        player_power = player_power <= POWER_PER_LEVEL ? (player_power > LEVEL_1 ? LEVEL_1 : 0)
                                                       : (player_power - 1) & ~(POWER_PER_LEVEL - 1);
    if (player_power > 128)
        player_power = 128;
    if (input_pad_pressed & PAD_SELECT)
        game_init((player.shot + 1) & 3);
    player_update();
}

static void number(char *s, int n)      /* n >= 0, as decimal */
{
    char t[12];
    int i = 0;

    do
        t[i++] = (char)('0' + n % 10);
    while (n /= 10);
    while (i)
        *s++ = t[--i];
    *s = 0;
}

void game_draw(void)
{
    char s[24];

    rect(FIELD_X, FIELD_Y, FIELD_W, FIELD_H, RGB(24, 20, 48), 0);
    clip_rect(FIELD_X, FIELD_Y, FIELD_W, FIELD_H);
    player_draw();
    clip_rect(0, 0, 320, 240);
    text(216, 16, shot_names[player.shot], 1, 0x808080, 0x808080, 0);
    text(216, 28, "power", 1, 0x808080, 0x808080, 0);
    number(s, player_power);
    text(260, 28, s, 1, 0x808080, 0x808080, 0);
}
