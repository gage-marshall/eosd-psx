/*
 * The names the PC draws in a Windows font: bomb and spell card banners with their portraits, the
 * stage's title and its songs' titles (banner.c), from gen/msg/namesN.txb.
 */
#ifndef BANNER_H
#define BANNER_H

int banner_load(int stage);         /* after the faces and the HUD: 0, or -1 */
void banner_update(void);
void banner_draw(void);             /* in the field's clip, after the dialogue */

void banner_song(int k);            /* MSG_MUSIC: the stage's song k (0 the stage's, 1 the boss's) */
void banner_bomb(int shot, int face_sprite);    /* ShowBombNamePortrait */
void banner_end_bomb(void);         /* EndPlayerSpellcard */
void banner_spell(int sprite, int spell);       /* ShowSpellcard: the stage's face sprite, the spell's number */
void banner_end_spell(void);        /* EndEnemySpellcard */

#endif
