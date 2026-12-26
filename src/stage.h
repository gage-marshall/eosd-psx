/*
 * The stage's 3D background (stage.c): the PC's Stage, its objects drawn through the GTE.
 */
#ifndef STAGE_H
#define STAGE_H

int stage_load(int stage);          /* gen/st/stageN.stb and stgNbg: 0, or -1 */
void stage_update(void);            /* Stage_OnUpdate: the camera's script, the quads' scripts */
void stage_draw(void);              /* the four layers, first in the shaken field */
u32 stage_fog_rgb(void);
int stage_song(int k);              /* the stage's song k (0 its own, 1 the boss's): th06_NN, or 0 */            /* the fog's colour, a GPU colour word */
extern int stage_unpause;           /* the enemy script's resume of the camera */
extern int stage_quads;             /* drawn last frame, for the profile */

#endif
