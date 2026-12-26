/*
 * Dialogue scripts (the decomp's GuiImpl::RunMsg), for their timing and what they do to the game: the
 * player can't shoot or bomb while one runs, the stage's timeline waits on it, and the last one after a
 * stage's boss shows the stage clear and moves on. Draws the PC's dialogue screen (GuiImpl::DrawDialogue):
 * the two portraits, the box, and the lines, which the converter rendered from the English patch
 * (tools/msgtext.py) at 11 px: wider than half scale, so the box is wider and taller than the PC's.
 */
#ifndef MSG_H
#define MSG_H

#include "types.h"

int msg_load(int stage, int chara); /* gen/msg/msgN.msg and .txb, and the portraits: 0, or -1 */
void msg_read(int id);              /* start script id (character * 10 + n) */
void msg_update(void);              /* once a frame */
int msg_active(void);               /* a script is running: IsMsgActive */
int msg_wait(void);                 /* the timeline should wait for it: MsgWait */
void msg_draw(void);                /* the dialogue screen, over the playfield */
#define MSG_FILE_MAX    10240
#define MSG_BANK_MAX    (106 * 1024)    /* the largest, Extra's, is 102.5 KB */
u32 *msg_borrow_file(void);         /* its buffers, for the ending while no stage runs */
u32 *msg_borrow_bank(void);

extern int msg_stage_finished;      /* STAGE_RESULTS: the stage clear shows (1), and its bonus was paid (2) */
extern int msg_stage_end;           /* STAGE_END: move on to the next stage */
extern int msg_lines;               /* text lines shown so far in this script (the placeholder's count) */

#endif
