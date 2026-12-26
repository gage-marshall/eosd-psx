/* Messages from the frame's code: see note.h. */
#include <stdio.h>
#include "note.h"

#define NOTES   16

static char *fmts[NOTES];
static s32 args[NOTES][3];
static int head, tail, dropped;

void note(char *fmt, s32 a, s32 b, s32 c)
{
    int next = (head + 1) % NOTES;

    if (next == tail) {
        dropped++;
        return;
    }
    fmts[head] = fmt;
    args[head][0] = a;
    args[head][1] = b;
    args[head][2] = c;
    head = next;
}

void note_flush(void)
{
    while (tail != head) {
        printf(fmts[tail], (int)args[tail][0], (int)args[tail][1], (int)args[tail][2]);
        tail = (tail + 1) % NOTES;
    }
    if (dropped) {
        printf("note: %d messages dropped\n", dropped);
        dropped = 0;
    }
}
