/*
 * Dialogue scripts (the decomp's GuiImpl::RunMsg), for their timing and what they do to the game: the
 * player can't shoot or bomb while one runs, the stage's timeline waits on it, and the last one after a
 * stage's boss shows the stage clear and moves on. Portraits and text are drawn with the HUD (phase 5);
 * until then a waiting line shows as a placeholder.
 */
#ifndef MSG_H
#define MSG_H

#include "types.h"

int msg_load(int stage);            /* gen/msg/msgN.msg: 0, or -1 */
void msg_read(int id);              /* start script id (character * 10 + n) */
void msg_update(void);              /* once a frame */
int msg_active(void);               /* a script is running: IsMsgActive */
int msg_wait(void);                 /* the timeline should wait for it: MsgWait */

extern int msg_stage_finished;      /* STAGE_RESULTS: the stage clear shows (1), and its bonus was paid (2) */
extern int msg_stage_end;           /* STAGE_END: move on to the next stage */
extern int msg_lines;               /* text lines shown so far in this script (the placeholder's count) */

#endif
