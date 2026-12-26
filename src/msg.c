/* Dialogue scripts: see msg.h. From the decomp's Gui.cpp (MsgRead, RunMsg, MsgWait, IsMsgActive). */
#include <stdio.h>
#include "fs.h"
#include "msg.h"
#include "input.h"
#include "host.h"
#include "anm.h"
#include "note.h"
#include "banner.h"
#include "music.h"
#include "stage.h"

#define MSG_MAX     MSG_FILE_MAX
#define BANK_MAX    MSG_BANK_MAX            /* the largest, Extra's, is 105 KB */

/* the lines' VRAM: four slots of 256 4bpp texels x 16 at (384, 256): dialogue lines 0 and 1, intro
   lines 0 and 1; the two text colours' CLUTs at (448, 256) */
#define SLOT_X      384
#define SLOT_Y      256
#define CLUT_X      448
#define LINE_H      14
#define TEXT_PAGE   ((SLOT_X / 64) | (SLOT_Y / 256) << 4)          /* 4bpp, blend B/2 + F/2 */

/* the layout at 11 px, on the PSX screen (the field's top left is (16, 8)) */
#define BOX_X0      22
#define BOX_X1      202
#define BOX_Y       190
#define BOX_H       28                      /* the PC's 48 (24 here) grows over a second */
#define LINE_X      26
#define LINE_Y0     192
#define LINE_PITCH  13
#define INTRO_RIGHT 184                     /* the boss's title and name, right-aligned */
#define INTRO_Y0    158

#define FACE_PLAYER 0x4A0                   /* ANM_OFFSET_FACE_CHARA_A: scripts and sprites */
#define FACE_STAGE  0x4A8                   /* ANM_OFFSET_FACE_STAGE_A: sprites */

enum {
    MSG_DELETE, MSG_PORTRAIT_SCRIPT, MSG_PORTRAIT_SPRITE, MSG_TEXT, MSG_WAIT, MSG_ANM_INTERRUPT,
    MSG_ECL_RESUME, MSG_MUSIC, MSG_TEXT_INTRO, MSG_STAGE_RESULTS, MSG_HALT, MSG_STAGE_END,
    MSG_MUSIC_FADE_OUT, MSG_SKIPPABLE
};

static u32 file[MSG_MAX / 4];
static u32 bank[BANK_MAX / 4];
static int bank_lines;
static AnmVm portraits[2];
static u8 portrait_on[2];
static struct { int line, who, timer; } slots[4];       /* line -1: empty */

/* COLOR_GUI_1 (the player's lines) and COLOR_GUI_2 (the other's), each as a text CLUT: nothing, text,
   text at 50%, shadow, shadow at 50%, text at 50% over shadow (see tools/msgtext.py) */
static u16 cluts[2][16];

static u16 c15(int r, int g, int b)
{
    return (u16)((r >> 3) | (g >> 3) << 5 | (b >> 3) << 10);
}

static void make_cluts(void)
{
    static int rgb[2][3] = {{0xE8, 0xF0, 0xFF}, {0xFF, 0xE8, 0xF0}};
    int k;
    u16 c;

    for (k = 0; k < 2; k++) {
        c = c15(rgb[k][0], rgb[k][1], rgb[k][2]);
        cluts[k][0] = 0;
        cluts[k][1] = c;
        cluts[k][2] = c | 0x8000;
        cluts[k][3] = 0x0421;                               /* black, but not the transparent 0 */
        cluts[k][4] = 0x8000;                               /* black at 50% */
        cluts[k][5] = c15(rgb[k][0] / 2, rgb[k][1] / 2, rgb[k][2] / 2);
    }
    upload(CLUT_X, SLOT_Y, 16, 2, (u32 *)cluts);
}

/* put bank line n in slot k (n -1: blank) */
static void set_slot(int k, int n, int who)
{
    u32 *stage = anm_staging(k & 3);                       /* 256 texels = 64 halfwords a row; a slot each,
                                                              uploaded at the frame's end */
    u8 *dst = (u8 *)stage, *src;
    u32 *e;
    int w, y, x;

    for (y = 0; y < 64 * LINE_H / 2; y++)
        stage[y] = 0;
    slots[k].line = -1;
    if (n >= 0 && n < bank_lines) {
        e = bank + 2 + n * 2;
        w = (int)(e[1] & 0xFFFF);
        src = (u8 *)bank + e[0];
        if (w > 256)
            w = 256;
        for (y = 0; y < LINE_H; y++)
            for (x = 0; x < w / 2; x++)
                dst[y * 128 + x] = src[y * (int)((e[1] & 0xFFFF) / 2) + x];
        slots[k].line = n;
    }
    slots[k].who = who & 1;
    slots[k].timer = 0;
    upload_later(SLOT_X, SLOT_Y + 16 * k, 64, LINE_H, stage);
}

static int line_width(int n)
{
    return (int)(bank[2 + n * 2 + 1] & 0xFFFF);
}

static int loaded, current = -1, timer, ignore_wait, paused_frames, skippable;
static u8 *ip;
int msg_stage_finished, msg_stage_end, msg_lines;

/* Gui's LoadMsg and the faces it loads (Gui.cpp): the player's three sheets, then the stage's */
static char *stage_faces[8][3] = {
    {0}, {"face03a", "face03b", 0}, {"face05a", 0, 0}, {"face06a", "face06b", 0}, {"face08a", "face08b", 0},
    {"face09a", "face09b", 0}, {"face09b", "face10a", "face10b"}, {"face08a", "face12a", "face12b"}
};
static int stage_face_ids[3] = {FACE_STAGE, FACE_STAGE + 2, FACE_STAGE + 3};

int msg_load(int stage, int chara)
{
    static char name[] = "msg/msg0.msg", tname[] = "msg/msg0.txb";
    static char face[] = "face00a";
    int n, k;

    name[7] = tname[7] = (char)('0' + stage);
    current = -1;
    loaded = 0;
    n = fs_load(name, file, sizeof file);
    if (n < 8) {
        printf("msg: can't load %s (%d)\n", name, n);
        return -1;
    }
    n = fs_load(tname, bank, sizeof bank);
    bank_lines = n >= 8 && bank[0] == 0x30425854 ? (int)bank[1] : 0;     /* 'TXB0' */
    if (!bank_lines)
        printf("msg: no text in %s (%d)\n", tname, n);
    for (k = 0; k < 3; k++) {
        face[5] = (char)('0' + chara);
        face[6] = (char)('a' + k);
        if (anm_load(face, FACE_PLAYER + 2 * k))
            printf("msg: no %s\n", face);
        if (stage_faces[stage][k] && anm_load(stage_faces[stage][k], stage_face_ids[k]))
            printf("msg: no %s\n", stage_faces[stage][k]);
    }
    make_cluts();
    loaded = 1;
    return 0;
}

u32 *msg_borrow_file(void)
{
    loaded = 0;
    current = -1;
    return file;
}

u32 *msg_borrow_bank(void)
{
    loaded = 0;
    current = -1;
    return bank;
}

void msg_read(int id)
{
    if (!loaded || id >= (int)file[0])
        return;
    current = id;
    ip = (u8 *)file + file[1 + id];
    timer = ignore_wait = paused_frames = 0;
    skippable = 1;
    msg_lines = 0;
    note("msg: script %d at frame %d\n", id, (s32)input_frame, 0);
    portrait_on[0] = portrait_on[1] = 0;
    slots[0].line = slots[1].line = slots[2].line = slots[3].line = -1;
}

int msg_active(void)
{
    return current >= 0;
}

int msg_wait(void)
{
    return ignore_wait > 0 ? 0 : current >= 0;
}

#define TIME()  (*(u16 *)ip)
#define OP()    (ip[2])
#define ARG(n)  (((s32 *)(ip + 4))[n])
#define SARG(n) (((s16 *)(ip + 4))[n])

void msg_update(void)
{
    int k;

    if (current < 0)
        return;
    if (ignore_wait > 0)
        ignore_wait--;
    if (skippable && (input_held & BTN_SKIP))
        timer = TIME();
    while (timer >= TIME()) {
        switch (OP()) {
        case MSG_DELETE:
            current = -1;
            return;
        case MSG_PORTRAIT_SCRIPT:
            if ((u16)SARG(0) < 2) {
                anm_set_script(&portraits[SARG(0)], SARG(1) + (SARG(0) == 0 ? FACE_PLAYER : FACE_PLAYER + 2));
                portrait_on[SARG(0)] = 1;
            }
            break;
        case MSG_PORTRAIT_SPRITE:
            if ((u16)SARG(0) < 2)
                anm_set_sprite(&portraits[SARG(0)], SARG(1) + (SARG(0) == 0 ? FACE_PLAYER : FACE_STAGE));
            break;
        case MSG_TEXT:              /* line SARG(1), in colour SARG(0); line 0 clears line 1 */
            if (SARG(1) == 0 && slots[1].line >= 0)
                set_slot(1, -1, 0);
            if ((u16)SARG(1) < 2)
                set_slot(SARG(1), ARG(1), SARG(0));
            msg_lines++;
            paused_frames = 0;
            break;
        case MSG_TEXT_INTRO:
            if ((u16)SARG(1) < 2)
                set_slot(2 + SARG(1), ARG(1), SARG(0));
            paused_frames = 0;
            break;
        case MSG_ANM_INTERRUPT:
            if ((u16)SARG(0) < 2)
                portraits[SARG(0)].interrupt = ip[6];
            break;
        case MSG_WAIT:          /* until its time runs out, or the shot button after 8 frames */
            if (!skippable || !(input_held & BTN_SKIP)) {
                if (!(input_pressed & BTN_SHOOT) || paused_frames < 8) {
                    if (paused_frames >= ARG(0))
                        break;
                    paused_frames++;
                    goto stay;
                }
            }
            break;
        case MSG_ECL_RESUME:
            ignore_wait++;
            break;
        case MSG_STAGE_RESULTS:
            msg_stage_finished = 1;
            break;
        case MSG_HALT:
            goto stay;
        case MSG_MUSIC_FADE_OUT:  /* FadeOutMusic(4 seconds) */
            music_fade(240);
            break;
        case MSG_STAGE_END:
            msg_stage_end = 1;
            goto stay;
        case MSG_SKIPPABLE:
            skippable = ARG(0);
            break;
        case MSG_MUSIC:         /* the boss's song, and its title */
            music_play(stage_song(ARG(0)));
            banner_song(ARG(0));
            break;
        default:
            break;
        }
        ip += 4 + ip[3];
    }
    timer++;
stay:
    if (portrait_on[0])
        anm_run(&portraits[0]);
    if (portrait_on[1])
        anm_run(&portraits[1]);
    for (k = 0; k < 4; k++)
        if (slots[k].line >= 0 && ++slots[k].timer >= 420 && k >= 2)
            slots[k].line = -1;             /* the intro lines' script deletes them at 420 */
    if (timer < 60 && skippable && (input_held & BTN_SKIP))
        timer = 60;
}

/* a slot's line at (x, y), at its 50%-capable CLUT, if its fade has it showing (alpha 128 and up) */
static void draw_slot(int k, int x, int y)
{
    u32 *p;
    int w = line_width(slots[k].line);

    p = prim(5);
    p[0] = 0xE1000000 | TEXT_PAGE | 1 << 10;
    p[1] = 0x67000000;                                          /* textured rectangle, semi, raw */
    p[2] = (u32)(y & 0xFFFF) << 16 | (u32)(x & 0xFFFF);
    p[3] = (u32)(CLUT_X / 16 | (SLOT_Y + slots[k].who) << 6) << 16 | (u32)(16 * k) << 8;
    p[4] = (u32)LINE_H << 16 | (u32)w;
}

void msg_draw(void)
{
    int h, k, t;
    u32 *p;

    if (current < 0)
        return;
    p = prim(1);
    p[0] = 0xE6000000;                      /* the dither's mask bits: neither set nor checked */
    if (portrait_on[0])
        anm_draw_2d(&portraits[0]);
    if (portrait_on[1])
        anm_draw_2d(&portraits[1]);
    p = prim(1);
    p[0] = 0xE6000000;
    h = timer < 60 ? timer * BOX_H / 60 : BOX_H;        /* black, 0xD0 at the top to 0x90: about 75%, 50% */
    if (h > 0) {
        rect(BOX_X0, BOX_Y, BOX_X1 - BOX_X0, h, RGB(0, 0, 0), BLEND_HALF);
        rect(BOX_X0, BOX_Y, BOX_X1 - BOX_X0, h / 2, RGB(0, 0, 0), BLEND_HALF);
    }
    for (k = 0; k < 2; k++)                 /* script 2 + k of text.anm: fade in over 12 frames */
        if (slots[k].line >= 0 && slots[k].timer >= 6)
            draw_slot(k, LINE_X, LINE_Y0 + k * LINE_PITCH);
    for (k = 2; k < 4; k++) {               /* scripts 4 and 5: in over 60 frames, out from 360 */
        t = slots[k].timer;
        if (slots[k].line >= 0 && t >= 30 && t < 390)
            draw_slot(k, INTRO_RIGHT - line_width(slots[k].line), INTRO_Y0 + (k - 2) * LINE_PITCH);
    }
    anm_page = 0xFFFFFFFF;                  /* the next sprite sets its own page */
}
