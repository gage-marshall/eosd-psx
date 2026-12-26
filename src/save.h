/*
 * The save (save.c): settings, high scores, stages cleared, practice scores and spell card history in one
 * memory card file, BASLUS-00000EOSD06 in slot 1. The PC keeps these in score.dat and th06.cfg.
 */
#ifndef SAVE_H
#define SAVE_H

#include "types.h"

#define SAVE_SHOTS      4
#define SAVE_DIFFS      5
#define SAVE_SLOTS      10          /* HSCR_NUM_SCORES_SLOTS */
#define SAVE_STAGES     6
#define SAVE_SPELLS     64

typedef struct {
    u32 score;
    u8 stage, pad;
    char name[10];                  /* MAX_NAME_LENGTH 8, NUL */
} SaveScore;                        /* Hscr */

typedef struct {
    u32 magic, version;
    u8 lives, bombs, music, sound, difficulty, character, shot, pad;
    u16 keys[6];                    /* input_keys, then a spare */
    SaveScore scores[SAVE_SHOTS][SAVE_DIFFS][SAVE_SLOTS];      /* best first */
    u8 cleared[SAVE_SHOTS][SAVE_DIFFS];         /* Clrd: the furthest stage cleared */
    u8 cleared_nc[SAVE_SHOTS][SAVE_DIFFS];      /* ... without a continue */
    u32 practice[SAVE_SHOTS][SAVE_STAGES][SAVE_DIFFS];        /* Pscr */
    u16 attempts[SAVE_SPELLS], captures[SAVE_SPELLS];        /* Catk */
    u32 sum;
} SaveData;

extern SaveData save;
extern u32 test_flags;              /* tests only: 1 all stages cleared, 2 invincible, 4 straight to the ending */
extern int save_card;               /* the last card result: 0 saved or loaded, -1 no card, -2 full, -3 failed */

void save_init(void);               /* at start: from the card, or the PC's defaults; settings applied */
int save_write(void);               /* the settings and records to the card: 0, or < 0 */

#endif
