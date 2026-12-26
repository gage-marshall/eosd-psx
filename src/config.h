/*
 * The player's settings (Supervisor's cfg): set in the options menu, kept for the session until there is a
 * memory card save.
 */
#ifndef CONFIG_H
#define CONFIG_H

#define DEFAULT_LIVES   2       /* DEFAULT_LIFE_COUNT */
#define DEFAULT_BOMBS   3       /* DEFAULT_BOMB_COUNT */
#define MUSIC_OFF       0
#define MUSIC_WAV       1       /* the PC's MIDI choice has no counterpart: the XA tracks are the WAVs */

extern int cfg_lives, cfg_bombs, cfg_music, cfg_sound;

#endif
