/* Items: the decomp's ItemManager. Sprites and scripts are etama3's, loaded by bullets_init. */
#ifndef ITEM_H
#define ITEM_H

#include "types.h"

#define ITEM_NONE           (-2)
#define ITEM_RANDOM         (-1)
#define ITEM_POWER_SMALL    0
#define ITEM_POINT          1
#define ITEM_POWER_BIG      2
#define ITEM_BOMB           3
#define ITEM_FULL_POWER     4
#define ITEM_LIFE           5
#define ITEM_STAR           6

#define ITEM_FALLING        0
#define ITEM_MAGNETED       1
#define ITEM_FROM_DEATH     2

#define MAX_ITEMS           512

extern int item_count;

void items_init(void);
void item_spawn(s32 x, s32 y, int type, int state);
void items_magnet_all(void);
void items_update(void);
void items_draw(void);

#endif
