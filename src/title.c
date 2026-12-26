/*
 * The title screen and the main menu: the decomp's MainMenu (MainMenu.cpp), states TITLE_SCREEN_INIT,
 * TITLE_SCREEN and MAIN_MENU. Choosing an item plays the menu's exit and comes back to the title, until
 * the screens behind it are ported.
 */
#include "sound.h"
#include "title.h"
#include "anm.h"
#include "input.h"
#include "music.h"

#define VMS             80      /* MENU_VMS_TITLE_COUNT: title01-04's 27 + 4 + 3 + 46 scripts */
#define SCRIPT_START    0x100   /* ANM_SCRIPT_TITLE01_START */

#define COLOR_BLACK     0xFF000000
#define COLOR_RED       0xFFFF0000
#define COLOR_INACTIVE  0x80300000      /* COLOR_START_MENU_ITEM_INACTIVE */

enum { STATE_INIT, STATE_TITLE, STATE_MAIN, STATE_LEAVING };
enum { ITEM_START, ITEM_EXTRA, ITEM_PRACTICE, ITEM_REPLAY, ITEM_RESULTS, ITEM_MUSIC, ITEM_OPTION, ITEM_QUIT,
       ITEMS };

static struct {
    AnmVm vms[VMS];
    int state, timer, cursor, loaded;
    u32 fade_min, fade_max;     /* alpha only, as MENU_FADE_OUT sets them */
    int fade_timer, fade_out, fade_in;
} m;

static int extra_unlocked;      /* from the save data, once there is one */

static void fade_out(int duration, u32 low, u32 high)      /* MENU_FADE_OUT */
{
    m.fade_min = low;
    m.fade_max = high;
    m.fade_timer = 0;
    m.fade_out = duration;
}

static int load_title(void)     /* LoadTitleAnm */
{
    int i;

    if (!m.loaded) {
        anm_unload_all();
        if (anm_load("title01", 0x100) || anm_load("title02", 0x11B) || anm_load("title03", 0x11F) ||
            anm_load("title04", 0x122) || anm_load_backdrop("title00"))
            return -1;
        m.loaded = 1;
        if (music_track != 1)
            music_play(1);              /* the title's song, th06_01 */
    }
    for (i = 0; i < VMS; i++) {
        anm_set_script(&m.vms[i], SCRIPT_START + i);
        m.vms[i].flags &= ~VM_VISIBLE;
        m.vms[i].base_sprite_id = m.vms[i].sprite_id;
        m.vms[i].flags |= VM_NO_ZWRITE;
    }
    return 0;
}

static int load_title_screen(void)      /* MainMenu::LoadTitleScreen */
{
    int i;

    if (load_title())
        return -1;
    for (i = 0; i < VMS; i++) {
        m.vms[i].interrupt = 1;
        m.vms[i].flags |= VM_COLOR_ADD;
        m.vms[i].color = COLOR_BLACK;
        m.vms[i].offset[0] = m.vms[i].offset[1] = m.vms[i].offset[2] = 0;
    }
    m.state = STATE_TITLE;
    return 0;
}

static void set_offset(AnmVm *vm, int d)
{
    vm->offset[0] = vm->offset[1] = FX(d);
    vm->offset[2] = 0;
}

static int update_title_screen(void)    /* MainMenu::OnUpdateTitleScreen: 1 while it stays */
{
    int i;

    if (m.timer < 30)
        return 1;
    if (!(input_pressed & (BTN_SELECTMENU | BTN_RETURNMENU | BTN_ANYMENU)))
        return 1;
    m.timer = 0;
    m.state = STATE_MAIN;
    for (i = 0; i < VMS; i++)
        m.vms[i].interrupt = 2;
    m.vms[m.cursor].color = COLOR_RED;
    set_offset(&m.vms[m.cursor], -6);
    fade_out(60, 0x00, 0x40);
    return 0;
}

static int move_cursor(int n)           /* MoveCursor */
{
    if (input_pressed & BTN_UP) {
        sound_play(SOUND_MOVE_CURSOR);
        if (--m.cursor < 0)
            m.cursor = n - 1;
        return -1;
    }
    if (input_pressed & BTN_DOWN) {
        sound_play(SOUND_MOVE_CURSOR);
        if (++m.cursor >= n)
            m.cursor = 0;
        return 1;
    }
    return 0;
}

static void update_main_menu(void)      /* MainMenu::OnUpdateMainMenu */
{
    int i, d = move_cursor(ITEMS);

    if (m.cursor == ITEM_EXTRA && !extra_unlocked)
        m.cursor += d;
    for (i = 0; i < ITEMS; i++) {        /* DrawMenuItem */
        if (i == m.cursor) {
            m.vms[i].color = COLOR_RED;
            set_offset(&m.vms[i], -4);
        } else {
            m.vms[i].color = COLOR_INACTIVE;
            set_offset(&m.vms[i], 0);
        }
    }
    if (m.timer < 20)
        return;
    if (input_pressed & BTN_SELECTMENU) {
        if (m.cursor == ITEM_EXTRA && !extra_unlocked) {
            sound_play(SOUND_MENU_CANCEL);
            return;
        }
        sound_play(m.cursor == ITEM_QUIT ? SOUND_MENU_CANCEL : SOUND_MENU_SELECT);
        for (i = 0; i < VMS; i++)
            m.vms[i].interrupt = 4;
        m.state = STATE_LEAVING;
        m.timer = 0;
        fade_out(60, 0x40, 0xFF);
    }
    if (input_pressed & BTN_RETURNMENU) {
        m.cursor = ITEM_QUIT;
        sound_play(SOUND_MENU_CANCEL);
    }
}

void title_return(void)
{
    m.loaded = 0;
    m.state = STATE_INIT;
    m.timer = 0;
    input_mode = INPUT_MENU;
}

int title_update(void)
{
    int i;

    switch (m.state) {
    case STATE_INIT:
        if (load_title_screen())
            return -1;
        /* fall through */
    case STATE_TITLE:
        if (update_title_screen())
            break;
        /* fall through */
    case STATE_MAIN:
        update_main_menu();
        break;
    case STATE_LEAVING:
        if (m.timer >= 90) {            /* the menu's exit has played */
            m.fade_out = m.fade_timer = 0;
            m.timer = 0;
            m.state = STATE_INIT;
            return m.cursor;
        }
        break;
    }
    m.timer++;
    for (i = 0; i < VMS; i++)
        if (anm_should_draw(&m.vms[i]))
            anm_run(&m.vms[i]);
    return -1;
}

void title_draw(void)                   /* MainMenu_OnDraw */
{
    AnmVm *vm;
    s32 x, y, z;
    u32 a = 0;
    int i;

    if (m.state == STATE_INIT)
        return;
    /* The PC draws a black rectangle with this alpha over the backdrop, under the sprites: here the
       backdrop is drawn that much darker instead, which is the same thing. */
    if (m.fade_out) {
        if (m.fade_timer < m.fade_out)
            m.fade_timer++;
        a = (m.fade_max - m.fade_min) * m.fade_timer / m.fade_out + m.fade_min;
    } else if (m.fade_timer) {
        m.fade_timer--;
        a = (m.fade_max - m.fade_min) * m.fade_timer / m.fade_in + m.fade_min;
    }
    anm_draw_backdrop(255 - (int)a);
    for (i = 0, vm = m.vms; i < VMS; i++, vm++) {
        if (!anm_should_draw(vm))
            continue;
        x = vm->pos[0];
        y = vm->pos[1];
        z = vm->pos[2];
        vm->pos[0] += vm->offset[0];
        vm->pos[1] += vm->offset[1];
        vm->pos[2] += vm->offset[2];
        anm_draw_2d_rotated(vm);
        vm->pos[0] = x;
        vm->pos[1] = y;
        vm->pos[2] = z;
    }
}
