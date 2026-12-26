/*
 * A game in progress: the playfield and what runs in it. The PC draws the game region at (32, 16) of
 * its 640x480 screen, 384x448; here at (16, 8), 192x224, and everything in it is clipped to it, as the
 * PC's viewport does.
 *
 * Start pauses. While paused, up up down down left right left right circle cross, then start,
 * toggles invincibility (a chime as play resumes).
 *
 * The stage ends the PC's way: the dialogue after its boss shows the stage clear (and pays its bonus),
 * then moves on. Losing the last life opens the continue menu (StageMenu::OnUpdateRetryMenu): three
 * credits; a continue starts the score again at the number of continues used.
 */
#include <stdio.h>
#include "types.h"
#include "anm.h"
#include "input.h"
#include "player.h"
#include "bullet.h"
#include "enemy.h"
#include "item.h"
#include "effect.h"
#include "gm.h"
#include "msg.h"
#include "rng.h"
#include "note.h"
#include "spu.h"
#include "game.h"

#define FIELD_X 16
#define FIELD_Y 8
#define FIELD_W 192
#define FIELD_H 224
#define CHIME_ADDR  0x1000      /* SPU RAM, above the capture buffers */

static char *shot_names[4] = {"Reimu A", "Reimu B", "Marisa A", "Marisa B"};
static int stage = 1, paused, code_pos, sound_ready, shot_type, continues_used;
static int retry_state, retry_timer;     /* the continue menu: RETRY_*, or 0 when it is closed */
static s32 stage_score;                 /* the stage clear's bonus, for its screen */
static int shake_timer, shake_dur, shake_from, shake_to;
static int clip_x = FIELD_X, clip_y = FIELD_Y, clip_w = FIELD_W, clip_h = FIELD_H;

#define MAX_CONTINUE_CREDITS    3
#define RETRY_OPENING   1
#define RETRY_YES       2
#define RETRY_NO        3
#define RETRY_CHOSE_YES 4
#define RETRY_CHOSE_NO  5
static u16 code[10] = {PAD_UP, PAD_UP, PAD_DOWN, PAD_DOWN, PAD_LEFT, PAD_RIGHT, PAD_LEFT, PAD_RIGHT,
                       PAD_CIRCLE, PAD_CROSS};

extern unsigned long chime_adpcm[];
extern unsigned long chime_bytes;

int game_restart = -1, game_next_stage, game_over;

/* The spell card background (the decomp's Stage: spellcardState, spellcardTicks, spellcardBackground):
   the stage's effN sheet, fading in over 60 frames from a card's start, until its end. */
#define SCRIPT_SPELL_BG     0x2B3       /* ANM_SCRIPT_EFFECTS_SPELLCARD_BACKGROUND */
static char *spell_bg_sheets[8] = {0, "eff01", "eff02", "eff03", "eff04", "eff05", "eff05", "eff04"};
static AnmVm spell_bg;
static int spell_bg_state, spell_bg_ticks;     /* 0 off, 1 fading in, 2 on */

/* ScreenEffect_ShakeScreen: for its duration the PC moves the game's viewport, each axis at random left
   as it is, its near edge moved in, or its far edge, by an amount going from `from` to `to`. Its
   projection fits the scene to the smaller viewport, so what's in it moves by about half that; here
   the region's origin moves by the half, and the clip rectangle follows the viewport. */
void game_shake(int duration, int from, int to)
{
    shake_dur = duration;
    shake_from = from;
    shake_to = to;
    shake_timer = 0;
}

static void shake_axis(s32 off, s32 *origin, s32 home, int *clip0, int *clip_len, int field0, int field_len)
{
    *origin = home;
    *clip0 = field0;
    *clip_len = field_len;
    switch (rng_u32_range(3)) {
    case 1:                             /* the near edge moves in */
        *origin = home + off / 2;
        *clip0 = field0 + (off >> 17);
        *clip_len = field_len - (off >> 17);
        break;
    case 2:                             /* the far edge */
        *origin = home - off / 2;
        *clip_len = field_len - (off >> 17);
        break;
    }
}

static void shake_update(void)
{
    s32 off;

    if (!shake_dur)
        return;
    if (++shake_timer >= shake_dur) {
        shake_dur = 0;
        region_x = FX(32);
        region_y = FX(16);
        clip_x = FIELD_X, clip_y = FIELD_Y, clip_w = FIELD_W, clip_h = FIELD_H;
        return;
    }
    off = FX(shake_timer * (shake_to - shake_from)) / shake_dur + FX(shake_from);
    shake_axis(off, &region_x, FX(32), &clip_x, &clip_w, FIELD_X, FIELD_W);
    shake_axis(off, &region_y, FX(16), &clip_y, &clip_h, FIELD_Y, FIELD_H);
}

void game_spell_bg(int on)              /* from the spell card instructions */
{
    spell_bg_state = on ? 1 : 0;
    spell_bg_ticks = 0;
    if (on)
        anm_set_script(&spell_bg, SCRIPT_SPELL_BG);
    note(on ? "game: spell card starts at frame %d\n" : "game: spell card ends at frame %d\n", (s32)input_frame, 0, 0);
}

/* a stage's files, keeping the player's lives, bombs, power and score (the PC's next stage) */
int game_load_stage(void)
{
    anm_unload_all();
    input_mode = INPUT_PLAY;
    paused = retry_state = 0;
    subrank = 0;
    player_graze = 0;
    point_items = 0;
    msg_stage_finished = msg_stage_end = 0;
    game_next_stage = game_over = 0;
    items_init();
    effects_init();
    if (player_init(shot_type)) {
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
    if (msg_load(stage))
        return -1;
    spell_bg_state = 0;
    shake_dur = 0;
    region_x = FX(32);
    region_y = FX(16);
    clip_x = FIELD_X, clip_y = FIELD_Y, clip_w = FIELD_W, clip_h = FIELD_H;
    if (anm_load(spell_bg_sheets[stage], SCRIPT_SPELL_BG))
        printf("game: no spell card background\n");
    return 0;
}

int game_init(int shot)
{
    if (!sound_ready) {
        spu_init();
        spu_upload(CHIME_ADDR, (u32 *)chime_adpcm, (u32)chime_bytes);
        sound_ready = 1;
    }
    gm_start(NORMAL);
    shot_type = shot;
    stage = 1;
    continues_used = 0;
    player_lives = 2;
    player_bombs = 3;
    player_power = 0;
    return game_load_stage();
}

/* the stage clear's bonus (GuiImpl's finishedStage): the stage, graze and power, times point items */
static void stage_clear(void)
{
    s32 n = stage * 1000 + player_graze * 10 + player_power * 100;

    n *= point_items;
    if (stage >= 6)
        n += player_lives * 3000000 + player_bombs * 1000000;
    if (difficulty == EASY)
        n /= 2;
    else if (difficulty == HARD)
        n = n * 12 / 10;
    else if (difficulty == LUNATIC)
        n = n * 15 / 10;
    else if (difficulty == EXTRA)
        n *= 2;
    n -= n % 10;
    stage_score = n;
    add_score(n);
}

/* the continue menu: OnUpdateRetryMenu. The game stands still while it shows. */
static void retry_update(void)
{
    u16 p = input_pressed;

    if (continues_used >= MAX_CONTINUE_CREDITS || difficulty >= EXTRA) {
        gui_score = game_score;
        game_over = 1;
        return;
    }
    switch (retry_state) {
    case RETRY_OPENING:
        if (retry_timer <= 8)
            break;
        retry_state = RETRY_NO;         /* the cursor opens on No, as the PC */
        retry_timer = 0;
        /* fall through */
    case RETRY_NO:
        if (retry_timer >= 30) {
            if (p & (BTN_UP | BTN_DOWN))
                retry_state = RETRY_YES;
            if (p & BTN_SHOOT) {
                retry_state = RETRY_CHOSE_NO;
                retry_timer = 0;
            }
        }
        break;
    case RETRY_YES:
        if (retry_timer >= 4) {
            if (p & (BTN_UP | BTN_DOWN))
                retry_state = RETRY_NO;
            if (p & BTN_SHOOT) {
                retry_state = RETRY_CHOSE_YES;
                retry_timer = 0;
            }
        }
        break;
    case RETRY_CHOSE_NO:
        if (retry_timer >= 20) {
            retry_state = 0;
            gui_score = game_score;
            game_over = 1;
            return;
        }
        break;
    case RETRY_CHOSE_YES:
        if (retry_timer >= 30) {
            retry_state = 0;
            continues_used++;
            note("game: continue %d at frame %d\n", continues_used, (s32)input_frame, 0);
            game_score = gui_score = continues_used;
            next_increment = 0;
            player_lives = 2;
            player_bombs = 3;
            player_graze = 0;
            point_items = 0;
            player_power = 0;
            lives_earned = 0;
            return;
        }
        break;
    }
    retry_timer++;
}

/* the pause screen: Start resumes; the code, entered while paused, toggles invincibility */
static void pause_update(void)
{
    u16 p = input_pad_pressed;

    if (p & PAD_SELECT) {               /* test control: the next shot type, from the start */
        game_restart = (player.shot + 1) & 3;   /* main loads it, off the scratchpad stack */
        return;
    }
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
        for (i = 1; i < 12; i++)
            prof_worst[i] = d[i];
    }
}

void game_update(void)
{
    if (player_out_of_lives) {          /* the player's last life went: the continue menu */
        player_out_of_lives = 0;
        retry_state = RETRY_OPENING;
        retry_timer = 0;
        note("game: out of lives at frame %d\n", (s32)input_frame, 0, 0);
    }
    if (retry_state) {
        retry_update();
        return;
    }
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
    if (msg_stage_end) {
        msg_stage_end = 0;
        stage++;
        note("game: stage %d ends at frame %d\n", stage - 1, (s32)input_frame, 0);
        if (stage > 6)
            game_over = 1;              /* the ending comes later */
        else
            game_next_stage = 1;        /* main loads it, off the scratchpad stack */
        return;
    }
    gm_frame();                 /* GameManager's callback comes first */
    shake_update();
    if (spell_bg_state) {       /* the stage's, before the enemies' scripts */
        if (spell_bg_ticks == 60)
            spell_bg_state = 2;
        spell_bg_ticks++;
        anm_run(&spell_bg);
    }
    msg_update();
    if (msg_stage_finished == 1) {
        stage_clear();
        msg_stage_finished = 2;
        note("game: stage %d clear at frame %d, bonus %d\n", stage, (s32)input_frame, stage_score);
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

/* label then n, at (x, y) in the field */
static void line(int y, char *label, s32 n, u32 col)
{
    char s[40], *d = s;

    while (*label)
        *d++ = *label++;
    number(d, n);
    text(FIELD_X + 20, FIELD_Y + y, s, 1, col, col, 0);
}

/* the stage clear (Gui_OnDraw's finishedStage): the sum, then the bonus as it was paid */
static void draw_stage_clear(void)
{
    static char *ranks[5] = {"Easy Rank      * 0.5", "Normal Rank    * 1.0", "Hard Rank      * 1.2",
                             "Lunatic Rank   * 1.5", "Extra Rank     * 2.0"};
    int y = 56;

    text(FIELD_X + 20, FIELD_Y + y, stage < 6 ? "Stage Clear" : "All Clear!", 1, RGB(240, 208, 64), RGB(240, 208, 64), 0);
    y += 20;
    line(y, "Stage * 1000 = ", stage * 1000, 0x808080);
    line(y += 10, "Power *  100 = ", player_power * 100, RGB(160, 144, 208));
    line(y += 10, "Graze *   10 = ", player_graze * 10, RGB(128, 160, 240));
    line(y += 10, "    * Point Item ", point_items, RGB(240, 128, 128));
    if (stage >= 6) {
        line(y += 10, "Player    = ", player_lives * 3000000, RGB(240, 240, 128));
        line(y += 10, "Bomb      = ", player_bombs * 1000000, RGB(240, 240, 128));
    }
    y += 20;
    text(FIELD_X + 20, FIELD_Y + y, ranks[difficulty], 1, RGB(240, 128, 128), RGB(240, 128, 128), 0);
    line(y += 20, "Total     = ", stage_score, RGB(240, 240, 240));
}

/* the continue menu, in text until the HUD's sprites come (phase 5) */
static void draw_retry(void)
{
    static char credits[] = "Credits 0";
    int yes = retry_state == RETRY_YES || retry_state == RETRY_CHOSE_YES;
    int no = retry_state == RETRY_NO || retry_state == RETRY_CHOSE_NO;

    rect(FIELD_X, FIELD_Y, FIELD_W, FIELD_H, RGB(0, 0, 0), BLEND_HALF);   /* the field, darkened by half */
    if (retry_state == RETRY_OPENING)
        return;
    credits[8] = (char)('0' + MAX_CONTINUE_CREDITS - continues_used);
    text(FIELD_X + 60, FIELD_Y + 80, "Continue?", 1, RGB(240, 240, 240), RGB(192, 192, 192), 0);
    text(FIELD_X + 60, FIELD_Y + 94, credits, 1, 0x808080, 0x808080, 0);
    text(FIELD_X + 72, FIELD_Y + 116, "Yes", 1, yes ? RGB(240, 96, 96) : 0x606060, yes ? RGB(240, 96, 96) : 0x606060, 0);
    text(FIELD_X + 72, FIELD_Y + 130, "No", 1, no ? RGB(240, 96, 96) : 0x606060, no ? RGB(240, 96, 96) : 0x606060, 0);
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
    rect(FIELD_X, FIELD_Y, FIELD_W, FIELD_H, RGB(0, 0, 0), BLEND_NONE);     /* outside the shaken viewport */
    rect(clip_x, clip_y, clip_w, clip_h, RGB(24, 20, 48), 0);
    clip_rect(clip_x, clip_y, clip_w, clip_h);
    if (spell_bg_state)
        anm_draw_tiled(&spell_bg);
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
    stat(28, "score", gui_score);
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
    if (extend_flash && (extend_flash & 8))
        text(216, 160, "Extend!", 1, RGB(240, 208, 64), RGB(240, 208, 64), 0);
    if (msg_active() && msg_stage_finished == 0)    /* the words come with the HUD (phase 5) */
        text(FIELD_X + 8, FIELD_Y + FIELD_H - 14, "(dialogue)  x next  select skips", 1, 0x707070, 0x707070, 0);
    if (msg_stage_finished)
        draw_stage_clear();
    if (retry_state)
        draw_retry();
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
