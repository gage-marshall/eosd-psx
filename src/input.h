/*
 * Controller input as the game's buttons (decided 2026-12-25):
 *   in play:   cross shoots (Z), square bombs (X), R1 or L1 focuses (Shift), start pauses (Esc),
 *              select skips dialogue (Ctrl); key config rebinds these five (input_keys)
 *   in menus:  cross or start confirms (Z, Enter), circle goes back (X); the d-pad moves. Fixed.
 * The game asks for its own buttons everywhere; input_mode says which of the two layouts makes them.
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

#define INPUT_MENU  0
#define INPUT_PLAY  1

extern u16 input_held, input_pressed;
extern u16 input_pad_held, input_pad_pressed;   /* the pad's own PAD_ bits, for test controls */
extern int input_mode;          /* INPUT_MENU or INPUT_PLAY */
extern u32 input_frame;

/* the play layout's five rebindable actions, the PC's key config order: each a set of PAD_ bits */
enum { KEY_SHOOT, KEY_BOMB, KEY_FOCUS, KEY_MENU, KEY_SKIP, KEYS };
#define KEY_BUTTONS (PAD_CROSS | PAD_CIRCLE | PAD_SQUARE | PAD_TRIANGLE | PAD_L1 | PAD_R1 | PAD_L2 | PAD_R2 | \
                     PAD_START | PAD_SELECT)        /* the ones key config takes: not the d-pad */
extern u16 input_keys[KEYS];
void input_keys_default(u16 *keys);

void input_init(void);
int input_poll(void);           /* once a frame: 0, or 1 when a pad script says to stop */

#endif
