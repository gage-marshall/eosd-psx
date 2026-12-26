/*
 * The endings and the staff roll: the decomp's Ending (Ending.cpp). Its scripts come from
 * tools/ending.py: the PC's '@' commands, with each line of text a '@T n' into a bank of lines in
 * English, rendered at build time. A line shows for a while (setdelay's long or, Shot held, short
 * delay); 'r' waits, then clears the page, 'w' just waits; 'b' changes the picture, 'v' and 'V' scroll
 * the staff roll's tall one; 'a' starts a staff roll sprite (staff01-03.anm); '0'-'3' fade to and from
 * black and white; 'F' goes on to another script; 'z' ends it.
 *
 * Text lines are 4bpp slots at (384, 256 + 16k), as the dialogue's (idle now); their CLUTs, one a slot
 * for its colour, at (448, 256 + k). The script and its bank borrow the dialogue's buffers.
 */
#include "types.h"
#include "fs.h"
#include "anm.h"
#include "input.h"
#include "music.h"
#include "msg.h"
#include "game.h"
#include "gm.h"
#include "save.h"
#include "ending.h"

#define STAFF       0x600           /* ANM_OFFSET_STAFF01: the staff roll's scripts and sprites */
#define NVMS        8               /* the staff roll uses 0-3 */
#define NSLOTS      8
#define SLOT_X      384
#define SLOT_Y      256
#define CLUT_X      448
#define LINE_H      14
#define TEXT_PAGE   ((SLOT_X / 64) | (SLOT_Y / 256) << 4)
#define LINE_X      36              /* the PC's 72 */
#define LINE_Y0     176
#define LINE_PITCH  12
#define SHADOW      0xC0D0D0        /* COLOR_END_TEXT_SHADOW */

enum { FADE_NONE, FADE_IN_BLACK, FADE_OUT_BLACK, FADE_IN_WHITE, FADE_OUT_WHITE };

static char *ip, *script;
static u32 *bank;
static int bank_lines;
static AnmVm vms[NVMS];
static u8 vm_on[NVMS];
static struct { int line, timer; } slots[NSLOTS];
static u16 cluts[NSLOTS][16];
static int text_line, cluts_dirty;
static u32 text_rgb;
static int long_delay, short_delay, pause_timer, min_pause, clear_timer, min_clear;
static s32 bg_pos, bg_speed;        /* the picture's top, PC pixels, 16.16 */
static int fade_type, fade_timer, fade_dur, fade_alpha, fade_white;
static int seen, done;

static void path(char *out, char *name, char *ext)
{
    char *s = "msg/";

    while (*s)
        *out++ = *s++;
    while (*name)
        *out++ = *name++;
    while (*ext)
        *out++ = *ext++;
    *out = 0;
}

static int load(char *name)
{
    char file[32];
    int n;

    path(file, name, ".es");
    n = fs_load(file, script, MSG_FILE_MAX - 1);
    if (n < 2) {
        printf("ending: can't load %s (%d)\n", file, n);
        return -1;
    }
    script[n] = 0;
    path(file, name, ".txb");
    n = fs_load(file, bank, MSG_BANK_MAX);
    bank_lines = n >= 8 && bank[0] == 0x30425854 ? (int)bank[1] : 0;       /* 'TXB0' */
    ip = script;
    long_delay = 8;
    pause_timer = 0;
    return 0;
}

static int read_int(void)
{
    int v = 0, neg = 0;

    while (*ip == ' ')
        ip++;
    if (*ip == '-') {
        neg = 1;
        ip++;
    }
    while (*ip >= '0' && *ip <= '9')
        v = v * 10 + (*ip++ - '0');
    return neg ? -v : v;
}

static void read_name(char *out)
{
    int n = 0;

    while (*ip == ' ')
        ip++;
    while (*ip && *ip != ' ' && *ip != '\n' && n < 15)
        out[n++] = *ip++;
    out[n] = 0;
}

static void skip_line(void)
{
    while (*ip && *ip != '\n')
        ip++;
    while (*ip == '\n')
        ip++;
}

static u16 c15(u32 rgb)
{
    return (u16)((rgb >> 19 & 31) | (rgb >> 11 & 31) << 5 | (rgb >> 3 & 31) << 10);
}

/* a text CLUT (see tools/msgtext.py): nothing, text, text at 50%, shadow, shadow at 50%, text at 50%
   over shadow */
static void make_clut(int k, u32 rgb)
{
    u16 c = c15(rgb), sh = c15(SHADOW);

    if (!c)
        c = 0x0421;
    cluts[k][0] = 0;
    cluts[k][1] = c;
    cluts[k][2] = c | 0x8000;
    cluts[k][3] = sh;
    cluts[k][4] = sh | 0x8000;
    cluts[k][5] = c15((rgb >> 1 & 0x7F7F7F) + (SHADOW >> 1 & 0x7F7F7F));
    cluts_dirty = 1;
}

static void set_slot(int k, int n)
{
    u32 *stage = anm_staging(k), *e;
    u8 *dst = (u8 *)stage, *src;
    int w, x, y;

    for (y = 0; y < 64 * LINE_H / 2; y++)
        stage[y] = 0;
    slots[k].line = -1;
    slots[k].timer = 0;
    if (n >= 0 && n < bank_lines) {
        e = bank + 2 + n * 2;
        w = (int)(e[1] & 0xFFFF);
        src = (u8 *)bank + e[0];
        for (y = 0; y < LINE_H; y++)
            for (x = 0; x < w / 2 && x < 128; x++)
                dst[y * 128 + x] = src[y * (w / 2) + x];
        slots[k].line = n;
        make_clut(k, text_rgb);
    }
    upload_later(SLOT_X, SLOT_Y + 16 * k, 64, LINE_H, stage);
}

static void clear_page(void)
{
    int k;

    for (k = 0; k < NVMS; k++)
        vm_on[k] = 0;
    for (k = 0; k < NSLOTS; k++)
        slots[k].line = -1;
    text_line = 0;
}

static int hurry(void)      /* WAS_PRESSED(SELECTMENU), or the skip held once the ending was seen */
{
    return (input_pressed & BTN_SELECTMENU) || (seen && (input_held & BTN_SKIP));
}

/* Ending::ParseEndFile: 0, or -1 at the end */
static int parse(void)
{
    char name[16];
    int op, k, a, b;

    if (clear_timer > 0) {
        clear_timer--;
        if (min_clear)
            min_clear--;
        else if (hurry())
            clear_timer = 0;
        if (clear_timer > 0)
            goto out;
        clear_page();
    }
    if (pause_timer > 0) {
        pause_timer--;
        if (min_pause)
            min_pause--;
        else if (hurry())
            pause_timer = 0;
        goto out;
    }
    for (;;) {
        if (!*ip)
            return -1;
        if (*ip != '@') {
            skip_line();
            continue;
        }
        op = ip[1];
        ip += 2;
        switch (op) {
        case 'b':
            read_name(name);
            anm_load_backdrop(name);
            break;
        case 'a':
            k = read_int();
            a = read_int();
            b = read_int();
            if (k >= 0 && k < NVMS) {
                anm_set_script(&vms[k], STAFF + a);
                anm_set_sprite(&vms[k], STAFF + b);
                vm_on[k] = 1;
            }
            break;
        case 'V':
            a = read_int();
            b = read_int();
            bg_speed = b > 0 ? FX(a) / b : 0;
            break;
        case 'v':
            bg_pos = FX(read_int());
            break;
        case 'F':
            read_name(name);
            if (load(name))
                return -1;
            for (k = 0; k < SAVE_SHOTS * 4; k++)        /* any shot's ending seen, on any difficulty */
                if (save.cleared_nc[k / 4][k % 4] >= 6 || save.cleared[k / 4][k % 4] >= 6)
                    seen = 1;
            /* fall through: the PC's exec, then staffroll() */
        case 'R':
            clear_page();
            break;
        case 'm':
            music_play(read_int());
            break;
        case 'M':
            music_fade(read_int() * 60);
            break;
        case 's':
            long_delay = read_int();
            short_delay = read_int();
            break;
        case 'c':
            text_rgb = (u32)read_int() & 0xFFFFFF;
            break;
        case 'r':
            clear_timer = read_int();
            min_clear = read_int();
            skip_line();
            goto out;
        case 'w':
            pause_timer = read_int();
            min_pause = read_int();
            skip_line();
            goto out;
        case '0': case '1': case '2': case '3':
            fade_type = op == '0' ? FADE_IN_BLACK : op == '1' ? FADE_OUT_BLACK : op == '2' ? FADE_IN_WHITE
                                                                            : FADE_OUT_WHITE;
            fade_timer = 0;
            fade_dur = read_int();
            break;
        case 'z':
            return -1;
        case 'T':
            a = read_int();
            if (text_line < NSLOTS)
                set_slot(text_line, a);
            text_line++;
            pause_timer = min_pause = (input_held & BTN_SELECTMENU) ? short_delay : long_delay;
            skip_line();
            goto out;
        }
        skip_line();
    }
out:
    bg_pos -= bg_speed;
    if (bg_pos <= 0) {
        bg_pos = 0;
        bg_speed = 0;
    }
    return 0;
}

/* Ending::FadingEffect's colour: fade_alpha 0-255, of white or black */
static void fade_step(void)
{
    int up = fade_type == FADE_OUT_BLACK || fade_type == FADE_OUT_WHITE;

    fade_white = fade_type == FADE_IN_WHITE || fade_type == FADE_OUT_WHITE;
    if (fade_type == FADE_NONE) {
        fade_alpha = 0;
        return;
    }
    if (fade_timer >= fade_dur) {
        fade_alpha = up ? 255 : 0;
        if (!up)
            fade_type = FADE_NONE;
        return;
    }
    fade_alpha = up ? 255 * fade_timer / fade_dur : 255 - 255 * fade_timer / fade_dur;
    fade_timer++;
}

void ending_start(void)
{
    int sh = game_shot();
    static char *names[4] = {"end00", "end01", "end10", "end11"};

    script = (char *)msg_borrow_file();
    bank = msg_borrow_bank();
    anm_unload_all();
    if (anm_load("staff01", STAFF) || anm_load("staff02", 0x607) || anm_load("staff03", 0x60E))
        printf("ending: no staff roll sheets\n");
    seen = game_seen_ending;
    done = 0;
    clear_page();
    text_rgb = 0xFFFFFF;
    bg_pos = bg_speed = 0;
    fade_type = FADE_NONE;
    fade_alpha = 0;
    clear_timer = pause_timer = 0;
    anm_backdrop_view(0);
    input_mode = INPUT_PLAY;                       /* the game's keys: Shot hurries a line, Skip skips */
    if (difficulty == EASY || game_continues())     /* the bad endings */
        done = load(sh < 2 ? "end00b" : "end10b");
    else
        done = load(names[sh & 3]);
    if (done)
        done = 1;
}

int ending_update(void)
{
    int k, skipped = 0;

    if (done)
        return 1;
again:
    if (parse()) {
        done = 1;
        return 1;
    }
    for (k = 0; k < NVMS; k++)
        if (vm_on[k])
            anm_run(&vms[k]);
    for (k = 0; k < NSLOTS; k++)
        slots[k].timer++;
    fade_step();
    if (seen && (input_held & BTN_SKIP) && skipped < 4) {
        skipped++;
        goto again;
    }
    anm_backdrop_view((int)(bg_pos >> 17));
    if (cluts_dirty) {
        upload_later(CLUT_X, SLOT_Y, 16, NSLOTS, (u32 *)cluts);
        cluts_dirty = 0;
    }
    return 0;
}

void ending_draw(void)
{
    u32 *p;
    int k;

    anm_draw_backdrop(fade_white ? 255 - fade_alpha : 255);
    for (k = 0; k < NVMS; k++)
        if (vm_on[k] && anm_should_draw(&vms[k]))
            anm_draw_2d(&vms[k]);
    p = prim(1);
    p[0] = 0xE6000000;                      /* the dither's mask bits: neither set nor checked */
    for (k = 0; k < NSLOTS; k++) {          /* text.anm's ending lines: in over 10 frames */
        if (slots[k].line < 0 || slots[k].timer < 5)
            continue;
        p = prim(5);
        p[0] = 0xE1000000 | TEXT_PAGE | 1 << 10;
        p[1] = 0x67000000;                  /* textured rectangle, semi, raw */
        p[2] = (u32)(LINE_Y0 + LINE_PITCH * k) << 16 | LINE_X;
        p[3] = (u32)(CLUT_X / 16 | (SLOT_Y + k) << 6) << 16 | (u32)(16 * k) << 8;
        p[4] = (u32)LINE_H << 16 | (bank[2 + 2 * slots[k].line + 1] & 0xFFFF);
    }
    if (fade_alpha > 0)                     /* white: added over the dimmed picture; black: taken away */
        rect(0, 0, 320, 240, RGB(fade_alpha, fade_alpha, fade_alpha), fade_white ? BLEND_ADD : BLEND_SUB);
    anm_page = 0xFFFFFFFF;                  /* the next sprite sets its own page */
}
