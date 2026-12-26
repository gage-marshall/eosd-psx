/*
 * Messages from the frame's code, printed later from the main loop. The frame runs on the 1 KB
 * scratchpad stack, and the BIOS printf needs more stack than that leaves deep in a script: called
 * there, it ran the stack into the expansion port and crashed. note() keeps the format (a string
 * constant) and up to three numbers; note_flush() prints them, on the main stack.
 */
#ifndef NOTE_H
#define NOTE_H

#include "types.h"

void note(char *fmt, s32 a, s32 b, s32 c);
void note_flush(void);

#endif
