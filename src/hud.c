/*
 * The HUD: the Gui's side panel and frame (front.anm), the numbers in the ascii font (ascii.anm), the
 * boss's bar, life count and timer, the bonus banners, and the AsciiManager's score popups.
 *
 * From the decomp's Gui::DrawGameScene, Gui::UpdateStageElements, Gui_OnDraw and AsciiManager.
 * Positions are the PC's, in its 640x480 screen; anm_draw_2d halves them.
 *
 * The panel is drawn the PC's way: in full while its scripts run (the logo's spin, the labels' fade) and
 * for two frames after anything disturbs it, then only the rows that change, each over its own strip of
 * clean background. The frame clears only the playfield (frame_clear_area), so the rest stays put in
 * each of the two buffers.
 */
#include "types.h"
#include "anm.h"
#include "gm.h"
#include "player.h"
#include "msg.h"
#include "hud.h"

#define FRONT       0x600   /* ANM_OFFSET_FRONT: front.anm's scripts and sprites */
#define ASCII       0x000   /* ANM_OFFSET_ASCII */
#define GLYPH(c)    (ASCII + 11 + (c) - ' ')    /* ANM_SPRITE_ASCII_FONT_SPRITE */
#define FONT_STEP   14      /* ASCII_FONT_SPACING_DEFAULT */
#define NVMS        26

#define COLOR_WHITE         0xFFFFFFFF
#define COLOR_RED           0xFFFF0000
#define COLOR_LIGHT_RED     0xFFFF8080
#define COLOR_LIGHT_YELLOW  0xFFFFFF80
#define COLOR_PALE_BLUE     0xFFC0B0FF
#define COLOR_SUNSHINE      0xFFFFFF40
#define COLOR_LAVENDER      0xFFE0E0FF
#define COLOR_LIGHTBLUE     0xFFD0D0FF

#define POPUPS      128     /* the PC keeps 512 score popups and 3 star popups */
#define POWER_UP    10      /* the "PowerUp" digit */

enum { BAR_HIDDEN, BAR_FADING_IN, BAR_SHOWN, BAR_FADING_OUT };

typedef struct {
    s32 x, y;               /* the game region's coordinates, 16.16 */
    u32 color;
    u8 used, count, timer, pad;
    u8 digits[8];
} Popup;

typedef struct {
    s32 x, y;
    int shown, timer;
    s32 n;
} Banner;

static AnmVm vms[NVMS];
static AnmVm glyph;
static Popup popups[POPUPS];
static int next_popup;
static Banner bonus, full_power, spell_bonus;
static int bar_state, ui_alpha, panel_timer, panel_force, boss_now;
static s32 bar_display;     /* 16.16, 0..1 */
static int rows[5];         /* redraw frames left: lives, bombs, power, graze, points */
static int last[5];
s32 hud_high_score;

int hud_boss_lives, hud_spell_seconds;
s32 hud_boss_bar;           /* the boss's life, 16.16 of its maximum */

int hud_load(void)
{
    int i;

    if (anm_load("ascii", ASCII) || anm_load("front", FRONT))
        return -1;
    for (i = 0; i < NVMS; i++)
        anm_set_script(&vms[i], FRONT + i);
    anm_execute(&glyph, 0);
    bar_state = BAR_HIDDEN;
    hud_boss_bar = bar_display = 0;
    ui_alpha = 0;
    bonus.shown = full_power.shown = spell_bonus.shown = 0;
    for (i = 0; i < POPUPS; i++)
        popups[i].used = 0;
    for (i = 0; i < 5; i++) {
        rows[i] = 2;
        last[i] = -1;
    }
    panel_timer = 0;
    panel_force = 2;
    return 0;
}

void hud_redraw(void)
{
    panel_force = 2;
}

/* CreateScorePopup: n's digits over (x, y) in the game region, rising for a second */
void hud_popup(s32 x, s32 y, s32 n, u32 color)
{
    Popup *p = &popups[next_popup];
    int k = 0;
    s32 q;

    if (++next_popup >= POPUPS)
        next_popup = 0;
    if (n < 0)
        p->digits[k++] = POWER_UP;
    else
        while (n != 0 && k < 8) {
            q = n < 81920 ? (s32)(((u32)n * 52429u) >> 19) : n / 10;      /* n / 10: exact below 81920 */
            p->digits[k++] = (u8)(n - q * 10);
            n = q;
        }
    if (k == 0)
        p->digits[k++] = 0;
    p->count = (u8)k;
    p->x = x;
    p->y = y;
    p->color = color;
    p->timer = 0;
    p->used = 1;
}

static void show(Banner *b, int x, int y, s32 n)
{
    b->x = x;
    b->y = y;
    b->shown = 1;
    b->timer = 0;
    b->n = n;
}

void hud_bonus(s32 n)       { show(&bonus, 416, 32, n); }
void hud_full_power(void)   { show(&full_power, 416, 232, 0); }
void hud_spell_bonus(s32 n) { show(&spell_bonus, 224, 16, n); }

static void slide(Banner *b, int until)
{
    if (!b->shown)
        return;
    b->x = b->timer < 30 ? 416 - 312 * b->timer / 30 : 104;
    if (b->timer >= until)
        b->shown = 0;
    b->timer++;
}

/* Gui::UpdateStageElements and the popups' part of AsciiManager_OnUpdate */
void hud_update(int boss_present)
{
    int i;
    AnmVm *vm;
    Popup *p;

    boss_now = boss_present;
    for (i = 0; i < NVMS; i++) {
        vm = &vms[i];
        if (i != 19 || msg_active()) {
            anm_run(vm);
            continue;
        }
        if (boss_present) {
            if (bar_state == BAR_HIDDEN) {
                anm_set_script(vm, FRONT + 19);
                bar_state = BAR_FADING_IN;
                ui_alpha = 0;
            } else {
                if (anm_run(vm))
                    bar_state = BAR_SHOWN;
                ui_alpha = ui_alpha < 252 ? ui_alpha + 4 : 255;
            }
        } else if (bar_state != BAR_HIDDEN) {
            if (bar_state <= BAR_SHOWN) {
                anm_set_script(vm, FRONT + 20);
                bar_state = BAR_FADING_OUT;
            }
            ui_alpha = ui_alpha > 0 ? ui_alpha - 4 : 0;
            if (anm_run(vm)) {
                bar_state = BAR_HIDDEN;
                bar_display = 0;
                ui_alpha = 0;
            }
        }
        if (bar_state >= BAR_SHOWN) {
            if (hud_boss_bar > bar_display) {
                bar_display += 655;                 /* 0.01 */
                if (bar_display > hud_boss_bar)
                    bar_display = hud_boss_bar;
            } else if (hud_boss_bar < bar_display) {
                bar_display -= 1311;                /* 0.02 */
                if (bar_display < hud_boss_bar)
                    bar_display = hud_boss_bar;
            }
        }
    }
    slide(&bonus, 250);
    slide(&full_power, 180);
    if (spell_bonus.shown && ++spell_bonus.timer > 280)
        spell_bonus.shown = 0;
    for (i = 0, p = popups; i < POPUPS; i++, p++)
        if (p->used) {
            p->y -= FX(1) / 2;
            if (++p->timer > 60)
                p->used = 0;
        }
    if (hud_high_score < gui_score)
        hud_high_score = gui_score;
    panel_timer++;
}

/* digits of n into s, at least `width` of them with zeros in front, and a terminator; their count */
static int digits(char *s, s32 n, int width)
{
    char t[12];
    int k = 0, i;

    if (n < 0)
        n = 0;
    do {
        t[k++] = (char)('0' + n % 10);
        n /= 10;
    } while (n);
    while (k < width)
        t[k++] = '0';
    for (i = 0; i < k; i++)
        s[i] = t[k - 1 - i];
    s[k] = 0;
    return k;
}

/* AsciiManager's strings: the font at (x, y) on the PC's screen, 16.16, topleft */
static void print(s32 x, s32 y, char *s, u32 color, s32 scale)      /* scale 16.16 */
{
    AnmVm *vm = &glyph;
    int c;

    vm->flags = VM_VISIBLE | VM_VISIBLE_OVR | VM_ANCHOR_LEFT | VM_ANCHOR_TOP;
    vm->sx = vm->sy = scale;
    vm->color = color;
    vm->pos[1] = y;
    for (vm->pos[0] = x; *s; s++, vm->pos[0] += FONT_STEP * scale) {
        c = *(u8 *)s;
        if (c <= ' ' || c > ' ' + 107 || !(vm->sprite = anm_sprites[GLYPH(c)]))
            continue;
        anm_draw_2d(vm);
    }
}

#define AT(n)   FX(n)

static void row_strip(int y)    /* vm 22: the clean background behind a row of numbers */
{
    vms[22].pos[0] = AT(496);
    vms[22].pos[1] = AT(y);
    anm_draw_2d(&vms[22]);
}

static void panel_static(void)
{
    AnmVm *vm;
    int x, y;

    vm = &vms[6];               /* the frame round the field, from 32x32 tiles and the 32x16 edges */
    for (y = 0; y < 464; y += 32) {
        vm->pos[1] = AT(y);
        vm->pos[0] = 0;
        anm_draw_2d(vm);
        for (x = 416; x < 624; x += 32) {
            vm->pos[0] = AT(x);
            anm_draw_2d(vm);
        }
    }
    for (x = 32; x < 416; x += 32) {
        vms[7].pos[0] = vms[8].pos[0] = AT(x);
        vms[7].pos[1] = 0;
        vms[8].pos[1] = AT(464);
        anm_draw_2d(&vms[7]);
        anm_draw_2d(&vms[8]);
    }
    anm_draw_2d_rotated(&vms[5]);   /* the logo, in the PC's order */
    anm_draw_2d_rotated(&vms[0]);
    anm_draw_2d_rotated(&vms[1]);
    anm_draw_2d_rotated(&vms[3]);
    anm_draw_2d_rotated(&vms[4]);
    anm_draw_2d_rotated(&vms[2]);
    for (x = 9; x <= 15; x++)       /* the labels */
        anm_draw_2d(&vms[x]);
    if (player_invincible)          /* the port's cheat, under the labels */
        print(AT(432), AT(258), "Invincible", COLOR_PALE_BLUE, FX(1));
}

static void boss_ui(void)
{
    static u32 timer_colors[4] = { 0xA0D0FF, 0xA080FF, 0xE080C0, 0xFF4040 };
    char s[12];
    int sec = hud_spell_seconds, c;

    anm_draw_2d(&vms[19]);
    vms[21].flags |= VM_ANCHOR_LEFT | VM_ANCHOR_TOP;
    vms[21].sx = (s32)(((bar_display >> 4) * 288 / 14) << 4);
    vms[21].pos[0] = AT(96);
    vms[21].pos[1] = AT(24);
    if (vms[21].sx > 0)
        anm_draw_2d(&vms[21]);
    digits(s, hud_boss_lives, 1);
    print(AT(80), AT(16), s, (u32)ui_alpha << 24 | 0xFFFF80, FX(1));
    c = sec >= 20 ? 0 : sec >= 10 ? 1 : sec >= 5 ? 2 : 3;
    digits(s, sec > 99 ? 99 : sec, 2);
    print(AT(384), AT(16), s, (u32)ui_alpha << 24 | timer_colors[c], FX(1));
}

/* the game region's part: the boss's bar, the popups, the banners. Drawn in the field's clip. */
void hud_draw_field(void)
{
    static char text_bonus[] = "BONUS ";
    char s[24];
    int i, j, n;
    Popup *p;
    AnmVm *vm = &glyph;

    for (i = 0, p = popups; i < POPUPS; i++, p++) {     /* DrawPopupsHwVertex */
        if (!p->used)
            continue;
        vm->flags = VM_VISIBLE | VM_VISIBLE_OVR;
        vm->sx = vm->sy = FX(1);
        vm->color = p->color;
        vm->pos[0] = region_x + p->x - FX(p->count * 4);
        vm->pos[1] = region_y + p->y;
        for (j = p->count - 1; j >= 0; j--, vm->pos[0] += FX(8))
            if ((vm->sprite = anm_sprites[ASCII + p->digits[j]]))
                anm_draw_2d(vm);
    }
    if (!msg_active() && boss_now + bar_state > 0)
        boss_ui();
    if (bonus.shown) {
        for (i = 0; text_bonus[i]; i++)
            s[i] = text_bonus[i];
        n = digits(s + 6, bonus.n, 1);
        for (j = n; j < 8; j++) {           /* "%8d": right-aligned in eight */
            for (i = 6 + j; i > 6; i--)
                s[i] = s[i - 1];
            s[6] = ' ';
        }
        s[14] = 0;
        print(AT(bonus.x), AT(bonus.y), s, COLOR_LIGHT_YELLOW, FX(1));     /* Draw2D: screen coordinates */
    }
    if (full_power.shown)
        print(AT(full_power.x), AT(full_power.y), "Full Power Mode!!", COLOR_PALE_BLUE, FX(1));
    if (spell_bonus.shown) {
        print(AT(32 + (384 - 17 * 16) / 2), AT(16 + 64), "Spell Card Bonus!", COLOR_RED, FX(1));
        s[0] = '+';
        n = digits(s + 1, spell_bonus.n, 1) + 1;
        print(AT(32 + (384 - n * 32) / 2), AT(16 + 80), s, COLOR_LIGHT_RED, FX(2));
    }
}

/* the side panel. Its frame and labels only while they move or after something drew over them. */
void hud_draw_panel(void)
{
    char s[12];
    int i, full, vals[5];
    AnmVm *vm;

    full = panel_timer < 252 || panel_force > 0;
    if (panel_force > 0)
        panel_force--;
    vals[0] = player_lives;
    vals[1] = player_bombs;
    vals[2] = player_power;
    vals[3] = player_graze;
    vals[4] = point_items;
    for (i = 0; i < 5; i++) {
        if (full || vals[i] != last[i])
            rows[i] = 2;
        last[i] = vals[i];
    }
    if (full)
        panel_static();
    row_strip(58);
    row_strip(82);
    if (rows[0]) row_strip(122);
    if (rows[1]) row_strip(146);
    if (rows[2]) row_strip(186);
    if (rows[3]) row_strip(206);
    if (rows[4]) row_strip(226);
    vm = &vms[16];
    if (rows[0])
        for (i = 0; i < player_lives; i++) {
            vm->pos[0] = AT(496 + 16 * i);
            vm->pos[1] = AT(122);
            anm_draw_2d(vm);
        }
    vm = &vms[17];
    if (rows[1])
        for (i = 0; i < player_bombs; i++) {
            vm->pos[0] = AT(496 + 16 * i);
            vm->pos[1] = AT(146);
            anm_draw_2d(vm);
        }
    if (rows[2]) {
        if (player_power > 0) {     /* the gauge: 0xE0 alpha at the left to 0x80 at the right, over the strip */
            rect_hgrad(248, 93, (player_power + 1) / 2, 8, RGB(0xC4, 0xC4, 0xE0), RGB(0x70, 0x70, 0x80), BLEND_NONE);
            if (player_power >= MAX_POWER) {
                vms[18].pos[0] = AT(496);
                vms[18].pos[1] = AT(186);
                anm_draw_2d(&vms[18]);
            }
        }
        if (player_power < MAX_POWER) {
            digits(s, player_power, 1);
            print(AT(496), AT(186), s, COLOR_WHITE, FX(1));
        }
    }
    digits(s, gui_score, 9);
    print(AT(496), AT(82), s, COLOR_WHITE, FX(1));
    digits(s, hud_high_score > gui_score ? hud_high_score : gui_score, 9);
    print(AT(496), AT(58), s, COLOR_WHITE, FX(1));
    if (rows[3]) {
        digits(s, player_graze, 1);
        print(AT(496), AT(206), s, COLOR_WHITE, FX(1));
    }
    if (rows[4]) {
        digits(s, point_items, 1);
        print(AT(496), AT(226), s, COLOR_WHITE, FX(1));
    }
    for (i = 0; i < 5; i++)
        if (rows[i])
            rows[i]--;
}

/* Gui_OnDraw's stage clear: the bonus's sums, in the ascii font */
void hud_draw_stage_clear(int stage, int graze, int power, int points, int lives, int bombs, int diff, s32 total)
{
    static char *ranks[5] = { "Easy Rank      * 0.5", "Normal Rank    * 1.0", "Hard Rank      * 1.2",
                              "Lunatic Rank   * 1.5", "Extra Rank     * 2.0" };
    char s[32];
    s32 y = AT(128);

    print(AT(74), y, stage < 6 ? "Stage Clear" : "All Clear!", COLOR_SUNSHINE, FX(1));
    y += AT(32);
    hud_line(s, "Stage * 1000 = ", stage * 1000, 5);
    print(AT(74), y, s, COLOR_WHITE, FX(1));
    y += AT(16);
    hud_line(s, "Power *  100 = ", power * 100, 5);
    print(AT(74), y, s, COLOR_LAVENDER, FX(1));
    y += AT(16);
    hud_line(s, "Graze *   10 = ", graze * 10, 5);
    print(AT(74), y, s, COLOR_LIGHTBLUE, FX(1));
    y += AT(16);
    hud_line(s, "    * Point Item ", points, 3);
    print(AT(74), y, s, COLOR_LIGHT_RED, FX(1));
    if (stage >= 6) {
        y += AT(16);
        hud_line(s, "Player    = ", lives * 3000000, 8);
        print(AT(74), y, s, COLOR_LIGHT_YELLOW, FX(1));
        y += AT(16);
        hud_line(s, "Bomb      = ", bombs * 1000000, 8);
        print(AT(74), y, s, COLOR_LIGHT_YELLOW, FX(1));
    }
    y += AT(32);
    print(AT(74), y, ranks[diff < 5 ? diff : 4], COLOR_LIGHT_RED, FX(1));
    y += AT(16);
    hud_line(s, "Total     = ", total, 8);
    print(AT(74), y, s, COLOR_WHITE, FX(1));
}

/* label, then n right-aligned in `width` (printf's "%Nd") */
void hud_line(char *s, char *label, s32 n, int width)
{
    char d[12];
    int k = 0, len, i;

    while (*label)
        s[k++] = *label++;
    len = digits(d, n, 1);
    for (i = len; i < width; i++)
        s[k++] = ' ';
    for (i = 0; i < len; i++)
        s[k++] = d[i];
    s[k] = 0;
}

/* AsciiManager's Print for the rest of the game: text at (x, y) on the PC's screen */
void hud_print(int x, int y, char *s, u32 color)
{
    print(AT(x), AT(y), s, color, FX(1));
}

void hud_print_fx(s32 x, s32 y, char *s, u32 color, s32 scale)
{
    print(x, y, s, color, scale);
}
