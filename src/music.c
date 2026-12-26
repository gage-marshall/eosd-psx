/*
 * Music: the PC's Supervisor::PlayAudio, StopAudio and FadeOutMusic, for the XA music disc.
 *
 * tools/music.py puts eight tracks in a file, one per XA channel, each with its loop repeated to four
 * minutes or more and a few seconds more after it. To play one: 2x with the XA filter on its file and
 * channel, ReadS from the file's start. To loop: every few frames GetlocP says where the drive is; past
 * the last repeat, Setloc back to the loop's start and ReadS again (a short gap while it seeks, once in
 * four minutes or more). The CD's volume into the SPU makes the fade.
 */
#include <stdio.h>
#include "types.h"
#include "host.h"
#include "cd.h"
#include "music.h"
#include "config.h"

#define SPU_CDVOL_L (*(volatile u16 *)0x1F801DB0)
#define SPU_CDVOL_R (*(volatile u16 *)0x1F801DB2)
#define C_GETSTAT   0x01
#define C_SETLOC    0x02
#define C_PAUSE     0x09
#define C_SETFILTER 0x0D
#define C_SETMODE   0x0E
#define C_GETLOCP   0x11
#define C_READS     0x1B
#define VOLUME      0x7FFF
#define CHECK_EVERY 8               /* frames between GetlocP */

typedef struct { u16 file, channel; u32 jump_from, jump_to; } Track;

static u32 table[2 + 17 * 3];
static Track *tracks;
static int ntracks, file_lba[4], ready;
static int fade_frames, fade_left, check;
int music_track;

static int bcd(int n) { return (n / 10) << 4 | (n % 10); }
static int unbcd(int b) { return (b >> 4) * 10 + (b & 15); }

static int command(int c, u8 *p, int np)
{
    static u8 r[16];
    int nr = 0;

    return cd_command(c, p, np, r, &nr);
}

static int play_from(int lba)
{
    u8 p[3];

    lba += 150;
    p[0] = (u8)bcd(lba / 4500);
    p[1] = (u8)bcd(lba / 75 % 60);
    p[2] = (u8)bcd(lba % 75);
    if (command(C_SETLOC, p, 3) != 3)
        return -1;
    return command(C_READS, 0, 0) == 3 ? 0 : -1;
}

void music_init(void)
{
    static char name[] = "MUSIC0.XA;1";
    int n, k, size;

    ready = 0;
    n = host_load("music.bin", table, sizeof table);
    if (n < 8 || table[0] != 0x3053554D) {     /* 'MUS0' */
        printf("music: no gen/music.bin (%d): silence\n", n);
        return;
    }
    ntracks = (int)table[1];
    if (ntracks > 17)
        ntracks = 17;
    tracks = (Track *)(table + 2);
    if (cd_init()) {                            /* the drive, starting again after the reset */
        printf("music: no disc in the drive: silence\n");
        return;
    }
    for (k = 1; k <= 3; k++) {
        name[5] = (char)('0' + k);
        if (cd_find(name, &file_lba[k], &size)) {
            printf("music: no %s on a disc in the drive: silence\n", name);
            return;
        }
    }
    cd_audio_on();
    ready = 1;
    printf("music: the disc's files at %d, %d, %d\n", file_lba[1], file_lba[2], file_lba[3]);
}

void music_play(int n)
{
    static u8 mode = 0xC8;                      /* 2x, XA ADPCM, XA filter */
    u8 filt[2];
    Track *t;

    if (music_track)
        music_stop();
    music_track = 0;
    fade_left = 0;
    if (!ready || n < 1 || n > ntracks || cfg_music == MUSIC_OFF)
        return;
    t = &tracks[n - 1];
    if (t->file < 1 || t->file > 3)
        return;
    SPU_CDVOL_L = VOLUME;
    SPU_CDVOL_R = VOLUME;
    filt[0] = 1;
    filt[1] = (u8)t->channel;
    if (command(C_SETMODE, &mode, 1) != 3 || command(C_SETFILTER, filt, 2) != 3 ||
        play_from(file_lba[t->file])) {
        printf("music: th06_%d did not start\n", n);
        return;
    }
    music_track = n;
    check = CHECK_EVERY;
}

void music_stop(void)
{
    if (!ready)
        return;
    command(C_PAUSE, 0, 0);
    music_track = 0;
    fade_left = 0;
}

void music_fade(int frames)
{
    if (!music_track || frames <= 0)
        return;
    fade_frames = fade_left = frames;
}

void music_update(void)
{
    static u8 r[16];
    Track *t;
    int nr = 0, lba, v;

    if (!music_track)
        return;
    if (fade_left) {
        fade_left--;
        v = VOLUME * fade_left / fade_frames;
        SPU_CDVOL_L = (u16)v;
        SPU_CDVOL_R = (u16)v;
        if (!fade_left) {
            music_stop();
            return;
        }
    }
    if (--check > 0)
        return;
    check = CHECK_EVERY;
    if (cd_command(C_GETLOCP, 0, 0, r, &nr) != 3 || nr < 8)
        return;
    lba = (unbcd(r[5]) * 60 + unbcd(r[6])) * 75 + unbcd(r[7]) - 150;
    t = &tracks[music_track - 1];
    if (lba >= file_lba[t->file] + 8 * (int)t->jump_from)
        play_from(file_lba[t->file] + 8 * (int)t->jump_to);     /* the loop again */
}
