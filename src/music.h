/*
 * Music (music.c): the PC's bgm WAVs, as XA ADPCM on a disc in the drive (tools/music.py), played by the
 * CD controller straight into the SPU. Without the disc, silence.
 */
#ifndef MUSIC_H
#define MUSIC_H

void music_init(void);              /* gen/music.bin, and the disc's files: once, at start */
void music_play(int track);         /* th06_NN: from its start (PlayAudio) */
void music_stop(void);              /* StopAudio */
void music_fade(int frames);        /* FadeOutMusic: down to silence, then stopped */
void music_update(void);            /* once a frame: the loop's seek back, the fade */
extern int music_track;             /* playing, or 0 */

#endif
