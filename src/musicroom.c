/*
 * MusicRoom (MusicRoom.cpp): a list of the 17 songs, ten at a time, and the chosen one's comment.
 *
 * The PC draws its titles and comments into textures with a Windows font. Here they come rendered (in
 * English, Touhou Biolinum at 10 px) and go into 4bpp line slots in VRAM, as the dialogue's do: ten for
 * the list's rows, refilled when it scrolls, and eight for the comment, refilled when a song is chosen.
 * The PC's rows are 18 of its pixels apart and its comment lines 16; at half scale that is narrower
 * than the font, so here they are 10 and 10 of ours.
 */
#include <stdio.h>
#include "types.h"
#include "fs.h"
#include "host.h"
#include "anm.h"
#include "input.h"
#include "sound.h"
#include "music.h"
#include "hud.h"
#include "musicroom.h"
#include "enemy.h"

#define TRACKS      17
#define ROWS        10
#define DESC        8
#define LINE_H      14              /* 4bpp line slots: 64 halfwords (256 texels) wide, 14 high */
/* the list's ten slots at (384, 256), the comment's eight at (448, 272), below the text CLUTs: one
   column of eighteen would reach the sprite CLUTs at y 480 */
#define SLOT_X(k)   ((k) < ROWS ? 384 : 448)
#define SLOT_Y(k)   ((k) < ROWS ? 256 + LINE_H * (k) : 272 + LINE_H * ((k) - ROWS))
#define TEXT_PAGE(k) (SLOT_X(k) / 64 | 1 << 4)
#define CLUT_X      448
#define CLUT_Y      256             /* the titles', then the comments' */
#define MUSIC00     0x100           /* music00.anm's sprites and script */
#define WAIT        8               /* frames before input counts (CheckInputEnable) */
#define TITLES_MAX  (24 * 1024)
#define CMT_MAX     (16 * 1024)

#define titles  menu_buf                        /* the list's text, then the comment's */
#define cmt     (menu_buf + TITLES_MAX / 4)
static int title_lines, cmt_lines;
static AnmVm main_vm;
static int cursor, selected, offset, shown_offset, frames;

static u16 c15(u32 rgb)
{
    return (u16)((rgb >> 19 & 31) | (rgb >> 11 & 31) << 5 | (rgb >> 3 & 31) << 10);
}

static u16 half(u32 a, u32 b)       /* the mean of two colours, 15-bit */
{
    return c15(((a >> 1) & 0x7F7F7F) + ((b >> 1) & 0x7F7F7F));
}

/* tools/msgtext.py's six texel values, in a text colour and a shadow colour */
static void make_cluts(void)
{
    static u32 colors[2][2] = {{0xC0E0FF, 0x302080}, {0xFFE0C0, 0x300000}};    /* COLOR_MUSIC_ROOM_SONG_* */
    static u16 cl[2][16];
    int k;

    for (k = 0; k < 2; k++) {
        cl[k][0] = 0;
        cl[k][1] = c15(colors[k][0]);
        cl[k][2] = c15(colors[k][0]) | 0x8000;
        cl[k][3] = c15(colors[k][1]) | (c15(colors[k][1]) ? 0 : 0x0421);
        cl[k][4] = c15(colors[k][1]) | 0x8000;
        cl[k][5] = half(colors[k][0], colors[k][1]);
    }
    upload(CLUT_X, CLUT_Y, 16, 2, (u32 *)cl);
}

/* line n of a bank into slot k */
static void fill_slot(int k, u32 *bank, int lines, int n)
{
    static u32 stage[64 * LINE_H / 2];
    u8 *dst = (u8 *)stage, *src;
    u32 *e;
    int w, y, x, pitch;

    for (y = 0; y < (int)(sizeof stage / 4); y++)
        stage[y] = 0;
    if (n >= 0 && n < lines) {
        e = bank + 2 + n * 2;
        w = (int)(e[1] & 0xFFFF);
        pitch = w / 2;
        if (w > 256)
            w = 256;
        src = (u8 *)bank + e[0];
        for (y = 0; y < LINE_H; y++)
            for (x = 0; x < w / 2; x++)
                dst[y * 128 + x] = src[y * pitch + x];
    }
    upload(SLOT_X(k), SLOT_Y(k), 64, LINE_H, stage);
}

static int width(u32 *bank, int lines, int n)
{
    return n >= 0 && n < lines ? (int)(bank[3 + 2 * n] & 0xFFFF) : 0;
}

static void fill_rows(void)
{
    int k;

    for (k = 0; k < ROWS; k++)
        fill_slot(k, titles, title_lines, offset + k);
    shown_offset = offset;
}

static void choose(int n)           /* the comment of song n (0-based) */
{
    static char name[] = "msg/mcmt00.txb";
    int k, got;

    name[8] = (char)('0' + (n + 1) / 10);
    name[9] = (char)('0' + (n + 1) % 10);
    got = fs_load(name, cmt, CMT_MAX);
    cmt_lines = got >= 8 && cmt[0] == 0x30425854 ? (int)cmt[1] : 0;    /* 'TXB0' */
    for (k = 0; k < DESC; k++)
        fill_slot(ROWS + k, cmt, cmt_lines, k);
}

int musicroom_open(void)
{
    int got;

    anm_unload_all();
    if (anm_load_backdrop("music") || anm_load("ascii", 0) || anm_load("music00", MUSIC00))
        return -1;
    anm_set_script(&main_vm, MUSIC00);
    got = fs_load("msg/mtitles.txb", titles, TITLES_MAX);
    title_lines = got >= 8 && titles[0] == 0x30425854 ? (int)titles[1] : 0;
    if (!title_lines)
        printf("musicroom: no titles (%d): run tools/convert.py with --thcrap\n", got);
    make_cluts();
    cursor = selected = offset = 0;
    frames = 0;
    fill_rows();
    choose(0);
    return 0;
}

int musicroom_update(void)          /* ProcessInput, once input is enabled */
{
    if (frames < WAIT) {
        frames++;
        anm_run(&main_vm);
        return 0;
    }
    if (input_pressed & BTN_UP) {
        if (--cursor < 0) {
            cursor = TRACKS - 1;
            offset = TRACKS - ROWS;
        } else if (offset > cursor)
            offset = cursor;
    }
    if (input_pressed & BTN_DOWN) {
        if (++cursor >= TRACKS) {
            cursor = 0;
            offset = 0;
        } else if (offset <= cursor - ROWS)
            offset = cursor - ROWS + 1;
    }
    if (offset != shown_offset)
        fill_rows();
    if (input_pressed & BTN_SELECTMENU) {
        selected = cursor;
        music_play(selected + 1);
        choose(selected);
    }
    anm_run(&main_vm);
    return (input_pressed & BTN_RETURNMENU) != 0;
}

static void line(int k, int x, int y, int w, int clut_row, u32 bgr)
{
    u32 *p;

    if (w <= 0)
        return;
    p = prim(5);
    p[0] = 0xE1000000 | TEXT_PAGE(k) | 1 << 10;
    p[1] = 0x66000000 | bgr;                                /* textured rectangle, semi, modulated */
    p[2] = (u32)(y & 0xFFFF) << 16 | (u32)(x & 0xFFFF);
    p[3] = (u32)(CLUT_X / 16 | clut_row << 6) << 16 | (u32)(SLOT_Y(k) - 256) << 8;
    p[4] = (u32)LINE_H << 16 | (u32)w;
}

void musicroom_draw(void)           /* MusicRoom_OnDraw */
{
    static char num[] = " 1.", arrow[] = "\177";
    int i, y;

    anm_draw_backdrop(255);
    anm_draw_2d(&main_vm);
    for (i = offset; i < offset + ROWS && i < TRACKS; i++) {
        y = 46 + 10 * (i - offset);                         /* PSX pixels: the PC's 102, 18 apart */
        line(i - offset, 46, y - 2, width(titles, title_lines, i), CLUT_Y,
             i == cursor ? 0x808080 : 0x404040);            /* COLOR_GREY at 0xE0 when not the cursor */
        if (i == cursor)
            hud_print(33, 2 * y, arrow, 0xFFFFFFFF);
        num[0] = (char)(i + 1 >= 10 ? '0' + (i + 1) / 10 : ' ');
        num[1] = (char)('0' + (i + 1) % 10);
        hud_print(48, 2 * y, num, i == cursor ? 0xFFFFFFFF : 0xE0808080);
    }
    for (i = 0; i < DESC; i++)
        line(ROWS + i, 48, 154 + 10 * i, width(cmt, cmt_lines, i), CLUT_Y + 1, 0x808080);
}
