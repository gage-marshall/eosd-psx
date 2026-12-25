/*
 * Controller input as the game's buttons. Cross shoots (Z), circle bombs (X), square focuses (Shift),
 * start is Enter, triangle is Esc.
 *
 * For tests, the host can script the pad: gen/test/pad.bin, pairs of u16 (frame, PAD_* bits held from
 * that frame on). Bits 0xFFFF end the program at that frame, so a screenshot shows it.
 */
#ifndef INPUT_H
#define INPUT_H

#include "types.h"

#define BTN_SHOOT   0x0001
#define BTN_BOMB    0x0002
#define BTN_FOCUS   0x0004
#define BTN_MENU    0x0008      /* Esc */
#define BTN_UP      0x0010
#define BTN_DOWN    0x0020
#define BTN_LEFT    0x0040
#define BTN_RIGHT   0x0080
#define BTN_SKIP    0x0100      /* Ctrl */
#define BTN_ENTER   0x1000

#define BTN_SELECTMENU  (BTN_ENTER | BTN_SHOOT)
#define BTN_RETURNMENU  (BTN_MENU | BTN_BOMB)
#define BTN_ANYMENU     0       /* Q and S: no PSX buttons */

extern u16 input_held, input_pressed;
extern u32 input_frame;

void input_init(void);
int input_poll(void);           /* once a frame: 0, or 1 when a pad script says to stop */

#endif
