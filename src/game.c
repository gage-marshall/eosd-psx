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
#include "item.h"
#include "effect.h"
#include "gm.h"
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
    gm_start(NORMAL);
    items_init();
    effects_init();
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

/* Test runs: where the worst CPU frame's time went, in scanlines (root counter 1) */
#define T1_CNT  (*(volatile u32 *)0x1F801110)
#define PROF(n) (prof_t[n] = T1_CNT)
static u32 prof_t[12], prof_worst[12], prof_worst_total, prof_frame_no, prof_counts[4], gpu_worst, gpu_worst_frame, gpu_counts[3];

static u32 fast_worst[2];

static void prof_frame(void)
{
    u32 total = 0, d[12];
    int i;

    for (i = 1; i < 12; i++) {
        d[i] = (prof_t[i] - prof_t[i - 1]) & 0xFFFF;
        if (d[i] > 2000)
            return;                             /* a bad read of the counter */
        if (i != 6)
            total += d[i];
    }
    if (frame_gpu_lines > gpu_worst) {
        gpu_worst = frame_gpu_lines;            /* the previous frame's GPU time */
        gpu_worst_frame = input_frame - 1;
        gpu_counts[0] = bullet_count;
        gpu_counts[1] = effect_count;
        gpu_counts[2] = item_count;
    }
    if (total > prof_worst_total) {
        prof_worst_total = total;
        prof_frame_no = input_frame;
        prof_counts[0] = bullet_count;
        prof_counts[1] = effect_count;
        prof_counts[2] = item_count;
        prof_counts[3] = anm_tint_uploads;
        fast_worst[0] = anm_fast;
        fast_worst[1] = anm_slow;
        for (i = 1; i < 12; i++)
            prof_worst[i] = d[i];
    }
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
    PROF(0);
    player_update();
    PROF(1);
    enemies_update();
    PROF(2);
    effects_update();
    PROF(3);
    items_update();             /* the PC runs items at the start of the bullets' frame */
    PROF(4);
    bullets_update();
    PROF(5);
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
    PROF(6);
    enemies_draw();
    PROF(7);
    player_draw();
    PROF(8);
    effects_draw();
    PROF(9);
    items_draw();
    PROF(10);
    bullets_draw();
    PROF(11);
    prof_frame();
    clip_rect(0, 0, 320, 240);
    text(216, 16, shot_names[player.shot], 1, 0x808080, 0x808080, 0);
    stat(28, "score", game_score);
    stat(40, "lives", player_lives);
    stat(52, "power", player_power);
    stat(64, "graze", player_graze);
    stat(76, "rank", rank);
    stat(88, "enemy", enemy_count);
    stat(100, "bullet", bullet_count);
    stat(112, "item", item_count);
    stat(124, "effect", effect_count);
    if (player_invincible)
        text(216, 148, "invincible", 1, 0x80A0FF, 0x80A0FF, 0);
    if (paused)
        text(FIELD_X + 72, FIELD_Y + 104, "PAUSED", 1, 0xFFFFFF, 0xC0C0C0, 0);
}

void game_debug(void)
{
    int i, n = 0;
    Bullet *b = bullets;

    printf("worst frame %d lines: update player %d enemies %d effects %d items %d bullets %d\n",
           (int)prof_worst_total, (int)prof_worst[1], (int)prof_worst[2], (int)prof_worst[3], (int)prof_worst[4],
           (int)prof_worst[5]);
    printf("  sprites drawn the short way %d, the long way %d\n", (int)fast_worst[0], (int)fast_worst[1]);
    printf("  %d tint uploads in it\n", (int)prof_counts[3]);
    printf("  at frame %d with %d bullets, %d effects, %d items; worst GPU %d lines at frame %d (%d, %d, %d)\n",
           (int)prof_frame_no, (int)prof_counts[0], (int)prof_counts[1], (int)prof_counts[2], (int)gpu_worst,
           (int)gpu_worst_frame, (int)gpu_counts[0], (int)gpu_counts[1], (int)gpu_counts[2]);
    printf("  draw enemies %d player %d effects %d items %d bullets %d\n", (int)prof_worst[7],
           (int)prof_worst[8], (int)prof_worst[9], (int)prof_worst[10], (int)prof_worst[11]);

    for (i = 0; i < MAX_ENEMY_BULLETS && n < 16; i++, b++) {
        if (b->state == BULLET_INACTIVE)
            continue;
        n++;
        printf("bullet %d: state %d type %d color %d at %d,%d sprite %d vmcolor %x flags %x sx %d\n", i, b->state,
               b->type, b->color, (int)(b->x >> 16), (int)(b->y >> 16), b->vm.sprite_id, (int)b->vm.color,
               b->vm.flags, (int)b->vm.sx);
    }
    effects_debug();
    for (i = 0; i < MAX_ENEMIES; i++) {
        Enemy *e = &enemies[i];
        int k;

        if (!e->occupied || !e->boss)
            continue;
        printf("boss %d at %d,%d main script %d sprite %d color %x flags %x sx %d\n", i, (int)(e->pos[0] >> 16),
               (int)(e->pos[1] >> 16), e->vm.script_id, e->vm.sprite_id, (int)e->vm.color, e->vm.flags,
               (int)e->vm.sx);
        for (k = 0; k < ENEMY_SLOTS; k++)
            if (e->vms[k].script_id >= 0)
                printf("  vm %d: script %d sprite %d color %x flags %x sx %d sy %d\n", k, e->vms[k].script_id,
                       e->vms[k].sprite_id, (int)e->vms[k].color, e->vms[k].flags, (int)e->vms[k].sx,
                       (int)e->vms[k].sy);
    }
    for (i = 0; i < MAX_ENEMY_LASERS; i++)
        if (lasers[i].used)
            printf("laser %d: state %d at %d,%d %d..%d\n", i, lasers[i].state, (int)(lasers[i].x >> 16),
                   (int)(lasers[i].y >> 16), (int)(lasers[i].start >> 16), (int)(lasers[i].end >> 16));
}
