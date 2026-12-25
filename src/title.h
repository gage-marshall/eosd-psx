#ifndef TITLE_H
#define TITLE_H

#define TITLE_START 0

/* once a frame: -1, or once the main menu's exit has played, the item chosen (TITLE_START, ...),
   after which the title starts over on the next call */
int title_update(void);
void title_draw(void);

#endif
