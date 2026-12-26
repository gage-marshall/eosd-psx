/*
 * The title screen, the main menu and the selects before a game: the decomp's MainMenu (MainMenu.cpp),
 * states TITLE_SCREEN_INIT, TITLE_SCREEN, MAIN_MENU, DIFFICULTY_SELECT(_INIT), CHARACTER_SELECT(_EXIT) and
 * SHOT_SELECT. Start Game goes through the selects to a game; the other items play the menu's exit and
 * come back to the title, until the screens behind them are ported.
 */
#include "replay.h"
#include "sound.h"
#include "title.h"
#include "anm.h"
#include "input.h"
#include "music.h"
#include "gm.h"
#include "config.h"
#include "musicroom.h"
#include "save.h"
#include "result.h"
#include "hud.h"

#define VMS             96      /* the title's 80, then select01-05 and slpl's 16 */
#define TITLE_VMS       80      /* MENU_VMS_TITLE_COUNT: title01-04's 27 + 4 + 3 + 46 scripts */
#define SCRIPT_START    0x100   /* ANM_SCRIPT_TITLE01_START */
#define SELECT_START    0x150   /* ANM_SCRIPT_SELECT01_START (1.02): vms 80.. */
#define VMS_DIFFICULTY  81      /* MENU_VMS_DIFFICULTY_SELECT: Easy .. Lunatic, Extra */
#define VMS_CHARACTER   86      /* MENU_VMS_CHARACTER_SELECT: two each */
#define VMS_SHOT        92      /* MENU_VMS_SHOTTYPE_SELECT: two each */

#define COLOR_BLACK     0xFF000000
#define COLOR_RED       0xFFFF0000
#define COLOR_INACTIVE  0x80300000      /* COLOR_START_MENU_ITEM_INACTIVE */

enum { STATE_INIT, STATE_TITLE, STATE_MAIN, STATE_LEAVING, STATE_DIFF_INIT, STATE_DIFF, STATE_CHAR,
       STATE_CHAR_EXIT, STATE_SHOT, STATE_OPTIONS, STATE_ROOM_WAIT, STATE_ROOM, STATE_PRACTICE, STATE_KEYS };
enum { OPT_LIVES, OPT_BOMBS, OPT_COLOR, OPT_MUSIC, OPT_SOUND, OPT_WINDOW, OPT_DEFAULT, OPT_KEYS, OPT_EXIT,
       OPTS };                     /* OptionsChoices */
#define VMS_SCREEN_MODE 72          /* MENU_VMS_SCREEN_MODE: Mode, Default, Key Config; window and music choices */
#define ITEM_DEFAULT    0x80202050  /* COLOR_MENU_ITEM_DEFAULT */
#define ITEM_HIGHLIGHT  0x800000FF  /* COLOR_MENU_ITEM_HIGHLIGHT */
enum { ITEM_START, ITEM_EXTRA, ITEM_PRACTICE, ITEM_REPLAY, ITEM_RESULTS, ITEM_MUSIC, ITEM_OPTION, ITEM_QUIT,
       ITEMS };

static struct {
    AnmVm vms[VMS];
    int state, timer, cursor, loaded;
    u32 fade_min, fade_max;     /* alpha only, as MENU_FADE_OUT sets them */
    int fade_timer, fade_out, fade_in;
} m;

static int room;                /* STATE_ROOM's: the music room (ITEM_MUSIC) or the results (ITEM_RESULTS) */
static int room_from_game;
int title_practice, title_stage;    /* Practice Start, and its stage (0-based) */
int title_extra;                    /* Extra Start */
static int practice_cursor;         /* menuCursorBackup */
static int extra_unlocked;      /* from the save data */

/* HasExtraUnlocked: shot type sh (character * 2 + shot) cleared Normal or harder without a continue */
static int extra_ok(int sh)
{
    return save.cleared_nc[sh][NORMAL] >= 6 || save.cleared_nc[sh][HARD] >= 6 || save.cleared_nc[sh][LUNATIC] >= 6;
}

static int extra_char_ok(int c)
{
    return extra_ok(c * 2) || extra_ok(c * 2 + 1);
}
static int last_difficulty = NORMAL, character, shot;      /* cfg.lastSelectedDifficulty, the GameManager's */
int title_difficulty = NORMAL, title_shot;                  /* the game chosen, once title_update says so */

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
            anm_load("title04", 0x122) || anm_load("ascii", 0) || anm_load_backdrop("title00"))
            return -1;
        m.loaded = 1;
        if (!music_track)
            music_play(1);              /* the title's song, th06_01, unless the music room's plays on */
    }
    for (i = 0; i < TITLE_VMS; i++) {
        anm_set_script(&m.vms[i], SCRIPT_START + i);
        m.vms[i].flags &= ~VM_VISIBLE;
        m.vms[i].base_sprite_id = m.vms[i].sprite_id;
        m.vms[i].flags |= VM_NO_ZWRITE;
    }
    for (; i < VMS; i++) {              /* the select sheets are gone: their VMs too */
        m.vms[i].ip = 0;
        m.vms[i].flags = 0;
    }
    return 0;
}

static int load_select(void)            /* LoadDiffCharSelect */
{
    int i;

    anm_unload_all();
    m.loaded = 0;
    if (anm_load_backdrop("select00") || anm_load("ascii", 0) || anm_load("select01", 0x150) || anm_load("select02", 0x153) ||
        anm_load("select05", 0x155) || anm_load("slpl00a", 0x156) || anm_load("slpl00b", 0x157) ||
        anm_load("slpl01a", 0x158) || anm_load("slpl01b", 0x159) || anm_load("select03", 0x15A) ||
        anm_load("select04", 0x15C))
        return -1;
    for (i = 0; i < TITLE_VMS; i++) {   /* the title's sheets are gone */
        m.vms[i].ip = 0;
        m.vms[i].flags = 0;
    }
    for (; i < VMS; i++) {
        anm_set_script(&m.vms[i], SELECT_START + i - TITLE_VMS);
        m.vms[i].flags &= ~VM_VISIBLE;
        m.vms[i].flags |= VM_COLOR_ADD | VM_NO_ZWRITE;
        m.vms[i].color = COLOR_BLACK;
        m.vms[i].offset[0] = m.vms[i].offset[1] = m.vms[i].offset[2] = 0;
        m.vms[i].base_sprite_id = m.vms[i].sprite_id;
    }
    return 0;
}

void title_restore(int d, int c, int s)
{
    last_difficulty = d >= 0 && d < 4 ? d : NORMAL;
    character = c & 1;
    shot = s & 1;
}

void title_remember(int *d, int *c, int *s)
{
    *d = last_difficulty;
    *c = character;
    *s = shot;
}

static void interrupt_all(int n)
{
    int i;

    for (i = 0; i < VMS; i++)
        m.vms[i].interrupt = n;
}

/* the two VMs of every character (or shot) but the one chosen: interrupt 0, left as they are */
static void quiet_pairs(int first, int count, int keep)
{
    int i;

    for (i = 0; i < count; i++)
        if (i != keep)
            m.vms[first + 2 * i].interrupt = m.vms[first + 2 * i + 1].interrupt = 0;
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

    extra_unlocked = extra_char_ok(0) || extra_char_ok(1);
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
        if ((m.cursor == ITEM_EXTRA && !extra_unlocked) || (m.cursor == ITEM_REPLAY && !replay_ready)) {
            sound_play(SOUND_MENU_CANCEL);  /* (Replay: no game played since the console started) */
            return;
        }
        sound_play(m.cursor == ITEM_QUIT ? SOUND_MENU_CANCEL : SOUND_MENU_SELECT);
        for (i = 0; i < VMS; i++)
            m.vms[i].interrupt = 4;
        m.state = m.cursor == ITEM_START || m.cursor == ITEM_PRACTICE || m.cursor == ITEM_EXTRA ? STATE_DIFF_INIT
                  : STATE_LEAVING;
        title_practice = m.cursor == ITEM_PRACTICE;
        title_extra = m.cursor == ITEM_EXTRA;
        if (m.cursor == ITEM_MUSIC || m.cursor == ITEM_RESULTS) {   /* the exit plays, then the room */
            m.state = STATE_ROOM_WAIT;
            room = m.cursor;
            room_from_game = 0;
            m.timer = 0;
            return;
        }
        if (m.cursor == ITEM_OPTION) {
            m.state = STATE_OPTIONS;
            m.timer = 0;
            for (i = 0; i < VMS; i++)
                m.vms[i].interrupt = 3;
            m.cursor = OPT_LIVES;
            return;
        }
        m.timer = 0;
        fade_out(60, 0x40, 0xFF);
    }
    if (input_pressed & BTN_RETURNMENU) {
        m.cursor = ITEM_QUIT;
        sound_play(SOUND_MENU_CANCEL);
    }
}

/* the game's end: its results (the name entry and stats), then the main menu */
void title_results(void)
{
    int i;

    for (i = 0; i < VMS; i++) {         /* the title's sprites from before the game: their sheets are gone */
        m.vms[i].ip = 0;
        m.vms[i].flags = 0;
    }
    music_stop();
    m.state = STATE_ROOM_WAIT;
    room = ITEM_RESULTS;
    room_from_game = 1;
    m.timer = 0;
    input_mode = INPUT_MENU;
}

void title_return(void)
{
    music_stop();                       /* the game's song: the title's starts again */
    save_write();                       /* the last choices (and, with the results screen, the records) */
    m.loaded = 0;
    m.state = STATE_INIT;
    m.timer = 0;
    input_mode = INPUT_MENU;
}

/* MainMenu::ColorMenuItem: a choice in its row (item), lit when it is the one set */
static void color_item(AnmVm *vm, int item, int sub, int chosen)
{
    if (sub != chosen) {
        vm->color = ITEM_DEFAULT;
        vm->sx = vm->sy = FX(1);
        set_offset(vm, 0);
    } else {
        vm->color = ITEM_HIGHLIGHT;
        set_offset(vm, -2);
    }
    if (item != m.cursor)
        vm->color = (vm->color & 0xFFFFFF) | 0x80000000;
    else {
        vm->color |= 0xFF000000;
        vm->offset[0] -= FX(4);
        vm->offset[1] -= FX(4);
    }
}

static int dead_option(int k)           /* nothing on a PSX for these to set */
{
    return k == OPT_COLOR || k == OPT_WINDOW;
}

static u16 keys[KEYS];                  /* key config's working copy */

static void update_options(void)        /* MainMenu::OnUpdateOptionsMenu */
{
    AnmVm *vm;
    int i, d = move_cursor(OPTS);
    int left, right;

    while (dead_option(m.cursor))       /* stepped over, as Extra Start is */
        m.cursor = (m.cursor + (d < 0 ? OPTS - 1 : 1)) % OPTS;
    vm = &m.vms[8];
    for (i = 0; i < OPTS; i++) {
        if (i >= 5 && i <= 7)
            color_item(&m.vms[i + VMS_SCREEN_MODE - 5], i, i, m.cursor);
        else
            color_item(vm++, i, i, m.cursor);
    }
    for (i = 0; i < 5; i++)
        color_item(vm++, OPT_LIVES, i, cfg_lives);
    for (i = 0; i < 4; i++)
        color_item(vm++, OPT_BOMBS, i, cfg_bombs);
    for (i = 0; i < 2; i++)
        color_item(vm++, OPT_COLOR, i, 1);              /* 16-bit, as the PSX draws */
    for (i = 0; i < 2; i++)
        color_item(vm++, OPT_SOUND, i, cfg_sound);
    vm = &m.vms[VMS_SCREEN_MODE + 5];
    for (i = 0; i < 3; i++)
        color_item(vm++, OPT_MUSIC, i, cfg_music);
    vm = &m.vms[VMS_SCREEN_MODE + 3];
    for (i = 0; i < 2; i++)
        color_item(vm++, OPT_WINDOW, i, 0);             /* full screen */
    for (i = 0; i < OPTS; i++)          /* the rows with nothing to set, dimmed whatever the cursor */
        if (dead_option(i)) {
            if (i >= 5 && i <= 7)
                m.vms[i + VMS_SCREEN_MODE - 5].color = (ITEM_DEFAULT & 0xFFFFFF) | 0x40000000;
            else
                m.vms[8 + i].color = (ITEM_DEFAULT & 0xFFFFFF) | 0x40000000;
        }
    if (m.timer < 32)
        return;
    left = (input_pressed & BTN_LEFT) != 0;
    right = (input_pressed & BTN_RIGHT) != 0;
    if (left || right) {
        switch (m.cursor) {
        case OPT_LIVES:
            sound_play(SOUND_MOVE_CURSOR);
            cfg_lives = (cfg_lives + (left ? 4 : 1)) % 5;
            break;
        case OPT_BOMBS:
            sound_play(SOUND_MOVE_CURSOR);
            cfg_bombs = (cfg_bombs + (left ? 3 : 1)) % 4;
            break;
        case OPT_MUSIC:                 /* Off and WAV: there is no MIDI to choose */
            sound_play(SOUND_MOVE_CURSOR);
            cfg_music ^= 1;
            music_stop();
            music_play(1);
            break;
        case OPT_SOUND:
            cfg_sound ^= 1;
            sound_play(SOUND_MOVE_CURSOR);
            break;
        }
    }
    if (input_pressed & BTN_RETURNMENU) {
        m.cursor = OPT_EXIT;
        sound_play(SOUND_MENU_CANCEL);
    }
    if (input_pressed & BTN_SELECTMENU) {
        switch (m.cursor) {
        case OPT_KEYS:
            m.state = STATE_KEYS;
            m.timer = 0;
            for (i = 0; i < VMS; i++)
                m.vms[i].interrupt = 5;
            m.cursor = 0;
            sound_play(SOUND_MENU_SELECT);
            for (i = 0; i < KEYS; i++)
                keys[i] = input_keys[i];
            break;
        case OPT_DEFAULT:
            cfg_lives = DEFAULT_LIVES;
            cfg_bombs = DEFAULT_BOMBS;
            cfg_music = MUSIC_WAV;
            cfg_sound = 1;
            last_difficulty = NORMAL;
            if (music_track != 1)
                music_play(1);
            break;
        case OPT_EXIT:
            save_write();               /* the settings to the card */
            m.state = STATE_MAIN;
            m.timer = 0;
            for (i = 0; i < VMS; i++)
                m.vms[i].interrupt = 2;
            m.cursor = ITEM_OPTION;
            sound_play(SOUND_MENU_CANCEL);
            break;
        }
    }
}

/*
 * Key config (STATE_KEY_CONFIG). The PC's rows are Shot, Bomb, Slow, Menu, Up, Down, Left, Right, Skip,
 * Default and Quit, each bound to a joystick button shown as two digits. Here the five play actions take
 * any of the pad's ten buttons (not the d-pad, which stays where it is: its rows are dimmed and skipped),
 * shown as button icons of our own. Pressing a button on a row binds it; the action that had it takes the
 * row's old button, as the PC's SwapMapping. The menus keep cross, circle and start whatever is bound.
 */
enum { KC_SHOOT, KC_BOMB, KC_FOCUS, KC_MENU, KC_UP, KC_DOWN, KC_LEFT, KC_RIGHT, KC_SKIP, KC_DEFAULT, KC_EXIT,
       KC_ROWS };
#define VMS_KEYS        34          /* the rows' labels; then 9 button boxes and 18 digits */
static int key_row[KC_ROWS] = { KEY_SHOOT, KEY_BOMB, KEY_FOCUS, KEY_MENU, -1, -1, -1, -1, KEY_SKIP, -1, -1 };

static void bind_key(int k, u16 b)      /* SwapMapping, then the binding */
{
    int i;

    for (i = 0; i < KEYS; i++)
        if (i != k && (keys[i] & b))
            keys[i] = (keys[i] & ~b) ? keys[i] & ~b : keys[k];
    keys[k] = b;
}

static void update_keys(void)
{
    static u16 order[] = { PAD_CROSS, PAD_CIRCLE, PAD_SQUARE, PAD_TRIANGLE, PAD_L1, PAD_R1, PAD_L2, PAD_R2,
                           PAD_START, PAD_SELECT };
    int i, d = move_cursor(KC_ROWS);
    u16 p;

    while (m.cursor >= KC_UP && m.cursor <= KC_RIGHT)
        m.cursor = (m.cursor + (d < 0 ? KC_ROWS - 1 : 1)) % KC_ROWS;
    for (i = 0; i < KC_ROWS; i++)
        color_item(&m.vms[VMS_KEYS + i], i, i, m.cursor);
    for (i = KC_UP; i <= KC_RIGHT; i++)
        m.vms[VMS_KEYS + i].color = (ITEM_DEFAULT & 0xFFFFFF) | 0x40000000;
    for (i = VMS_KEYS + KC_ROWS; i < VMS_SCREEN_MODE; i++)  /* the PC's digit boxes: icons instead */
        m.vms[i].flags &= ~VM_VISIBLE_OVR;
    if (m.timer < 32)
        return;
    p = input_pad_pressed & KEY_BUTTONS;
    if (key_row[m.cursor] >= 0 && p) {
        for (i = 0; !(p & order[i]); i++)
            ;
        sound_play(SOUND_MENU_SELECT);
        bind_key(key_row[m.cursor], order[i]);
        return;
    }
    if (input_pressed & BTN_SELECTMENU) {
        if (m.cursor == KC_DEFAULT) {
            input_keys_default(keys);
            sound_play(SOUND_MENU_SELECT);
        } else if (m.cursor == KC_EXIT) {
            m.state = STATE_OPTIONS;
            m.timer = 0;
            for (i = 0; i < VMS; i++)
                m.vms[i].interrupt = 3;
            m.cursor = OPT_KEYS;
            sound_play(SOUND_MENU_CANCEL);
            for (i = 0; i < KEYS; i++)
                input_keys[i] = keys[i];
        }
    }
}

/* The button icons, our own: drawn with the GPU's primitives, in the pad's colours, centred on (x, y) in
   screen pixels. dim halves them for the rows the cursor isn't on. */
static u32 shade(u32 c, int dim)
{
    return dim ? (c >> 1) & 0x7F7F7F : c;
}

static void stroke(int x0, int y0, int x1, int y1, u32 c)    /* a 45-degree line, about 1.5 pixels wide */
{
    int dx = y1 > y0 ? 1 : -1;

    tri(x0, y0, x0 + 1, y0, x1, y1, c, -1);
    tri(x0 + 1, y0, x1 + 1, y1, x1, y1, c, -1);
    (void)dx;
}

static void key_icon(int x, int y, u16 b, int dim)
{
    static char *label[] = { "L2", "R2", "L1", "R1" };
    u32 face = shade(RGB(56, 56, 72), dim), edge = shade(RGB(112, 112, 136), dim);
    int i;

    if (b & (PAD_CROSS | PAD_CIRCLE | PAD_SQUARE | PAD_TRIANGLE)) {
        ellipse(x, y, 6, 6, edge, edge, -1);
        ellipse(x, y, 5, 5, face, face, -1);
        if (b & PAD_CROSS) {
            stroke(x - 3, y - 3, x + 2, y + 2, shade(RGB(128, 160, 255), dim));
            stroke(x - 3, y + 2, x + 2, y - 3, shade(RGB(128, 160, 255), dim));
        } else if (b & PAD_CIRCLE) {
            ellipse(x, y, 3, 3, shade(RGB(255, 96, 96), dim), shade(RGB(255, 96, 96), dim), -1);
            ellipse(x, y, 2, 2, face, face, -1);
        } else if (b & PAD_SQUARE) {
            rect(x - 3, y - 3, 6, 1, shade(RGB(255, 128, 208), dim), -1);
            rect(x - 3, y + 2, 6, 1, shade(RGB(255, 128, 208), dim), -1);
            rect(x - 3, y - 3, 1, 6, shade(RGB(255, 128, 208), dim), -1);
            rect(x + 2, y - 3, 1, 6, shade(RGB(255, 128, 208), dim), -1);
        } else {
            tri(x, y - 4, x - 4, y + 3, x + 4, y + 3, shade(RGB(64, 224, 160), dim), -1);
            tri(x, y - 1, x - 2, y + 2, x + 2, y + 2, face, -1);
        }
        return;
    }
    if (b & (PAD_START | PAD_SELECT)) {     /* the small oblong buttons, with their names */
        rect(x - 15, y - 5, 31, 11, edge, -1);
        rect(x - 14, y - 4, 29, 9, face, -1);
        hud_print_fx(FX(2 * x - (b & PAD_START ? 22 : 27)), FX(2 * y - 5), b & PAD_START ? "START" : "SELECT",
                     dim ? 0xFF909090 : 0xFFFFFFFF, FX(1) * 9 / 16);
        return;
    }
    for (i = 0; i < 4; i++)                 /* the shoulders: L2 R2 L1 R1 are bits 8 to 11 */
        if (b & (PAD_L2 << i)) {
            rect(x - 8, y - 5, 17, 11, edge, -1);
            rect(x - 7, y - 4, 15, 9, face, -1);
            hud_print_fx(FX(2 * x - 12), FX(2 * y - 6), label[i], dim ? 0xFF909090 : 0xFFFFFFFF, FX(3) / 4);
        }
}

static void arrow_icon(int x, int y, int dir)   /* the d-pad rows: fixed, always dimmed */
{
    u32 c = RGB(80, 80, 96);

    if (dir == 0)
        tri(x, y - 4, x - 4, y + 3, x + 4, y + 3, c, -1);
    else if (dir == 1)
        tri(x, y + 4, x - 4, y - 3, x + 4, y - 3, c, -1);
    else if (dir == 2)
        tri(x - 4, y, x + 3, y - 4, x + 3, y + 4, c, -1);
    else
        tri(x + 4, y, x - 3, y - 4, x - 3, y + 4, c, -1);
}

static void draw_keys(void)             /* where the PC shows two digits per row, from x 384 */
{
    static u16 order[] = { PAD_CROSS, PAD_CIRCLE, PAD_SQUARE, PAD_TRIANGLE, PAD_L1, PAD_R1, PAD_L2, PAD_R2,
                           PAD_START, PAD_SELECT };
    int r, i, x, y, k;

    for (r = 0; r <= KC_SKIP; r++) {
        y = 44 + 14 * r;
        x = 204;
        if (r >= KC_UP && r <= KC_RIGHT) {
            arrow_icon(x, y, r - KC_UP);
            continue;
        }
        k = key_row[r];
        for (i = 0; i < 10; i++)
            if (keys[k] & order[i]) {
                key_icon(order[i] & (PAD_START | PAD_SELECT) ? x + 9 : x, y, order[i], r != m.cursor);
                x += order[i] & (PAD_START | PAD_SELECT) ? 36 : order[i] & 0x0F00 ? 21 : 16;
            }
    }
}

static void to_difficulty(void)
{
    if (title_extra) {                  /* only Extra, and it chosen */
        interrupt_all(18);
        m.cursor = 0;
        return;
    }
    interrupt_all(6);
    m.cursor = last_difficulty;
}

static void update_difficulty(void)     /* STATE_DIFFICULTY_SELECT */
{
    AnmVm *vm = &m.vms[VMS_DIFFICULTY];
    int i;

    if (!title_extra) {
        move_cursor(4);
        for (i = 0; i < 4; i++, vm++) {
            if (i != m.cursor) {
                vm->color = 0x60000000;
                set_offset(vm, 0);
            } else {
                vm->color = COLOR_BLACK;
                set_offset(vm, -6);
            }
        }
        vm->flags &= ~VM_VISIBLE_OVR;   /* Extra */
    } else {
        for (i = 0; i < 4; i++, vm++)
            vm->flags &= ~VM_VISIBLE_OVR;
        vm->color = COLOR_BLACK;
        set_offset(vm, -6);
    }
    if (input_pressed & BTN_RETURNMENU) {
        m.state = STATE_CHAR_EXIT;
        m.timer = 0;
        interrupt_all(4);
        sound_play(SOUND_MENU_CANCEL);
        if (title_extra)
            m.cursor = ITEM_EXTRA;
        else {
            last_difficulty = m.cursor;
            m.cursor = title_practice ? ITEM_PRACTICE : ITEM_START;
        }
    } else if (input_pressed & BTN_SELECTMENU) {
        m.state = STATE_CHAR;
        m.timer = 0;
        interrupt_all(7);
        sound_play(SOUND_MENU_SELECT);
        if (title_extra) {
            m.vms[VMS_DIFFICULTY + EXTRA].interrupt = 8;
            title_difficulty = EXTRA;
            m.cursor = extra_char_ok(character) ? character : 1 - character;
        } else {
            m.vms[VMS_DIFFICULTY + m.cursor].interrupt = 8;
            title_difficulty = last_difficulty = m.cursor;
            m.cursor = character;
        }
        quiet_pairs(VMS_CHARACTER, 2, m.cursor);
    }
}

static void turn_characters(int chosen, int other)
{
    int i;

    for (i = 0; i < 2; i++)
        m.vms[VMS_CHARACTER + 2 * i].interrupt = m.vms[VMS_CHARACTER + 2 * i + 1].interrupt =
            i == m.cursor ? chosen : other;
}

static void update_character(void)      /* STATE_CHARACTER_SELECT */
{
    if (m.timer < 30)
        return;
    if ((input_pressed & (BTN_LEFT | BTN_RIGHT)) && !(title_extra && !extra_char_ok(m.cursor ^ 1))) {
        m.cursor ^= 1;
        sound_play(SOUND_MOVE_CURSOR);
        if (input_pressed & BTN_LEFT)
            turn_characters(9, 12);
        else
            turn_characters(10, 11);
    }
    if (input_pressed & BTN_RETURNMENU) {
        m.state = STATE_DIFF;
        m.timer = 0;
        to_difficulty();
        sound_play(SOUND_MENU_CANCEL);
        return;
    }
    if (input_pressed & BTN_SELECTMENU) {
        m.state = STATE_SHOT;
        m.timer = 0;
        interrupt_all(13);
        m.vms[VMS_DIFFICULTY + title_difficulty].interrupt = 0;
        quiet_pairs(VMS_CHARACTER, 2, m.cursor);
        quiet_pairs(VMS_SHOT, 2, m.cursor);
        character = m.cursor;
        m.cursor = title_extra && !extra_ok(character * 2 + shot) ? 1 - shot : shot;
        sound_play(SOUND_MENU_SELECT);
    }
}

/* the stages Practice Start offers: those cleared with this shot type at this difficulty, but on Easy
   (which ends after stage 5) at most five */
static int practice_stages(void)
{
    int n = save.cleared[title_shot][title_difficulty];

    if (n > 6)
        n = 6;
    if (title_difficulty == EASY && n == 6)
        n = 5;
    return n;
}

static int update_practice(void)        /* STATE_PRACTICE_STAGE_SELECT: 1 once the stage is chosen */
{
    int n = practice_stages();

    if (n)
        move_cursor(n);
    if (m.timer < 30)
        return 0;
    if (input_pressed & BTN_RETURNMENU) {
        m.state = STATE_SHOT;
        m.timer = 0;
        interrupt_all(13);
        m.vms[VMS_DIFFICULTY + title_difficulty].interrupt = 0;
        quiet_pairs(VMS_CHARACTER, 2, character);
        quiet_pairs(VMS_SHOT, 2, character);
        m.cursor = shot;
        sound_play(SOUND_MENU_SELECT);
        return 0;
    }
    if (input_pressed & BTN_SELECTMENU) {
        if (!n) {                       /* nothing cleared yet: nothing to practise */
            sound_play(SOUND_MENU_CANCEL);
            return 0;
        }
        title_stage = practice_cursor = m.cursor;
        sound_play(SOUND_MENU_SELECT);
        m.fade_out = m.fade_timer = 0;
        m.timer = 0;
        m.cursor = ITEM_PRACTICE;
        m.state = STATE_INIT;
        return 1;
    }
    return 0;
}

static void draw_practice(void)         /* OnDrawDefault: "STAGE %d  %.9d" for each stage offered */
{
    static char s[] = "STAGE 1  000000000";
    u32 a = m.timer < 30 ? (u32)(255 * m.timer / 30) : 255;
    s32 v;
    int i, d, n = practice_stages();

    for (i = 0; i < n; i++) {
        s[6] = (char)('1' + i);
        v = (s32)save.practice[title_shot][i][title_difficulty];
        for (d = 17; d >= 9; d--) {
            s[d] = (char)('0' + v % 10);
            v /= 10;
        }
        hud_print(320, 200 + 24 * i, s, i == m.cursor ? a << 24 | 0xC0F0F0 : (a >> 1) << 24 | 0x80C0C0);
    }
}

static int update_shot(void)            /* STATE_SHOT_SELECT: 1 once the game is chosen */
{
    AnmVm *vm;
    int i;

    move_cursor(2);
    if (title_extra && !extra_ok(character * 2 + m.cursor))
        m.cursor = 1 - m.cursor;
    for (i = 0; i < 2; i++)
        m.vms[VMS_SHOT + 2 * i + 1].flags |= VM_COLOR_ADD;
    vm = &m.vms[VMS_SHOT + character * 2];
    for (i = 0; i < 2; i++, vm++) {
        vm->flags |= VM_COLOR_ADD | VM_VISIBLE;
        if (i != m.cursor) {
            vm->color = 0xA0000000;
            set_offset(vm, 0);
        } else {
            vm->color = 0xFF202020;
            set_offset(vm, -6);
        }
    }
    if (m.timer < 30)
        return 0;
    if (input_pressed & BTN_RETURNMENU) {
        m.state = STATE_CHAR;
        m.timer = 0;
        interrupt_all(7);
        quiet_pairs(VMS_SHOT, 2, character);
        m.vms[VMS_DIFFICULTY + title_difficulty].interrupt = 0;
        sound_play(SOUND_MENU_CANCEL);
        shot = m.cursor;
        m.cursor = character;
        quiet_pairs(VMS_CHARACTER, 2, m.cursor);
        return 0;
    }
    if (input_pressed & BTN_SELECTMENU) {
        shot = m.cursor;
        title_shot = character * 2 + shot;
        if (title_practice) {           /* on to the stage select */
            m.state = STATE_PRACTICE;
            m.timer = 0;
            interrupt_all(19);
            m.vms[VMS_DIFFICULTY + title_difficulty].interrupt = 0;
            quiet_pairs(VMS_CHARACTER, 2, character);
            quiet_pairs(VMS_SHOT, 2, character);    /* sic: the PC compares the shot types with the character */
            m.cursor = practice_cursor < practice_stages() ? practice_cursor : 0;
            return 0;
        }
        sound_play(SOUND_MENU_SELECT);
        m.fade_out = m.fade_timer = 0;
        m.timer = 0;
        m.cursor = ITEM_START;
        m.state = STATE_INIT;
        return 1;
    }
    return 0;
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
    case STATE_DIFF_INIT:
        if (m.timer == 60) {
            if (load_select())
                return -1;
            m.state = STATE_DIFF;
            m.fade_min = 0;             /* MENU_FADE_BACK_IN */
            m.fade_in = m.fade_out;
            m.fade_out = 0;
            to_difficulty();
        }
        break;
    case STATE_CHAR_EXIT:
        if (m.timer == 36) {
            m.state = STATE_INIT;
            m.timer = 0;
        }
        break;
    case STATE_DIFF:
        update_difficulty();
        break;
    case STATE_OPTIONS:
        update_options();
        break;
    case STATE_ROOM_WAIT:
        if (m.timer >= 60 || room_from_game) {
            m.loaded = 0;
            if (room == ITEM_MUSIC ? musicroom_open() : result_open(room_from_game)) {
                printf("title: the %s won't open\n", room == ITEM_MUSIC ? "music room" : "results");
                m.state = STATE_INIT;   /* its files are missing: back to the title */
                return -1;
            }
            for (i = 0; i < VMS; i++) {     /* their sheets are gone */
                m.vms[i].ip = 0;
                m.vms[i].flags = 0;
            }
            m.state = STATE_ROOM;
            m.fade_out = m.fade_timer = 0;
            return -1;
        }
        break;
    case STATE_ROOM:
        if (room == ITEM_MUSIC ? musicroom_update() : result_update()) {    /* back to the main menu */
            if (room == ITEM_MUSIC)
                sound_play(SOUND_MENU_CANCEL);
            else
                save_write();           /* the names and records */
            m.state = STATE_INIT;
            m.timer = 0;
            m.cursor = room_from_game && title_practice ? ITEM_PRACTICE : room;
        }
        return -1;
    case STATE_CHAR:
        update_character();
        break;
    case STATE_KEYS:
        update_keys();
        break;
    case STATE_PRACTICE:
        if (update_practice()) {
            m.loaded = 0;
            return TITLE_START;
        }
        break;
    case STATE_SHOT:
        if (update_shot()) {
            m.loaded = 0;
            return TITLE_START;
        }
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
    if (m.state == STATE_ROOM) {
        if (room == ITEM_MUSIC)
            musicroom_draw();
        else
            result_draw();
        return;
    }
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
    if (m.state == STATE_PRACTICE)
        draw_practice();
    if (m.state == STATE_KEYS && m.timer > 20)
        draw_keys();
}
