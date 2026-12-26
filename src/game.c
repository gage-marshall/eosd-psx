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
#include "sound.h"
#include "types.h"
#include "replay.h"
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
#include "game.h"
#include "hud.h"
#include "banner.h"
#include "stage.h"
#include "music.h"
#include "stagemenu.h"
#include "config.h"
#include "save.h"
#include "exins.h"

#define FIELD_X 16
#define FIELD_Y 8
#define FIELD_W 192
#define FIELD_H 224

static int stage = 1, paused, code_pos, shot_type, continues_used;
int game_seen_ending;
static u32 prof_win[2];         /* tools/padscript.py --window: the profile's averages over these frames */
int game_completed;                 /* the last stage cleared: the score table's (C) */
int game_practice, game_practice_stage;     /* Practice Start: one stage (0-based), then the results */
s32 game_lost;                      /* TV frames lost to slowdown this game (main counts them) */
static int retry_state;                  /* the continue menu is open */
static s32 stage_score;                 /* the stage clear's bonus, for its screen */
static int shake_timer, shake_dur, shake_from, shake_to;
static int clip_x = FIELD_X, clip_y = FIELD_Y, clip_w = FIELD_W, clip_h = FIELD_H;

#define MAX_CONTINUE_CREDITS    3
static u16 code[10] = {PAD_UP, PAD_UP, PAD_DOWN, PAD_DOWN, PAD_LEFT, PAD_RIGHT, PAD_LEFT, PAD_RIGHT,
                       PAD_CIRCLE, PAD_CROSS};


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
    hud_redraw();                       /* the field moves over the frame */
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
    if (msg_load(stage, shot_type / 2))
        return -1;
    if (hud_load()) {
        printf("game: no HUD sheets\n");
        return -1;
    }
    if (banner_load(stage))
        printf("game: no name banners\n");
    gm_time_stopped = 0;
    if (stage_load(stage))
        printf("game: no background\n");
    music_play(stage_song(0));          /* GameManager's AddedCallback: the stage's song */
    spell_bg_state = 0;
    shake_dur = 0;
    region_x = FX(32);
    region_y = FX(16);
    clip_x = FIELD_X, clip_y = FIELD_Y, clip_w = FIELD_W, clip_h = FIELD_H;
    if (anm_load(spell_bg_sheets[stage], SCRIPT_SPELL_BG))
        printf("game: no spell card background\n");
    return 0;
}

int game_difficulty = NORMAL;

int game_shot(void) { return shot_type; }
int game_stage(void) { return stage > 6 ? 6 : stage; }
int game_continues(void) { return continues_used; }       /* the difficulty select's, kept for restarts */

int game_init(int shot)
{
    gm_start(game_difficulty);
    gm_time_stopped = 0;
    shot_type = shot;
    stage = game_practice ? game_practice_stage + 1 : difficulty == EXTRA ? 7 : 1;
    continues_used = 0;
    game_completed = 0;
    game_lost = 0;
    player_deaths = 0;
    player_lives = cfg_lives;
    player_bombs = cfg_bombs;
    player_power = 0;
    if (test_flags & 2)
        player_invincible = 1;
    if (difficulty == EXTRA) {          /* the defaults, and no extends */
        player_lives = 2;
        player_bombs = 3;
        lives_earned = 4;
    }
    if (game_practice) {                /* GameManager_AddedCallback: the defaults, and power for the stage */
        player_lives = 2;               /* DEFAULT_LIFE_COUNT */
        player_bombs = 3;               /* DEFAULT_BOMB_COUNT */
        player_power = stage == 1 ? 0 : stage == 2 ? MAX_POWER / 2 : MAX_POWER;
        hud_high_score = (s32)save.practice[shot][stage - 1][difficulty];
    } else {                            /* GetHighScore: the table's best, at least 1,000,000 */
        hud_high_score = (s32)save.scores[shot][difficulty][0].score;
        if (hud_high_score < 1000000)
            hud_high_score = 1000000;
    }
    if (host_load("test/window.bin", prof_win, 8) != 8)   /* tools/padscript.py --window */
        prof_win[0] = prof_win[1] = 0;
    if (game_load_stage())
        return -1;
    if ((test_flags & 4) && !game_practice) {     /* a test: stage 6 cleared at once, on to the ending */
        stage = 6;
        msg_stage_end = 1;
    }
    return 0;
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
    int r;

    if (game_practice || continues_used >= MAX_CONTINUE_CREDITS || difficulty >= EXTRA) {
        retry_state = 0;
        gui_score = game_score;
        game_over = GAME_RESULTS;
        return;
    }
    r = smenu_retry_update(input_pressed);
    if (r == SMENU_QUIT) {
        retry_state = 0;
        gui_score = game_score;
        game_over = GAME_RESULTS;
    } else if (r == SMENU_CONTINUE) {
        retry_state = 0;
        continues_used++;
        replay_abandon();               /* no replay of a continued game, as on PC */
        note("game: continue %d at frame %d\n", continues_used, (s32)input_frame, 0);
        game_score = gui_score = continues_used;
        next_increment = 0;
        player_lives = 2;
        player_bombs = 3;
        player_graze = 0;
        point_items = 0;
        player_power = 0;
        lives_earned = 0;
        hud_redraw();
    }
}

/*
 * The pause menu (OnUpdateGameMenu): Start or Return to Game resumes, Return to Title quits. The code,
 * entered while paused, toggles invincibility as the menu closes: its last button, cross, would choose a
 * menu item, so it goes to the code instead.
 */
static void pause_update(void)
{
    u16 p = input_pad_pressed, menu = input_pressed;
    int r;

    if ((p & PAD_SELECT) && !(input_keys[KEY_MENU] & PAD_SELECT)) {     /* test control: the next shot type */
        game_restart = (player.shot + 1) & 3;   /* main loads it, off the scratchpad stack */
        return;
    }
    if (p) {
        if (code_pos < 10 && (p & code[code_pos])) {
            if (++code_pos == 10)
                menu &= ~BTN_SHOOT;
        } else if (code_pos < 10)
            code_pos = (p & code[0]) ? 1 : 0;
    }
    r = smenu_pause_update(menu, (menu & BTN_MENU) != 0);
    if (r == SMENU_RESUME) {
        paused = 0;
        if (code_pos == 10) {
            player_invincible ^= 1;
            hud_redraw();
            sound_chime();
        }
    } else if (r == SMENU_QUIT) {
        paused = 0;
        gui_score = game_score;
        game_over = 1;
    }
}

/* Test runs: where the worst CPU frame's time went, in scanlines (root counter 1) */
#define T1_CNT  (*(volatile u32 *)0x1F801110)
#define PROF(n) (prof_t[n] = T1_CNT)
static u32 bg_sum, bg_quads, bg_frames;
extern int bullet_stats[6];
static int prof_bstats[6];
static u32 prof_wsum[13], prof_wb[6], prof_wn;
static u32 prof_t[13], prof_worst[13], prof_worst_total, prof_frame_no, prof_counts[4], gpu_worst, gpu_worst_frame, gpu_counts[3];

static void prof_frame(void)
{
    u32 total = 0, d[13];
    int i;

    for (i = 1; i < 12; i++) {
        d[i] = (prof_t[i] - prof_t[i == 6 ? 12 : i - 1]) & 0xFFFF;     /* 6: the background, from 12 */
        if (d[i] > 2000)
            return;                             /* a bad read of the counter */
        total += d[i];
    }
    bg_sum += d[6], bg_quads += (u32)stage_quads, bg_frames++;
    if (input_frame >= prof_win[0] && input_frame < prof_win[1]) {
        for (i = 1; i < 12; i++)
            prof_wsum[i] += d[i];
        for (i = 0; i < 6; i++)
            prof_wb[i] += (u32)bullet_stats[i];
        prof_wsum[0] += (u32)bullet_count;
        prof_wsum[12] += (u32)effect_count;
        prof_wn++;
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
        for (i = 0; i < 6; i++)
            prof_bstats[i] = bullet_stats[i];
        for (i = 1; i < 12; i++)
            prof_worst[i] = d[i];
    }
}

void game_update(void)
{
    if (replay_state == REPLAY_PLAY) {  /* the replay's buttons for the pad's; Start, or its end, stops it */
        if (input_pad_pressed & PAD_START || player_out_of_lives || !replay_next()) {
            player_out_of_lives = 0;
            game_over = 1;
            return;
        }
    }
    if (player_out_of_lives) {          /* the player's last life went: the continue menu */
        player_out_of_lives = 0;
        retry_state = 1;
        smenu_retry_open();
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
    if (input_pressed & BTN_MENU) {
        paused = 1;
        code_pos = 0;
        smenu_pause_open();
        return;
    }
    replay_put();                       /* a frame of play: its buttons, while recording */
    if (msg_stage_end) {
        msg_stage_end = 0;
        if (game_practice) {            /* MSG_OPCODE_STAGE_END in practice: straight to the results */
            gui_score = game_score;
            game_over = GAME_RESULTS;
            return;
        }
        stage++;
        note("game: stage %d ends at frame %d\n", stage - 1, (s32)input_frame, 0);
        if (stage == 7 && difficulty < EXTRA)   /* the ending's: seen before, it may be skipped */
            game_seen_ending = continues_used ? save.cleared[shot_type][difficulty] >= 6
                                              : save.cleared_nc[shot_type][difficulty] >= 6;
        {                               /* Clrd, as GameManager's stage end */
            if (!continues_used && save.cleared_nc[shot_type][difficulty] < stage - 1)
                save.cleared_nc[shot_type][difficulty] = (u8)(stage - 1);
            if (save.cleared[shot_type][difficulty] < stage - 1)
                save.cleared[shot_type][difficulty] = (u8)(stage - 1);
        }
        if (stage > 6) {                /* stage 6, or the Extra stage */
            game_completed = 1;
            game_over = difficulty < EXTRA ? GAME_ENDING : GAME_RESULTS;
        }
        else
            game_next_stage = 1;        /* main loads it, off the scratchpad stack */
        return;
    }
    gm_frame();                 /* GameManager's callback comes first */
    shake_update();
    if (gm_time_stopped)        /* Sakuya's time stop: the stage stands, her card's background darkens */
        spell_bg.color = 0x60803030;
    else
        stage_update();
    if (spell_bg_state && !gm_time_stopped) {   /* the stage's, before the enemies' scripts */
        if (spell_bg_ticks == 60)
            spell_bg_state = 2;
        spell_bg_ticks++;
        anm_run(&spell_bg);
    }
    if (!gm_time_stopped) {
        hud_update(enemy_boss_present());   /* Gui_OnUpdate: its elements, then the dialogue */
        banner_update();
        msg_update();
    }
    if (msg_stage_finished == 1) {
        stage_clear();
        msg_stage_finished = 2;
        note("game: stage %d clear at frame %d, bonus %d\n", stage, (s32)input_frame, stage_score);
    }
    /* the PC's order: player, enemies (and their scripts), bullets */
    PROF(0);
    if (!gm_time_stopped)
        player_update();
    PROF(1);
    enemies_update();
    PROF(2);
    effects_update();
    PROF(3);
    if (!gm_time_stopped) {
        items_update();         /* the PC runs items at the start of the bullets' frame */
        PROF(4);
        bullets_update();
    }
    PROF(5);
}

void game_draw(void)
{
    PROF(12);
    rect(FIELD_X, FIELD_Y, FIELD_W, FIELD_H, RGB(0, 0, 0), BLEND_NONE);     /* outside the shaken viewport */
    rect(clip_x, clip_y, clip_w, clip_h, stage_fog_rgb(), BLEND_NONE);
    clip_rect(clip_x, clip_y, clip_w, clip_h);
    if (spell_bg_state != 2)            /* the PC stops drawing it once the card's has faded in */
        stage_draw();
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
    clip_rect(FIELD_X, FIELD_Y, FIELD_W, FIELD_H);     /* the Gui's, unshaken */
    if (msg_stage_finished)
        hud_draw_stage_clear(stage, player_graze, player_power, point_items, player_lives, player_bombs, difficulty,
                             stage_score);
    msg_draw();
    banner_draw();
    hud_draw_field();
    clip_rect(0, 0, 320, 240);
    hud_draw_panel();
    smenu_draw(MAX_CONTINUE_CREDITS - continues_used);
}

void game_debug(void)
{
    int i, n = 0;
    Bullet *b = bullets;

    printf("worst frame %d lines: update player %d enemies %d effects %d items %d bullets %d\n",
           (int)prof_worst_total, (int)prof_worst[1], (int)prof_worst[2], (int)prof_worst[3], (int)prof_worst[4],
           (int)prof_worst[5]);
    {
        extern u32 stage_tv, stage_tr, stage_te, stage_n, stage_cz, stage_cv, stage_cp, stage_cb, stage_tb, stage_fb, stage_tf;
        if (stage_n)
            printf("  background per frame: %d copies in depth, %d visible, %d pieces projected\n",
                   (int)(stage_cz / stage_n), (int)(stage_cv / stage_n), (int)(stage_cp / stage_n));
            printf("  background: %d cache rebuilds in %d frames, %d lines each\n", (int)stage_cb, (int)stage_n,
                   stage_cb ? (int)(stage_tb / stage_cb) : 0);
            printf("  background: %d fog builds, %d lines each\n", (int)stage_fb, stage_fb ? (int)(stage_tf / stage_fb) : 0);
            printf("  background per frame: cull %d, project %d of %d (with emit) lines\n", (int)(stage_tv / stage_n),
                   (int)(stage_tr / stage_n), (int)(stage_te / stage_n));
    }
    printf("  %d tint uploads in it; background on average %d lines, %d quads\n", (int)prof_counts[3],
           bg_frames ? (int)(bg_sum / bg_frames) : 0, bg_frames ? (int)(bg_quads / bg_frames) : 0);
    printf("  at frame %d with %d bullets, %d effects, %d items; worst GPU %d lines at frame %d (%d, %d, %d)\n",
           (int)prof_frame_no, (int)prof_counts[0], (int)prof_counts[1], (int)prof_counts[2], (int)gpu_worst,
           (int)gpu_worst_frame, (int)gpu_counts[0], (int)gpu_counts[1], (int)gpu_counts[2]);
    if (prof_wn) {
        printf("frames %d-%d, on average: %d bullets, %d effects; update player %d enemies %d effects %d items %d bullets %d\n",
               (int)prof_win[0], (int)prof_win[1], (int)(prof_wsum[0] / prof_wn), (int)(prof_wsum[12] / prof_wn),
               (int)(prof_wsum[1] / prof_wn), (int)(prof_wsum[2] / prof_wn), (int)(prof_wsum[3] / prof_wn),
               (int)(prof_wsum[4] / prof_wn), (int)(prof_wsum[5] / prof_wn));
        printf("  draw background %d enemies %d player %d effects %d items %d bullets %d\n", (int)(prof_wsum[6] / prof_wn),
               (int)(prof_wsum[7] / prof_wn), (int)(prof_wsum[8] / prof_wn), (int)(prof_wsum[9] / prof_wn),
               (int)(prof_wsum[10] / prof_wn), (int)(prof_wsum[11] / prof_wn));
        printf("  bullets by C: %d spawning, %d ex moves, %d despawning; drawn by C %d, plain %d, flares %d\n",
               (int)(prof_wb[0] / prof_wn), (int)(prof_wb[1] / prof_wn), (int)(prof_wb[2] / prof_wn),
               (int)(prof_wb[3] / prof_wn), (int)(prof_wb[4] / prof_wn), (int)(prof_wb[5] / prof_wn));
    }
    printf("  bullets by C: %d spawning, %d ex moves, %d despawning; drawn by C %d, plain %d, flares %d\n",
           prof_bstats[0], prof_bstats[1], prof_bstats[2], prof_bstats[3], prof_bstats[4], prof_bstats[5]);
    printf("  draw background %d (%d quads) enemies %d player %d effects %d items %d bullets %d\n", (int)prof_worst[6], stage_quads, (int)prof_worst[7],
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
