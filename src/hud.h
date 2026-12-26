/*
 * The HUD: the side panel, the boss's bar and timer, the bonus banners and the score popups (hud.c).
 */
#ifndef HUD_H
#define HUD_H

int hud_load(void);                 /* ascii and front, the panel's scripts: 0, or -1 */
void hud_update(int boss_present);  /* once a frame, not while paused */
void hud_draw_field(void);          /* in the playfield's clip, shaken */
void hud_draw_panel(void);          /* last, unclipped */
void hud_redraw(void);              /* something drew over the panel: draw it all again */

void hud_popup(s32 x, s32 y, s32 n, u32 color);    /* CreateScorePopup, in the game region; n < 0: "PowerUp" */
void hud_bonus(s32 n);              /* ShowBonusScore */
void hud_full_power(void);          /* ShowFullPowerMode */
void hud_spell_bonus(s32 n);        /* ShowSpellcardBonus */

void hud_draw_stage_clear(int stage, int graze, int power, int points, int lives, int bombs, int diff, s32 total);
void hud_line(char *s, char *label, s32 n, int width);
extern s32 hud_high_score;      /* the panel's High Score: set by game_init from the save */
void hud_print(int x, int y, char *s, u32 color);
void hud_print_fx(s32 x, s32 y, char *s, u32 color, s32 scale);     /* 16.16 position and scale */  /* the ascii font, at the PC's screen coordinates */

extern int hud_boss_lives, hud_spell_seconds;
extern s32 hud_boss_bar;

#define COLOR_POPUP_WHITE   0xFFFFFFFF
#define COLOR_POPUP_YELLOW  0xFFFFFF00
#define COLOR_POPUP_BLUE    0xFF80C0FF  /* COLOR_BABY_BLUE: "PowerUp" */

#endif
