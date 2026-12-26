/* The bosses' special moves (exins.c): the decomp's g_EclExInsn. */
#ifndef EXINS_H
#define EXINS_H

#include "types.h"
#include "enemy.h"

#define EXINS_COUNT 17

extern int gm_time_stopped;         /* Sakuya's time stop: bullets, items and timers stand still */
void exins_call(Enemy *e, int k, s32 arg);

#endif
