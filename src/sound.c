/* Sound effects: see sound.h. */
#include <stdio.h>
#include "types.h"
#include "spu.h"
#include "host.h"
#include "sound.h"
#include "config.h"

#define QUEUE       3                   /* SFX_QUEUE_LENGTH */
#define VOICES      23                  /* 0-22 for the sounds; 23 for the chime */
#define CHIME_VOICE 23
#define CHIME_ADDR  0x1000              /* SPU RAM, above the capture buffers */
#define BANK_ADDR   0x2C00              /* above the chime */
#define FILES       26
#define PITCH       0x800               /* 22050 Hz */

extern unsigned long chime_adpcm[];
extern unsigned long chime_bytes;

/* g_SoundEffects, BUILT_SINCE(100): the recording, and the volume (DirectSound's hundredths of a
   decibel, as 0x3FFF * 10^(cb / 2000)) */
static struct { u8 file; u16 vol; } table[32] = {
    { 0, 0x0B61},     /*  0 SOUND_SHOOT                plst00    -1500 */
    { 0, 0x0666},     /*  1 SOUND_SHOOT_2              plst00    -2000 */
    { 1, 0x1013},     /*  2 SOUND_ENEMY_DIE            enep00    -1200 */
    { 1, 0x0CC5},     /*  3 SOUND_ENEMY_DIE_2          enep00    -1400 */
    { 2, 0x143D},     /*  4 SOUND_PICHUN               pldead00  -1000 */
    { 3, 0x23FD},     /*  5 SOUND_CHARGE               power0     -500 */
    { 4, 0x23FD},     /*  6 SOUND_CHARGE_2             power1     -500 */
    { 5, 0x090A},     /*  7 SOUND_BULLET               tan00     -1700 */
    { 6, 0x090A},     /*  8 SOUND_BULLET_2             tan01     -1700 */
    { 7, 0x090A},     /*  9 SOUND_BULLET_3             tan02     -1700 */
    { 8, 0x143D},     /* 10 SOUND_MENU_SELECT          ok00      -1000 */
    { 9, 0x143D},     /* 11 SOUND_MENU_CANCEL          cancel00  -1000 */
    {10, 0x072E},     /* 12 SOUND_MOVE_CURSOR          select00  -1900 */
    {11, 0x1013},     /* 13 SOUND_FANTASY_SEAL_START   gun00     -1200 */
    {12, 0x16B5},     /* 14 SOUND_SPELLCARD            cat00      -900 */
    { 5, 0x0B61},     /* 15 SOUND_FANTASY_SEAL_ATTACK  tan00     -1500 */
    {13, 0x16B5},     /* 16 SOUND_LASER                lazer00    -900 */
    {14, 0x16B5},     /* 17 SOUND_LASER_2              lazer01    -900 */
    {15, 0x2013},     /* 18 SOUND_BOSS_DIE             enep01     -600 */
    {16, 0x2861},     /* 19 SOUND_MASTER_SPARK         nep00      -400 */
    {17, 0x1209},     /* 20 SOUND_ENEMY_HIT            damage00  -1100 */
    {18, 0x16B5},     /* 21 SOUND_ITEM_COLLECT         item00     -900 */
    { 5, 0x080E},     /* 22 SOUND_BULLET_4             tan00     -1800 */
    { 6, 0x080E},     /* 23 SOUND_BULLET_5             tan01     -1800 */
    { 7, 0x080E},     /* 24 SOUND_BULLET_6             tan02     -1800 */
    {19, 0x2D4E},     /* 25 SOUND_SPARKLE              kira00     -300 */
    {20, 0x2013},     /* 26 SOUND_SPARKLE_2            kira01     -600 */
    {21, 0x197A},     /* 27 SOUND_SPARKLE_3            kira02     -800 */
    {22, 0x3909},     /* 28 SOUND_EXTEND               extend     -100 */
    {23, 0x23FD},     /* 29 SOUND_TIMER_WARNING        timeout    -500 */
    {24, 0x143D},     /* 30 SOUND_GRAZE                graze     -1000 */
    {25, 0x143D},     /* 31 SOUND_POWERUP              powerup   -1000 */
};

static u32 addr[FILES];                 /* each recording's place in SPU RAM; 0 if not loaded */
static int queue[QUEUE], queued;
static s8 voice_of[32];                 /* the voice each sound last started on */
static s8 owner[VOICES];                /* the sound each voice last started */
static int next_voice, ready;

int sound_init(void)
{
    static u32 buf[4096];               /* the bank goes over in 16 KB pieces */
    u32 *head = buf, at;
    int fd, n, i;

    spu_init();
    spu_upload(CHIME_ADDR, (u32 *)chime_adpcm, (u32)chime_bytes);
    for (i = 0; i < 32; i++)
        voice_of[i] = -1;
    for (i = 0; i < VOICES; i++)
        owner[i] = -1;
    queued = 0;
    ready = 1;
    fd = host_open("sfx.bin", HOST_READ);
    if (fd < 0) {
        printf("sound: no sfx.bin; silent\n");
        return -1;
    }
    if (host_read(fd, buf, 256) != 256 || head[0] != 0x30584653 || head[1] != FILES) {   /* 'SFX0' */
        printf("sound: sfx.bin is not a bank of %d\n", FILES);
        host_close(fd);
        return -1;
    }
    for (i = 0; i < FILES; i++)
        addr[i] = BANK_ADDR + head[2 + i * 2];
    at = BANK_ADDR;
    while ((n = host_read(fd, buf, sizeof buf)) > 0) {
        n = (n + 63) & ~63;
        if (at + n > 0x80000) {
            printf("sound: the bank is too big for SPU RAM\n");
            break;
        }
        spu_upload(at, buf, n);
        at += n;
    }
    host_close(fd);
    printf("sound: %d bytes in SPU RAM\n", (int)(at - BANK_ADDR));
    return 0;
}

void sound_play(int id)
{
    int i;

    if (id < 0 || id >= 32 || !cfg_sound)
        return;
    for (i = 0; i < queued; i++)
        if (queue[i] == id)
            return;
    if (queued < QUEUE)
        queue[queued++] = id;
}

void sound_flush(void)
{
    int i, id, v;

    for (i = 0; i < queued; i++) {
        id = queue[i];
        if (!addr[table[id].file])
            continue;
        v = voice_of[id];
        if (v < 0 || owner[v] != id) {  /* its own voice still, or the oldest started */
            v = next_voice;
            next_voice = (next_voice + 1) % VOICES;
            voice_of[id] = v;
            owner[v] = id;
        }
        spu_play_voice(v, addr[table[id].file], PITCH, table[id].vol, 0);
    }
    queued = 0;
}

void sound_chime(void)
{
    if (ready)
        spu_play_voice(CHIME_VOICE, CHIME_ADDR, PITCH, 0x3000, 0);
}
