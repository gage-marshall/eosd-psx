/*
 * The endings and the staff roll (ending.c): the decomp's Ending, after stage 6.
 */
void ending_start(void);        /* the game's ending, as Ending_AddedCallback picks it */
int ending_update(void);        /* once a frame: 1 when it is over (on to the results) */
void ending_draw(void);
