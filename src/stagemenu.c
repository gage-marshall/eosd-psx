/*
 * StageMenu (AsciiManager.cpp): the pause menu (Return to Game / Return to Title, then Really quit?) and
 * the continue menu (Continue? Credits n, Yes / No), in ascii.anm's scripts 2-9.
 *
 * The PC copies the field into a small texture and draws it back blown up 3x and tinted (0x10C0E0),
 * fading in over half a second. Here the field stays as it was drawn, and a subtractive rectangle takes
 * off what that tint would: the same cyan cast and darkening, without the blur.
 */
#include "types.h"
#include "anm.h"
#include "input.h"
#include "game.h"
#include "stagemenu.h"

#define FIELD_X 16              /* the playfield on screen (game.c) */
#define FIELD_Y 8
#define FIELD_W 192
#define FIELD_H 224

#define LIGHT_RED   0xFFFF8080
#define GREY_HALF   0x80808080
#define BIG         111411      /* 1.7 in 16.16 */
#define SMALL       98304       /* 1.5 */
#define GLYPH(c)    (11 + (c) - ' ')    /* ascii.anm's font, at offset 0 */

enum { CLOSED, P_OPENING, P_UNPAUSE, P_QUIT, P_CLOSING, Q_YES, Q_NO, Q_QUITTING,
       R_OPENING, R_YES, R_NO, R_CHOSE_YES, R_CHOSE_NO };

static AnmVm vms[6];
static int state, timer, bg, bg_dir;    /* bg: the tint's fade, 0..30 */

static void select2(AnmVm *on, AnmVm *off)
{
    on->color = LIGHT_RED;
    off->color = GREY_HALF;
    on->sx = on->sy = BIG;
    off->sx = off->sy = SMALL;
    on->offset[0] = on->offset[1] = FX(-4);
    off->offset[0] = off->offset[1] = 0;
}

static void interrupt(int first, int n, int k)
{
    int i;

    for (i = first; i < first + n; i++)
        vms[i].interrupt = (s16)k;
}

static void run_all(void)
{
    int i;

    for (i = 0; i < 6; i++)
        anm_run(&vms[i]);
    if (bg_dir > 0 && bg < 30)
        bg++;
    else if (bg_dir < 0 && bg > 0)
        bg--;
    timer++;
}

static void close_all(void)
{
    int i;

    for (i = 0; i < 6; i++)
        vms[i].flags &= ~VM_VISIBLE;
    state = CLOSED;
    bg = bg_dir = 0;
}

void smenu_pause_open(void)
{
    int i;

    for (i = 0; i < 6; i++)
        anm_set_script(&vms[i], i + 2);
    interrupt(0, 3, 1);
    state = P_UNPAUSE;
    timer = 0;
    bg = 0;
    bg_dir = 1;
}

int smenu_pause_update(u16 p, int esc)
{
    int i;

    if (esc && state != P_CLOSING && state != Q_QUITTING) {
        for (i = 0; i < 6; i++)
            if (vms[i].flags & VM_VISIBLE)
                vms[i].interrupt = 2;
        state = P_CLOSING;
        timer = 0;
        bg_dir = -1;
    }
    switch (state) {
    case P_UNPAUSE:
        select2(&vms[1], &vms[2]);
        if (timer >= 4) {
            if (p & (BTN_UP | BTN_DOWN))
                state = P_QUIT;
            if (p & BTN_SHOOT) {
                interrupt(0, 3, 2);
                state = P_CLOSING;
                timer = 0;
                bg_dir = -1;
            }
        }
        break;
    case P_QUIT:
        select2(&vms[2], &vms[1]);
        if (timer >= 4) {
            if (p & (BTN_UP | BTN_DOWN))
                state = P_UNPAUSE;
            if (p & BTN_SHOOT) {
                interrupt(0, 3, 2);
                interrupt(3, 3, 1);
                state = Q_NO;
                timer = 0;
            }
        }
        break;
    case Q_YES:
        select2(&vms[4], &vms[5]);
        if (timer >= 4) {
            if (p & (BTN_UP | BTN_DOWN))
                state = Q_NO;
            if (p & BTN_SHOOT) {
                interrupt(3, 3, 2);
                state = Q_QUITTING;
                timer = 0;
            }
        }
        break;
    case Q_NO:
        select2(&vms[5], &vms[4]);
        if (timer >= 4) {
            if (p & (BTN_UP | BTN_DOWN))
                state = Q_YES;
            if (p & BTN_SHOOT) {
                interrupt(0, 3, 1);
                interrupt(3, 3, 2);
                state = P_QUIT;
                timer = 0;
            }
        }
        break;
    case P_CLOSING:
        if (timer >= 20) {
            close_all();
            return SMENU_RESUME;
        }
        break;
    case Q_QUITTING:
        if (timer >= 20) {
            close_all();
            return SMENU_QUIT;
        }
        break;
    }
    run_all();
    return SMENU_OPEN;
}

void smenu_retry_open(void)
{
    int i;

    for (i = 0; i < 4; i++) {
        anm_set_script(&vms[i], i < 2 ? i + 8 : i + 4);
        vms[i].interrupt = 1;
    }
    vms[4].flags = vms[5].flags = 0;
    vms[4].ip = vms[5].ip = 0;
    state = R_NO;                       /* the PC's opening state moves on at once, to No */
    timer = 0;
    bg = 0;
    bg_dir = 1;
}

int smenu_retry_update(u16 p)
{
    switch (state) {
    case R_YES:
        select2(&vms[2], &vms[3]);
        if (timer >= 4) {
            if (p & (BTN_UP | BTN_DOWN))
                state = R_NO;
            if (p & BTN_SHOOT) {
                interrupt(0, 4, 2);
                state = R_CHOSE_YES;
                bg_dir = -1;
                timer = 0;
            }
        }
        break;
    case R_NO:
        select2(&vms[3], &vms[2]);
        if (timer >= 30) {
            if (p & (BTN_UP | BTN_DOWN))
                state = R_YES;
            if (p & BTN_SHOOT) {
                interrupt(0, 4, 2);
                state = R_CHOSE_NO;
                timer = 0;
            }
        }
        break;
    case R_CHOSE_NO:
        if (timer >= 20) {
            close_all();
            return SMENU_QUIT;
        }
        break;
    case R_CHOSE_YES:
        if (timer >= 30) {
            close_all();
            return SMENU_CONTINUE;
        }
        break;
    }
    run_all();
    return SMENU_OPEN;
}

void smenu_draw(int credits_left)
{
    AnmVm n;
    int i, a;

    if (state == CLOSED)
        return;
    clip_rect(FIELD_X, FIELD_Y, FIELD_W, FIELD_H);
    if (bg) {           /* field * (0x10, 0xC0, 0xE0) / 255, as field - field-ish * (0xEF, 0x3F, 0x1F) */
        a = bg * 255 / 30;
        rect(FIELD_X, FIELD_Y, FIELD_W, FIELD_H, RGB(0xEF * a / 255, 0x3F * a / 255, 0x1F * a / 255), BLEND_SUB);
    }
    if (state == R_YES || state == R_NO) {      /* the credits left, after the label */
        n = vms[1];
        n.pos[0] += 8 * n.sx;
        if (anm_sprites[GLYPH('0' + credits_left)]) {
            n.sprite = anm_sprites[GLYPH('0' + credits_left)];
            anm_draw_2d(&n);
        }
    }
    for (i = 0; i < 6; i++)
        if (vms[i].flags & VM_VISIBLE) {    /* Draw2D at pos + offset: the lit item's nudge */
            n = vms[i];
            n.pos[0] += n.offset[0];
            n.pos[1] += n.offset[1];
            anm_draw_2d(&n);
        }
    clip_rect(0, 0, 320, 240);
}
