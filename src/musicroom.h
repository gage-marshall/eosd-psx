/*
 * The music room (musicroom.c): the decomp's MusicRoom, with its titles and comments in English from
 * gen/msg/mtitles.txb and mcmtNN.txb (tools/musicroom.py), and the songs from the music disc.
 */
#ifndef MUSICROOM_H
#define MUSICROOM_H

int musicroom_open(void);       /* MusicRoom_AddedCallback: 0, or -1 */
int musicroom_update(void);     /* MusicRoom_OnUpdate: 1 once the player leaves */
void musicroom_draw(void);      /* MusicRoom_OnDraw */

#endif
