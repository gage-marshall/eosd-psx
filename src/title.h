#ifndef TITLE_H
#define TITLE_H

#define TITLE_START 0
#define TITLE_REPLAY 3                  /* the main menu's Replay: play back the last game (replay.c) */

/* once a frame: -1, or once the main menu's exit has played, the item chosen (TITLE_START, ...),
   after which the title starts over on the next call */
int title_update(void);
void title_draw(void);
void title_return(void);
void title_results(void);       /* a game ended: the results (name entry, stats), then the main menu */
extern int title_difficulty, title_shot;
extern int title_practice, title_stage;     /* Practice Start: its stage, 0-based */
extern int title_extra;                     /* Extra Start (title_difficulty is EXTRA) */
void title_restore(int difficulty, int character, int shot);    /* the save's last choices */
void title_remember(int *difficulty, int *character, int *shot);    /* the game chosen: EASY..LUNATIC, REIMU_A..MARISA_B */            /* back from a game: the title loads its sprites again */

#endif
