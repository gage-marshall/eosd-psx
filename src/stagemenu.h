/*
 * The pause and continue menus (stagemenu.c): the decomp's StageMenu, in ascii.anm's sprites over the
 * field, which the PC shows as a blurred, cyan-tinted copy of itself.
 */
#ifndef STAGEMENU_H
#define STAGEMENU_H

#define SMENU_OPEN      0
#define SMENU_RESUME    1           /* the pause menu closed: back to the game */
#define SMENU_QUIT      2           /* pause: Return to Title, yes; continue: no */
#define SMENU_CONTINUE  3           /* the continue menu: yes */

void smenu_pause_open(void);
int smenu_pause_update(u16 pressed, int esc);  /* OnUpdateGameMenu: SMENU_* */
void smenu_retry_open(void);
int smenu_retry_update(u16 pressed);           /* OnUpdateRetryMenu: SMENU_* */
void smenu_draw(int credits_left);              /* whichever is open, over the field */

#endif
