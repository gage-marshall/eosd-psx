/*
 * A game in progress: the playfield and what runs in it. The PC draws the game region at (32, 16) of
 * its 640x480 screen, 384x448; here at (16, 8), 192x224, and everything in it is clipped to it, as the
 * PC's viewport does.
 *
 * Start pauses. While paused, up up down down left right left right circle cross, then start,
 * toggles invincibility (a chime as play resumes).
 */
#include "types.h"
#include "anm.h"
#include "input.h"
#include "player.h"
#include "bullet.h"
#include "enemy.h"
#include "spu.h"
#include "game.h"

#define FIELD_X 16
#define FIELD_Y 8
#define FIELD_W 192
#define FIELD_H 224
#define CHIME_ADDR  0x1000      /* SPU RAM, above the capture buffers */

static char *shot_names[4] = {"Reimu A", "Reimu B", "Marisa A", "Marisa B"};
static int stage = 1, paused, code_pos, sound_ready;
static u16 code[10] = {PAD_UP, PAD_UP, PAD_DOWN, PAD_DOWN, PAD_LEFT, PAD_RIGHT, PAD_LEFT, PAD_RIGHT,
                       PAD_CIRCLE, PAD_CROSS};

extern unsigned long chime_adpcm[];
extern unsigned long chime_bytes;

int game_init(int shot)
{
    anm_unload_all();
    input_mode = INPUT_PLAY;
    paused = 0;
    if (!sound_ready) {
        spu_init();
        spu_upload(CHIME_ADDR, (u32 *)chime_adpcm, (u32)chime_bytes);
        sound_ready = 1;
    }
    if (player_init(shot)) {
        printf("game: no player sprites\n");
        return -1;
    }
    if (bullets_init()) {
        printf("game: no bullet sprites\n");
        return -1;
    }
    if (enemies_init(stage)) {
        printf("game: no stage %d\n", stage);
        return -1;
    }
    return 0;
}

/* the pause screen: Start resumes; the code, entered while paused, toggles invincibility */
static void pause_update(void)
{
    u16 p = input_pad_pressed;

    if (p & PAD_START) {
        paused = 0;
        if (code_pos == 10) {
            player_invincible ^= 1;
            spu_play(CHIME_ADDR, 0x800, 0x3000, 0);
        }
        return;
    }
    if (!p)
        return;
    if (code_pos < 10 && (p & code[code_pos]))
        code_pos++;
    else
        code_pos = (p & code[0]) ? 1 : 0;
}

void game_update(void)
{
    if (paused) {
        pause_update();
        return;
    }
    if (input_pad_pressed & PAD_START) {
        paused = 1;
        code_pos = 0;
        return;
    }
    /* test controls, until items and the character select exist */
    if ((input_pad_pressed & PAD_R2) && player_power < 128)
        player_power = player_power < LEVEL_1 ? LEVEL_1 : (player_power + POWER_PER_LEVEL) & ~(POWER_PER_LEVEL - 1);
    if ((input_pad_pressed & PAD_L2) && player_power > 0)
        player_power = player_power <= POWER_PER_LEVEL ? (player_power > LEVEL_1 ? LEVEL_1 : 0)
                                                       : (player_power - 1) & ~(POWER_PER_LEVEL - 1);
    if (player_power > 128)
        player_power = 128;
    if (input_pad_pressed & PAD_SELECT) {
        game_init((player.shot + 1) & 3);
        return;
    }
    /* the PC's order: player, enemies (and their scripts), bullets */
    player_update();
    enemies_update();
    bullets_update();
}

static void number(char *s, s32 n)      /* n >= 0, as decimal */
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

static void stat(int y, char *label, s32 n)
{
    char s[16];

    text(216, y, label, 1, 0x808080, 0x808080, 0);
    number(s, n);
    text(264, y, s, 1, 0x808080, 0x808080, 0);
}

void game_draw(void)
{
    rect(FIELD_X, FIELD_Y, FIELD_W, FIELD_H, RGB(24, 20, 48), 0);
    clip_rect(FIELD_X, FIELD_Y, FIELD_W, FIELD_H);
    enemies_draw();
    player_draw();
    bullets_draw();
    clip_rect(0, 0, 320, 240);
    text(216, 16, shot_names[player.shot], 1, 0x808080, 0x808080, 0);
    stat(28, "score", game_score);
    stat(40, "lives", player_lives);
    stat(52, "power", player_power);
    stat(64, "graze", player_graze);
    stat(88, "enemy", enemy_count);
    stat(100, "bullet", bullet_count);
    if (player_invincible)
        text(216, 124, "invincible", 1, 0x80A0FF, 0x80A0FF, 0);
    if (paused)
        text(FIELD_X + 72, FIELD_Y + 104, "PAUSED", 1, 0xFFFFFF, 0xC0C0C0, 0);
}
