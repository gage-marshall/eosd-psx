/*
 * ResultScreen (ResultScreen.cpp): the high score tables, the spell card history, and after a game the
 * name entry and the stats. Its 38 sprites run result00-03's scripts, as the PC's; the tables and stats
 * are the ascii font through hud_print, at the PC's coordinates.
 *
 * The PC draws the shot types' and the spell cards' names with a Windows font at run time: here they
 * come rendered (gen/msg/result.txb, tools/resulttext.py) into 4bpp line slots, as the music room's.
 * There are no replays yet, so the stats go straight back to the main menu. Name entry: cross types,
 * circle deletes, Start (the PC's Esc) is done.
 */
#include <stdio.h>
#include "types.h"
#include "fs.h"
#include "host.h"
#include "anm.h"
#include "input.h"
#include "sound.h"
#include "hud.h"
#include "gm.h"
#include "game.h"
#include "player.h"
#include "save.h"
#include "result.h"
#include "enemy.h"

#define VMS         38              /* result00's 8 scripts, result01's 7, result02's 22, result03's 1 */
#define RESULT00    0x100           /* ANM_OFFSET_RESULT00.. */
#define RESULT01    0x108
#define RESULT02    0x10F
#define RESULT03    0x125

#define BLACK           0xFF000000
#define DARK_GREY       0xFF505050
#define WHITE           0xFFFFFFFF
#define PINK            0xFFFFC0C0
#define PASTEL_BLUE     0xFFC0C0FF
#define PASTEL_YELLOW   0xFFFFFFC0
#define BARELY_BLUE     0xFFF0F0FF
#define BARELY_RED      0xFFFFF0F0
#define DIRTY_PALE_RED  0xFFC0A0A0
#define ALPHA(c, a)     ((u32)(a) << 24 | ((c) & 0xFFFFFF))

/* text: the result.txb lines, into 4bpp slots at (384, 256 + 14k), a CLUT at (448, 258) */
#define LINE_H      14
#define SLOTS       12
#define SLOT_Y(k)   (256 + LINE_H * (k))
#define TEXT_PAGE   (384 / 64 | 1 << 4)
#define CLUT_X      448
#define CLUT_Y      258
#define T_CHARACTER 0               /* the bank's lines: shot type names, */
#define T_UNKNOWN   4               /* "??????", */
#define T_SPELL     5               /* then the spell cards by number */

#define SPELLS_PER_PAGE 10
#define SPELL_PAGES     7           /* 64 spell cards, ten a page */
#define KEY_COLUMNS     16
#define KEY_ROWS        6
#define KEYS            (KEY_COLUMNS * KEY_ROWS)
#define KEY_SPACE       94
#define KEY_END         95
#define NAME_LEN        8

enum { R_EXIT, R_INIT, R_CHOOSE, R_EXITING, R_SCORES, R_SPELLS, R_NAME, R_STATS, R_STATS_OUT };
enum { C_EASY, C_NORMAL, C_HARD, C_LUNATIC, C_EXTRA, C_SPELLS, C_QUIT };

/* TH_KEYBOARD; its half-width middle dot (a Shift-JIS byte the font lacks) is left out */
static char keyboard[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ.,:; @abcdefghijklmnopqrstuvwxyz+-/*=%0123456789(){}[]<>#!?'\"$      --";

static AnmVm vms[VMS];
#define rtext   menu_buf
static int text_lines;
static int state, timer, cursor, saved_scores, saved_spells, keyboard_cursor, character, spell_page, diff;
static int slot_shown[SLOTS];
static int new_slot, new_shot, last_state;          /* the name entry's row: its table and place, or -1 */
static char new_name[NAME_LEN + 1];

/* ----------------------------------------------------------------------------- text lines */

static u16 c15(u32 rgb)
{
    return (u16)((rgb >> 19 & 31) | (rgb >> 11 & 31) << 5 | (rgb >> 3 & 31) << 10);
}

static void make_clut(void)             /* white on black, as the PC's DrawTextToTexture calls here */
{
    static u16 cl[32];              /* two rows: an upload is whole 16-word blocks */

    cl[0] = 0;
    cl[1] = c15(0xFFFFFF);
    cl[2] = c15(0xFFFFFF) | 0x8000;
    cl[3] = 0x0421;
    cl[4] = 0x8000;
    cl[5] = c15(0x808080);
    upload(CLUT_X, CLUT_Y, 16, 2, (u32 *)cl);
}

static int line_width(int n)
{
    return n >= 0 && n < text_lines ? (int)(rtext[3 + 2 * n] & 0xFFFF) : 0;
}

static void fill_slot(int k, int n)     /* bank line n into slot k, once */
{
    static u32 stage[64 * LINE_H / 2];
    u8 *dst = (u8 *)stage, *src;
    int w, y, x, pitch;

    if (slot_shown[k] == n)
        return;
    slot_shown[k] = n;
    for (y = 0; y < (int)(sizeof stage / 4); y++)
        stage[y] = 0;
    if (n >= 0 && n < text_lines) {
        w = line_width(n);
        pitch = w / 2;
        if (w > 256)
            w = 256;
        src = (u8 *)rtext + rtext[2 + 2 * n];
        for (y = 0; y < LINE_H; y++)
            for (x = 0; x < w / 2; x++)
                dst[y * 128 + x] = src[y * pitch + x];
    }
    upload(384, SLOT_Y(k), 64, LINE_H, stage);
}

static void draw_slot(int k, int n, s32 x, s32 y, u32 bgr)  /* slot k, holding line n, at PC (x, y), 16.16 */
{
    u32 *p;
    int w = line_width(n);

    if (w <= 0)
        return;
    p = prim(5);
    p[0] = 0xE1000000 | TEXT_PAGE | 1 << 10;
    p[1] = 0x66000000 | bgr;                                /* textured rectangle, semi, modulated */
    p[2] = (u32)((y >> 17) & 0xFFFF) << 16 | (u32)((x >> 17) & 0xFFFF);
    p[3] = (u32)(CLUT_X / 16 | CLUT_Y << 6) << 16 | (u32)(SLOT_Y(k) - 256) << 8;
    p[4] = (u32)LINE_H << 16 | (u32)w;
}

/* ----------------------------------------------------------------------------- formatting */

static char *put_int(char *d, s32 n, int width)         /* "%*d" */
{
    char tmp[12];
    int k = 0, neg = n < 0;
    u32 u = (u32)(neg ? -n : n);

    do {
        tmp[k++] = (char)('0' + u % 10);
        u /= 10;
    } while (u);
    if (neg)
        tmp[k++] = '-';
    while (width-- > k)
        *d++ = ' ';
    while (k)
        *d++ = tmp[--k];
    *d = 0;
    return d;
}

static char *put_str(char *d, char *s, int width)       /* "%*s" */
{
    int n = 0;

    while (s[n])
        n++;
    while (width-- > n)
        *d++ = ' ';
    while (*s)
        *d++ = *s++;
    *d = 0;
    return d;
}

static char *put_pct(char *d, s32 hundredths)           /* "    %3.2f%%" */
{
    d = put_str(d, "", 4);
    d = put_int(d, hundredths / 100, 3);
    *d++ = '.';
    *d++ = (char)('0' + hundredths / 10 % 10);
    *d++ = (char)('0' + hundredths % 10);
    *d++ = '%';
    *d = 0;
    return d;
}

/* ----------------------------------------------------------------------------- the scores */

/* LinkScoreEx: the game's score into its table (best first): its place, or SAVE_SLOTS if it is not in it */
static int link_score(int shot, int d, s32 score, int stage)
{
    SaveScore *t = save.scores[shot][d];
    int k, i;

    for (k = 0; k < SAVE_SLOTS; k++)
        if ((u32)score > t[k].score)
            break;
    if (k == SAVE_SLOTS)
        return k;
    for (i = SAVE_SLOTS - 1; i > k; i--)
        t[i] = t[i - 1];
    t[k].score = (u32)score;
    t[k].stage = (u8)stage;
    for (i = 0; i < NAME_LEN; i++)
        t[k].name[i] = ' ';
    t[k].name[NAME_LEN] = 0;
    return k;
}

static void interrupt_all(int n)
{
    int i;

    for (i = 0; i < VMS; i++)
        vms[i].interrupt = (s16)n;
}

static void light_menu(void)            /* the difficulty menu's items: the chosen one nudged */
{
    int i;

    for (i = 0; i <= 6; i++) {
        vms[1 + i].color = i == cursor ? DARK_GREY : ALPHA(BLACK, 0xB0);
        vms[1 + i].offset[0] = vms[1 + i].offset[1] = i == cursor ? FX(-4) : 0;
    }
}

static int move_v(int len)              /* MoveResultCursor */
{
    if (input_pressed & BTN_UP) {
        if (--cursor < 0)
            cursor += len;
        sound_play(SOUND_MOVE_CURSOR);
        return 1;
    }
    if (input_pressed & BTN_DOWN) {
        if (++cursor >= len)
            cursor -= len;
        sound_play(SOUND_MOVE_CURSOR);
        return 1;
    }
    return 0;
}

static int move_h(int len)              /* MoveResultCursorHorizontally */
{
    if (input_pressed & BTN_LEFT) {
        if (--cursor < 0)
            cursor += len;
        sound_play(SOUND_MOVE_CURSOR);
        return 1;
    }
    if (input_pressed & BTN_RIGHT) {
        if (++cursor >= len)
            cursor -= len;
        sound_play(SOUND_MOVE_CURSOR);
        return 1;
    }
    return 0;
}

int result_open(int from_game)
{
    int i, k, got;

    anm_unload_all();
    if (anm_load_backdrop("result") || anm_load("ascii", 0) || anm_load("result00", RESULT00)
        || anm_load("result01", RESULT01) || anm_load("result02", RESULT02) || anm_load("result03", RESULT03))
        return -1;
    for (i = 0; i < VMS; i++) {
        anm_set_script(&vms[i], RESULT00 + i);
        vms[i].pos[0] = vms[i].pos[1] = 0;
        vms[i].offset[0] = vms[i].offset[1] = 0;
    }
    got = fs_load("msg/result.txb", rtext, MENU_BUF_SIZE);
    text_lines = got >= 8 && rtext[0] == 0x30425854 ? (int)rtext[1] : 0;     /* 'TXB0' */
    if (!text_lines)
        printf("result: no text (%d): run tools/convert.py with --thcrap\n", got);
    make_clut();
    for (i = 0; i < SLOTS; i++)
        slot_shown[i] = -2;
    timer = 0;
    cursor = C_NORMAL;
    saved_scores = saved_spells = 0;
    keyboard_cursor = 0;
    new_slot = -1;
    last_state = R_SCORES;
    character = spell_page = -1;
    state = from_game ? R_NAME : R_INIT;
    if (from_game && game_practice) {   /* the state EXIT: the stage's practice best, then the menu */
        k = game_stage() - 1;
        if (save.practice[game_shot()][k][difficulty] < (u32)game_score)
            save.practice[game_shot()][k][difficulty] = (u32)game_score;
        state = R_EXIT;
    }
    return 0;
}

static void name_update(void)           /* HandleResultKeyboard */
{
    int i;

    if (timer == 0) {
        character = game_shot() >> 1;
        diff = difficulty;
        new_shot = game_shot();
        interrupt_all(diff + 3);
        new_slot = link_score(new_shot, diff, game_score, game_completed ? 99 : game_stage());
        if (new_slot >= SAVE_SLOTS) {
            new_slot = -1;
            goto stats;
        }
        cursor = 0;
        for (i = 0; i <= NAME_LEN; i++)
            new_name[i] = 0;
    }
    if (timer < 30)
        return;
    if (input_pressed & BTN_UP) {
        do {
            keyboard_cursor -= KEY_COLUMNS;
            if (keyboard_cursor < 0)
                keyboard_cursor += KEYS;
        } while (keyboard[keyboard_cursor] == ' ' && keyboard_cursor < KEY_SPACE);
        sound_play(SOUND_MOVE_CURSOR);
    }
    if (input_pressed & BTN_DOWN) {
        do {
            keyboard_cursor += KEY_COLUMNS;
            if (keyboard_cursor >= KEYS)
                keyboard_cursor -= KEYS;
        } while (keyboard[keyboard_cursor] == ' ' && keyboard_cursor < KEY_SPACE);
        sound_play(SOUND_MOVE_CURSOR);
    }
    if (input_pressed & BTN_LEFT) {
        do {
            keyboard_cursor--;
            if (keyboard_cursor % KEY_COLUMNS == KEY_COLUMNS - 1)
                keyboard_cursor += KEY_COLUMNS;
            if (keyboard_cursor < 0)
                keyboard_cursor = KEY_COLUMNS - 1;
        } while (keyboard[keyboard_cursor] == ' ' && keyboard_cursor < KEY_SPACE);
        sound_play(SOUND_MOVE_CURSOR);
    }
    if (input_pressed & BTN_RIGHT) {
        do {
            keyboard_cursor++;
            if (!(keyboard_cursor % KEY_COLUMNS))
                keyboard_cursor -= KEY_COLUMNS;
        } while (keyboard[keyboard_cursor] == ' ' && keyboard_cursor < KEY_SPACE);
        sound_play(SOUND_MOVE_CURSOR);
    }
    if (input_pad_pressed & PAD_START)  /* the PC's Esc: done (here Start would otherwise type) */
        goto done;
    i = cursor >= NAME_LEN ? NAME_LEN - 1 : cursor;         /* GET_NAME_CURSOR */
    if (input_pressed & BTN_SHOOT) {    /* cross types */
        if (keyboard_cursor == KEY_END)
            goto done;
        save.scores[new_shot][diff][new_slot].name[i] =
            keyboard_cursor < KEY_SPACE ? keyboard[keyboard_cursor] : ' ';
        if (cursor < NAME_LEN && ++cursor == NAME_LEN)
            keyboard_cursor = KEY_END;
        sound_play(SOUND_MENU_SELECT);
    }
    if (input_pressed & BTN_RETURNMENU) {
        if (cursor > 0) {
            cursor--;
            save.scores[new_shot][diff][new_slot].name[cursor >= NAME_LEN ? NAME_LEN - 1 : cursor] = ' ';
        }
        sound_play(SOUND_MENU_CANCEL);
    }
    return;
done:
    sound_play(SOUND_MENU_CANCEL);
stats:
    new_slot = -1;
    state = R_STATS;
    timer = -1;
    interrupt_all(2);
}

int result_update(void)
{
    int i;

    switch (state) {
    case R_EXIT:
        return 1;
    case R_INIT:
        if (timer == 0) {
            for (i = 0; i < VMS; i++) {
                vms[i].interrupt = 1;
                vms[i].flags |= VM_COLOR_ADD;
                vms[i].color &= BLACK;
            }
            light_menu();
        }
        if (timer < 20)
            break;
        state = R_CHOOSE;
        timer = 0;
        /* fall through */
    case R_CHOOSE:
        move_v(7);
        light_menu();
        if (input_pressed & BTN_SELECTMENU) {
            if (cursor <= C_EXTRA || cursor == C_SPELLS) {
                interrupt_all(cursor + 3);
                diff = cursor;
                state = last_state = cursor == C_SPELLS ? R_SPELLS : R_SCORES;
                timer = 0;
                cursor = cursor == C_SPELLS ? saved_spells : saved_scores;
                character = spell_page = -1;
            } else {
                interrupt_all(2);
                state = R_EXITING;
                timer = 0;
                sound_play(SOUND_MENU_CANCEL);
            }
        }
        if (input_pressed & BTN_RETURNMENU) {
            cursor = C_QUIT;
            sound_play(SOUND_MENU_CANCEL);
        }
        break;
    case R_EXITING:
        if (timer >= 60)
            return 1;
        break;
    case R_SCORES:
        if (character != cursor && timer == 20)
            character = cursor;
        if (timer < 30)
            break;
        if (move_h(2)) {
            timer = 0;
            interrupt_all(diff + 3);
        }
        goto back;
    case R_SPELLS:
        if (spell_page != cursor && timer == 20)
            spell_page = cursor;
        if (timer < 30)
            break;
        if (move_h(SPELL_PAGES)) {
            timer = 0;
            interrupt_all(diff + 3);
        }
    back:
        if (input_pressed & BTN_RETURNMENU) {
            sound_play(SOUND_MENU_CANCEL);
            if (state == R_SCORES)
                saved_scores = cursor;
            else
                saved_spells = cursor;
            state = R_INIT;
            timer = 1;
            interrupt_all(1);
            cursor = diff;
        }
        break;
    case R_NAME:
        name_update();
        break;
    case R_STATS:                       /* CheckConfirmButton */
        if (timer <= 30)
            vms[37].interrupt = 16;
        if (timer >= 90 && (input_pressed & BTN_SELECTMENU)) {
            vms[37].interrupt = 2;
            timer = 0;
            state = R_STATS_OUT;
        }
        break;
    case R_STATS_OUT:                   /* no replays to save: back to the main menu */
        if (timer >= 30) {
            state = R_EXIT;
            return 1;
        }
        break;
    }
    for (i = 0; i < VMS; i++)
        anm_run(&vms[i]);
    timer++;
    return 0;
}

/* ----------------------------------------------------------------------------- drawing */

static void score_row(s32 x, s32 y, SaveScore *e, u32 color)    /* "%8s %9d(%d)" */
{
    static char s[32];
    char *d;

    d = put_str(s, e->name, 8);
    *d++ = ' ';
    d = put_int(d, (s32)e->score, 9);
    *d++ = '(';
    *d++ = e->stage <= 6 ? (char)('0' + e->stage) : e->stage == 7 ? '1' : 'C';
    *d++ = ')';
    *d = 0;
    hud_print_fx(x, y, s, color, FX(1));
}

static void draw_scores(s32 x, s32 y)
{
    static char s[16], name[NAME_LEN + 1];
    SaveScore *a, *b;
    u32 ca, cb;
    int i, k, typing = state == R_NAME && new_slot >= 0;

    fill_slot(0, T_CHARACTER + 2 * character);
    fill_slot(1, T_CHARACTER + 2 * character + 1);
    draw_slot(0, T_CHARACTER + 2 * character, x, y,
              typing && (new_shot & 1) ? 0x404040 : 0x808080);
    draw_slot(1, T_CHARACTER + 2 * character + 1, x + FX(320), y,
              typing && !(new_shot & 1) ? 0x404040 : 0x808080);
    y += FX(36);
    a = save.scores[2 * character][diff];
    b = save.scores[2 * character + 1][diff];
    for (i = 0; i < SAVE_SLOTS; i++) {
        ca = PINK;
        cb = PASTEL_BLUE;
        if (typing) {
            ca = ALPHA(PINK, 0x80);
            cb = ALPHA(PASTEL_BLUE, 0x80);
            if (i == new_slot) {        /* the row being named: its cursor under the name */
                for (k = 0; k < NAME_LEN; k++)
                    name[k] = ' ';
                name[NAME_LEN] = 0;
                name[cursor >= NAME_LEN ? NAME_LEN - 1 : cursor] = '_';
                if (!(new_shot & 1)) {
                    ca = BARELY_BLUE;
                    hud_print_fx(x + FX(36), y, name, ca, FX(1));
                } else {
                    cb = BARELY_RED;
                    hud_print_fx(x + FX(336), y, name, cb, FX(1));
                }
            } else if (!(new_shot & 1))
                ca = ALPHA(PASTEL_YELLOW, 0x80);
            else
                cb = ALPHA(PASTEL_BLUE, 0xC0);
        }
        put_int(s, i + 1, 2);
        hud_print_fx(x, y, s, ca, FX(1));
        score_row(x + FX(36), y, &a[i], ca);
        score_row(x + FX(336), y, &b[i], cb);
        y += FX(18);
    }
}

static void draw_spells(s32 x, s32 y)
{
    static char s[16];
    char *d;
    int i, id;
    u32 c;

    y += FX(16);
    for (i = 0; i < SPELLS_PER_PAGE; i++) {
        id = spell_page * SPELLS_PER_PAGE + i;
        if (id >= SAVE_SPELLS)
            break;
        if (save.attempts[id] == 0)
            c = ALPHA(PASTEL_BLUE, 0x80);
        else if (save.captures[id] == 0)
            c = DIRTY_PALE_RED;
        else
            c = BARELY_BLUE - (u32)i * 0x080800;
        d = put_str(s, "No.", 0);
        *d++ = (char)('0' + (id + 1) / 10);
        *d++ = (char)('0' + (id + 1) % 10);
        *d = 0;
        hud_print_fx(x, y, s, c, FX(1));
        fill_slot(2 + i, save.attempts[id] ? T_SPELL + id : T_UNKNOWN);
        draw_slot(2 + i, save.attempts[id] ? T_SPELL + id : T_UNKNOWN, x + FX(96), y, 0x808080);
        d = put_int(s, save.captures[id], 3);
        *d++ = '/';
        put_int(d, save.attempts[id], 3);
        hud_print_fx(x + FX(368), y, s, c, FX(1));
        y += FX(30);
    }
}

static void draw_keyboard(void)
{
    static char s[2];
    s32 x, y, sc, dx;
    int r, c, k;
    u32 color;

    y = FX(356);
    for (r = 0; r < KEY_ROWS; r++) {
        x = FX(160);
        for (c = 0; c < KEY_COLUMNS; c++) {
            k = r * KEY_COLUMNS + c;
            sc = FX(1);
            dx = 0;
            color = ALPHA(0xC0C0C0, 0x60);
            if (k == keyboard_cursor) {     /* the key under the cursor swells and shrinks */
                color = PASTEL_YELLOW;
                sc = timer % 64 < 32 ? FX(1) + FX(1) / 5 + (FX(1) * 4 / 5) * (timer % 32) / 32
                                     : FX(2) - (FX(1) * 4 / 5) * (timer % 32) / 32;
                dx = -(sc - FX(1)) * 8;
            }
            s[0] = keyboard[k];
            s[1] = 0;
            if (k == KEY_SPACE)
                s[0] = (char)128;           /* SP */
            else if (k == KEY_END)
                s[0] = (char)129;           /* END */
            hud_print_fx(x + dx, y + dx, s, color, sc);
            x += FX(20);
        }
        y += FX(18);
    }
}

static void draw_stats(void)            /* DrawFinalStats */
{
    static char *diffs[] = { "     Easy", "   Normal", "     Hard", "  Lunatic", "    Extra" };
    static char s[24];
    AnmVm *vm = &vms[37];
    s32 x = vm->pos[0] + FX(224), y = vm->pos[1] + FX(32), done, slow;
    u32 c = vm->color;

    put_int(s, gui_score, 9);
    hud_print_fx(x, y, s, c, FX(1));
    y += FX(22);
    hud_print_fx(x, y, diffs[difficulty], c, FX(1));
    y += FX(22);
    if (difficulty == EASY || !game_completed) {
        done = gameplay_ticks * 100 / (difficulty < EXTRA ? 895 : 396);     /* hundredths of a percent */
        put_pct(s, done);
    } else
        put_str(s, "      100%", 0);
    hud_print_fx(x, y, s, c, FX(1));
    y += FX(22);
    put_int(s, game_continues(), 9);
    hud_print_fx(x, y, s, c, FX(1));
    y += FX(22);
    put_int(s, player_deaths, 9);
    hud_print_fx(x, y, s, c, FX(1));
    y += FX(22);
    put_int(s, bombs_used, 9);
    hud_print_fx(x, y, s, c, FX(1));
    y += FX(22);
    put_int(s, spells_captured, 9);
    hud_print_fx(x, y, s, c, FX(1));
    y += FX(22);
    /* the slowdown: the PC's (1 - 2 (rate - 0.5)), its frame rate against 60, from the frames lost */
    slow = gameplay_ticks + game_lost ? 20000 * game_lost / (gameplay_ticks + game_lost) : 0;
    put_pct(s, slow > 10000 ? 10000 : slow);
    hud_print_fx(x, y, s, c, FX(1));
}

void result_draw(void)
{
    AnmVm n;
    int i;

    anm_draw_backdrop(255);
    for (i = 0; i < VMS; i++) {
        n = vms[i];
        n.pos[0] += n.offset[0];
        n.pos[1] += n.offset[1];
        anm_draw_2d(&n);
    }
    if (vms[14].pos[0] < FX(640)) {
        if (last_state == R_SPELLS) {      /* lastResultScreenState */
            if (spell_page >= 0)
                draw_spells(vms[14].pos[0], vms[14].pos[1]);
        } else if (character >= 0)
            draw_scores(vms[14].pos[0], vms[14].pos[1]);
    }
    if (state == R_NAME && new_slot >= 0)
        draw_keyboard();
    if (state == R_STATS || state == R_STATS_OUT)
        draw_stats();
}
