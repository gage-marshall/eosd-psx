/*
 * The memory card save: one 8 KB block. Frame 0 is the title frame (Shift-JIS title, the icon's CLUT),
 * frames 1-3 the icon's three frames (Reimu's idle animation, from gen/saveicon.bin, made at build time
 * from the player's copy), then the data. After ice-fairy's psx/menu/save.c, with an animated icon.
 *
 * Writing a block takes about half a second (a frame of the card's flash is ~10 ms): it happens between
 * screens, when the options close and when a game ends.
 */
#include <stdio.h>
#include "types.h"
#include "fs.h"
#include "host.h"
#include "pad.h"
#include "save.h"
#include "config.h"
#include "title.h"
#include "input.h"

#define NAME        "BASLUS-00000EOSD06"
#define MAGIC       0x44534F45          /* 'EOSD' */
#define VERSION     2
#define ICON_FRAMES 3
#define DATA_FRAME  (1 + ICON_FRAMES)

SaveData save;
int save_card = -1;
u32 test_flags;                     /* tools/padscript.py's: 1 all stages cleared, 2 invincible */
static u8 fr[128];
static u8 icon[32 + 128 * ICON_FRAMES];
static int have_icon;
static u8 title[] = { 0x93, 0x8C, 0x95, 0xFB, 0x8D, 0x67, 0x96, 0x82, 0x8B, 0xBD,      /* 東方紅魔郷 */
                      0x81, 0x40, 0x82, 0x6F, 0x82, 0x72, 0x82, 0x77, 0 };           /* 　ＰＳＸ */

static void zero(u8 *p, int n) { while (n--) *p++ = 0; }
static void copy(u8 *d, u8 *s, int n) { while (n--) *d++ = *s++; }

static u32 checksum(void)
{
    u32 *p = (u32 *)&save, s = 0x1234;
    int i;

    for (i = 0; i < (int)(sizeof save / 4) - 1; i++)
        s = (s << 1 | s >> 31) ^ p[i];
    return s;
}

static int name_is(u8 *e)
{
    static char name[] = NAME;
    int i;

    for (i = 0; name[i]; i++)
        if (e[10 + i] != (u8)name[i])
            return 0;
    return e[10 + i] == 0;
}

/* the directory entry (1..15) holding the save, or with want_free the first free one; 0 none, < 0 error */
static int find(int want_free)
{
    int b, r;

    for (b = 1; b < 16; b++) {
        if ((r = mc_read(0, b, fr)) < 0)
            return r == -1 ? -1 : -3;
        if (want_free ? (fr[0] & 0xF0) == 0xA0 : fr[0] == 0x51 && name_is(fr))
            return b;
    }
    return 0;
}

static void defaults(void)          /* the PC's, when score.dat and th06.cfg are missing */
{
    static char nanashi[] = "Nanashi ";
    int s, d, k, i;

    zero((u8 *)&save, sizeof save);
    save.magic = MAGIC;
    save.version = VERSION;
    save.lives = DEFAULT_LIVES;
    save.bombs = DEFAULT_BOMBS;
    save.music = MUSIC_WAV;
    save.sound = 1;
    save.difficulty = 1;            /* NORMAL */
    input_keys_default(save.keys);
    for (s = 0; s < SAVE_SHOTS; s++)
        for (d = 0; d < SAVE_DIFFS; d++)
            for (k = 0; k < SAVE_SLOTS; k++) {
                save.scores[s][d][k].score = 1000000 - k * 100000;
                save.scores[s][d][k].stage = 1;
                for (i = 0; nanashi[i]; i++)
                    save.scores[s][d][k].name[i] = nanashi[i];
            }
}

static void apply(void)
{
    int i;

    cfg_lives = save.lives < 5 ? save.lives : DEFAULT_LIVES;
    cfg_bombs = save.bombs < 4 ? save.bombs : DEFAULT_BOMBS;
    cfg_music = save.music ? MUSIC_WAV : MUSIC_OFF;
    cfg_sound = save.sound != 0;
    for (i = 0; i < KEYS; i++)
        input_keys[i] = save.keys[i] & KEY_BUTTONS ? save.keys[i] & KEY_BUTTONS : input_keys[i];
    title_restore(save.difficulty, save.character, save.shot);
}

static int load(void)
{
    int b = find(0), i, n;

    if (b <= 0)
        return b == 0 ? -2 : b;
    for (i = 0; i * 128 < (int)sizeof save; i++) {
        if (mc_read(0, b * 64 + DATA_FRAME + i, fr) < 0)
            return -3;
        n = (int)sizeof save - i * 128 > 128 ? 128 : (int)sizeof save - i * 128;
        copy((u8 *)&save + i * 128, fr, n);
    }
    return save.magic == MAGIC && save.version == VERSION && save.sum == checksum() ? 0 : -3;
}

void save_init(void)
{
    have_icon = fs_load("saveicon.bin", icon, sizeof icon) == (int)sizeof icon;
    save_card = load();
    if (save_card) {
        printf("save: %s: the defaults\n", save_card == -1 ? "no card in slot 1" :
               save_card == -2 ? "no save on the card" : "the save is damaged");
        defaults();
    } else
        printf("save: loaded from the card\n");
    if (host_load("test/flags.bin", &test_flags, 4) == 4 && (test_flags & 1)) {    /* tools/padscript.py */
        int sh, d;

        for (sh = 0; sh < SAVE_SHOTS; sh++)
            for (d = 0; d < SAVE_DIFFS; d++)
                save.cleared[sh][d] = save.cleared_nc[sh][d] = 6;
    }
    apply();
}

int save_write(void)
{
    int b, i, n, chk;

    save.magic = MAGIC;
    save.version = VERSION;
    save.lives = (u8)cfg_lives;
    save.bombs = (u8)cfg_bombs;
    save.music = (u8)cfg_music;
    save.sound = (u8)cfg_sound;
    for (i = 0; i < KEYS; i++)
        save.keys[i] = input_keys[i];
    title_remember(&i, &n, &chk);
    save.difficulty = (u8)i;
    save.character = (u8)n;
    save.shot = (u8)chk;
    save.sum = checksum();
    b = find(0);
    if (b == 0)
        b = find(1);
    if (b <= 0)
        return save_card = b == 0 ? -2 : b;
    zero(fr, 128);                                  /* the title frame */
    fr[0] = 'S';
    fr[1] = 'C';
    fr[2] = (u8)(have_icon ? 0x10 + ICON_FRAMES : 0x11);
    fr[3] = 1;                                      /* blocks */
    for (i = 0; title[i]; i++)
        fr[4 + i] = title[i];
    if (have_icon)
        copy(fr + 0x60, icon, 32);
    if (mc_write(0, b * 64, fr) < 0)
        return save_card = -3;
    for (i = 0; i < ICON_FRAMES; i++) {
        zero(fr, 128);
        if (have_icon)
            copy(fr, icon + 32 + 128 * i, 128);
        if (mc_write(0, b * 64 + 1 + i, fr) < 0)
            return save_card = -3;
    }
    for (i = 0; i * 128 < (int)sizeof save; i++) {
        zero(fr, 128);
        n = (int)sizeof save - i * 128 > 128 ? 128 : (int)sizeof save - i * 128;
        copy(fr, (u8 *)&save + i * 128, n);
        if (mc_write(0, b * 64 + DATA_FRAME + i, fr) < 0)
            return save_card = -3;
    }
    zero(fr, 128);                                  /* the directory entry last: the file appears whole */
    fr[0] = 0x51;                                   /* in use, first (and only) block */
    fr[5] = 0x20;                                   /* 0x2000 bytes */
    fr[8] = fr[9] = 0xFF;                           /* no next block */
    for (i = 0; NAME[i] && i < 20; i++)
        fr[10 + i] = (u8)NAME[i];
    for (chk = 0, i = 0; i < 127; i++)
        chk ^= fr[i];
    fr[127] = (u8)chk;
    return save_card = mc_write(0, b, fr) < 0 ? -3 : 0;
}
