/* Dialogue scripts: see msg.h. From the decomp's Gui.cpp (MsgRead, RunMsg, MsgWait, IsMsgActive). */
#include <stdio.h>
#include "msg.h"
#include "input.h"
#include "host.h"

#define MSG_MAX     10240

enum {
    MSG_DELETE, MSG_PORTRAIT_SCRIPT, MSG_PORTRAIT_SPRITE, MSG_TEXT, MSG_WAIT, MSG_ANM_INTERRUPT,
    MSG_ECL_RESUME, MSG_MUSIC, MSG_TEXT_INTRO, MSG_STAGE_RESULTS, MSG_HALT, MSG_STAGE_END,
    MSG_MUSIC_FADE_OUT, MSG_SKIPPABLE
};

static u32 file[MSG_MAX / 4];
static int loaded, current = -1, timer, ignore_wait, paused_frames, skippable;
static u8 *ip;
int msg_stage_finished, msg_stage_end, msg_lines;

int msg_load(int stage)
{
    static char name[] = "msg/msg0.msg";
    int n;

    name[7] = (char)('0' + stage);
    current = -1;
    loaded = 0;
    n = host_load(name, file, sizeof file);
    if (n < 8) {
        printf("msg: can't load %s (%d)\n", name, n);
        return -1;
    }
    loaded = 1;
    return 0;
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

void msg_update(void)
{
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
        case MSG_TEXT:
            msg_lines++;
            paused_frames = 0;
            break;
        case MSG_TEXT_INTRO:
            paused_frames = 0;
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
        case MSG_STAGE_END:
            msg_stage_end = 1;
            goto stay;
        case MSG_SKIPPABLE:
            skippable = ARG(0);
            break;
        default:                /* portraits, music: with the HUD and sound */
            break;
        }
        ip += 4 + ip[3];
    }
    timer++;
stay:
    if (timer < 60 && skippable && (input_held & BTN_SKIP))
        timer = 60;
}
