/* Replays: the last game's start and buttons, played back (replay.c) */
#ifndef REPLAY_H
#define REPLAY_H

enum { REPLAY_OFF, REPLAY_RECORD, REPLAY_PLAY };
extern int replay_state;
extern int replay_ready;            /* a finished game to play back */

void replay_record(int difficulty, int shot, int practice, int stage);  /* a game starts: record it */
void replay_put(void);              /* each frame of play, while recording */
void replay_abandon(void);          /* a continue: no replay of this game */
void replay_end(void);              /* the game ends, recorded or played */
int replay_play(int *difficulty, int *shot, int *practice, int *stage);    /* set up a playback; 0: none */
int replay_next(void);              /* each frame of play back: the buttons; 0 when they run out */

#endif
