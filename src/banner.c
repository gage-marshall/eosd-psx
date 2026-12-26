/*
 * The names the PC draws in a Windows font at run time: the bomb's and the spell card's banners with
 * their portraits, the stage's title and its songs' titles. From the decomp's Gui::ShowBombNamePortrait,
 * ShowSpellcard, DrawStageElements and the MSG_MUSIC instruction.
 *
 * The lines come rendered from tools/names.py (gen/msg/namesN.txb); text.anm's scripts move them, as on
 * PC. Draw2D's sprites (the banners, the portraits) are in screen coordinates; Draw3D's (the titles) in
 * the game region's, moved by the shake.
 */
#include <stdio.h>
#include "types.h"
#include "fs.h"
#include "anm.h"
#include "gm.h"
#include "host.h"
#include "fx.h"
#include "hud.h"
#include "banner.h"

#define TEXT        0x700   /* ANM_OFFSET_TEXT */
#define FRONT       0x600
#define FACE_PLAYER 0x4A0
#define FACE_STAGE  0x4A8

#define BANK_MAX    (24 * 1024)
#define N_BOMBS     64
#define N_STAGE     68
#define N_SONGS     69

/* four line slots below the dialogue's: 256 4bpp texels x 16 at (384, 320 + 16 k) */
#define SLOT_X      384
#define SLOT_Y      320
#define LINE_H      14
#define CLUT_X      448
#define CLUT_Y      258     /* the dialogue's two are at 256 and 257 */
#define TEXT_PAGE   ((SLOT_X / 64) | (256 / 256) << 4)

enum { S_BOMB, S_SPELL, S_STAGE, S_SONG };
enum { C_BOMB, C_SPELL, C_CYAN };

static u32 bank[BANK_MAX / 4];
static int bank_lines;
static int slot_line[4], slot_w[4];
static AnmVm name_vm[4], bomb_bg, spell_bg, bomb_face, spell_face;
static int stage_no, bomb_bar, spell_bar;   /* the bars' lengths, the PC's pixels */

static u16 c15(int r, int g, int b)
{
    return (u16)((r >> 3) | (g >> 3) << 5 | (b >> 3) << 10);
}

/* each colour twice: as the dialogue's (see tools/msgtext.py), and with every texel at 50% for a fade */
static void make_cluts(void)
{
    static int rgb[3][3] = {{0xF0, 0xF0, 0xFF}, {0xFF, 0xF0, 0xF0}, {0xE0, 0xFF, 0xFF}};
    static u16 cl[6][16];
    int k, i;
    u16 c;

    for (k = 0; k < 3; k++) {
        c = c15(rgb[k][0], rgb[k][1], rgb[k][2]);
        cl[2 * k][0] = 0;
        cl[2 * k][1] = c;
        cl[2 * k][2] = c | 0x8000;
        cl[2 * k][3] = 0x0421;
        cl[2 * k][4] = 0x8000;
        cl[2 * k][5] = c15(rgb[k][0] / 2, rgb[k][1] / 2, rgb[k][2] / 2);
        for (i = 0; i < 16; i++)
            cl[2 * k + 1][i] = i ? (u16)(cl[2 * k][i] | 0x8000) : 0;
        cl[2 * k + 1][3] = 0x8000;
    }
    upload(CLUT_X, CLUT_Y, 16, 6, (u32 *)cl);
}

static void set_slot(int k, int n)
{
    u32 *stage = anm_staging(4 + (k & 3));        /* each slot its own: uploaded at the frame's end */
    u8 *dst = (u8 *)stage, *src;
    u32 *e;
    int w, y, x, pitch;

    for (y = 0; y < 64 * LINE_H / 2; y++)
        stage[y] = 0;
    slot_line[k] = -1;
    slot_w[k] = 0;
    if (n >= 0 && n < bank_lines) {
        e = bank + 2 + n * 2;
        pitch = (int)(e[1] & 0xFFFF) / 2;
        w = (int)(e[1] & 0xFFFF);
        if (w > 256)
            w = 256;
        src = (u8 *)bank + e[0];
        for (y = 0; y < LINE_H; y++)
            for (x = 0; x < w / 2; x++)
                dst[y * 128 + x] = src[y * pitch + x];
        slot_line[k] = n;
        slot_w[k] = w;
    }
    upload_later(SLOT_X, SLOT_Y + 16 * k, 64, LINE_H, stage);
}

int banner_load(int stage)
{
    static char name[] = "msg/names0.txb";
    int n, k;

    name[9] = (char)('0' + stage);
    n = fs_load(name, bank, sizeof bank);
    bank_lines = n >= 8 && bank[0] == 0x30425854 ? (int)bank[1] : 0;     /* 'TXB0' */
    if (!bank_lines)
        printf("banner: no names in %s (%d)\n", name, n);
    if (anm_load("text", TEXT))
        return -1;
    make_cluts();
    for (k = 0; k < 4; k++) {
        anm_execute(&name_vm[k], 0);
        slot_line[k] = -1;
    }
    anm_execute(&bomb_face, 0);
    anm_execute(&spell_face, 0);
    stage_no = stage;
    set_slot(S_STAGE, N_STAGE);         /* ActualAddedCallback: the stage's title and its first song */
    anm_set_script(&name_vm[S_STAGE], TEXT + 0);
    banner_song(0);
    anm_set_script(&bomb_bg, FRONT + 23);
    anm_set_script(&spell_bg, FRONT + 24);
    return 0;
}

void banner_song(int k)                 /* MSG_MUSIC */
{
    set_slot(S_SONG, N_SONGS + (k & 1));
    anm_set_script(&name_vm[S_SONG], TEXT + 1);
}

/* the PC's bar: strlen * 15 / 2 + 16. Ours from the line's own width, at the PC's scale. */
static int bar_of(int k)
{
    return 2 * slot_w[k] + 16;
}

void banner_bomb(int shot, int face_sprite)     /* ShowBombNamePortrait */
{
    anm_set_script(&bomb_face, FACE_PLAYER + 1);
    if (anm_sprites[face_sprite])
        bomb_face.sprite = anm_sprites[face_sprite];
    set_slot(S_BOMB, N_BOMBS + (shot & 3));
    anm_set_script(&name_vm[S_BOMB], TEXT + 6);
    bomb_bar = bar_of(S_BOMB);
    hud_redraw();                       /* 1.02g's forceRedrawFrames */
}

void banner_spell(int sprite, int spell)        /* ShowSpellcard */
{
    anm_set_script(&spell_face, FACE_PLAYER + 3);
    if (anm_sprites[FACE_STAGE + sprite])
        spell_face.sprite = anm_sprites[FACE_STAGE + sprite];
    set_slot(S_SPELL, spell >= 0 && spell < 64 ? spell : -1);
    anm_set_script(&name_vm[S_SPELL], TEXT + 7);
    spell_bar = bar_of(S_SPELL);
}

void banner_end_bomb(void)              /* EndPlayerSpellcard: the name slides away */
{
    if (name_vm[S_BOMB].flags & VM_VISIBLE)
        name_vm[S_BOMB].interrupt = 1;
}

void banner_end_spell(void)             /* EndEnemySpellcard */
{
    if (name_vm[S_SPELL].flags & VM_VISIBLE)
        name_vm[S_SPELL].interrupt = 1;
}

void banner_update(void)
{
    int k;

    for (k = 0; k < 4; k++)
        anm_run(&name_vm[k]);
    anm_run(&bomb_face);
    anm_run(&spell_face);
}

/*
 * A line in slot k at a text.anm VM. The PC's texture is 256 x 16 about the VM's position (or from it,
 * top left), the text left, right or centred in it; ours is the line itself, 14 high, placed the same.
 * align: -1 left, 0 centre, 1 right. ox, oy: where the VM's coordinates start, 16.16 of the PC's.
 */
static void draw_line(int k, AnmVm *vm, int align, int color, s32 ox, s32 oy)
{
    s32 cx, cy, sx, sy, w, h, x0, y0;
    int a = (int)(vm->color >> 24), clut, flip;
    u32 *p;

    if (slot_line[k] < 0 || !(vm->flags & VM_VISIBLE) || a < 64)
        return;
    clut = CLUT_Y + 2 * color + (a < 192);
    sx = vm->sx;
    sy = fxmul(vm->sy, fx_cos((u32)vm->rot[0]));    /* the stage title's turn about X, flattened */
    flip = sy < 0;
    if (flip)
        sy = -sy;
    if (vm->flags & VM_ANCHOR_LEFT) {   /* the song: the texture's top left at the VM */
        cx = (ox + vm->pos[0]) / 2 + FX(64);
        cy = (oy + vm->pos[1]) / 2 + FX(4);
    } else {
        cx = (ox + vm->pos[0]) / 2;
        cy = (oy + vm->pos[1]) / 2;
    }
    w = slot_w[k] * sx;                 /* 16.16 */
    h = LINE_H * sy;
    x0 = align < 0 ? cx - 64 * sx : align > 0 ? cx + 64 * sx - w : cx - w / 2;
    y0 = cy - h / 2;
    x0 >>= 16;
    y0 >>= 16;
    w >>= 16;
    h >>= 16;
    if (w <= 0 || h <= 0)
        return;
    if (w == slot_w[k] && h == LINE_H && !flip) {
        p = prim(5);
        p[0] = 0xE1000000 | TEXT_PAGE | 1 << 10;
        p[1] = 0x67000000;                                  /* textured rectangle, semi, raw */
        p[2] = (u32)(y0 & 0xFFFF) << 16 | (u32)(x0 & 0xFFFF);
        p[3] = (u32)(CLUT_X / 16 | clut << 6) << 16 | (u32)(64 + 16 * k) << 8;
        p[4] = (u32)LINE_H << 16 | (u32)slot_w[k];
        return;
    }
    p = prim(9);                                            /* textured quad, semi, raw */
    p[0] = 0x2F000000;
    p[1] = (u32)(y0 & 0xFFFF) << 16 | (u32)(x0 & 0xFFFF);
    p[2] = (u32)(CLUT_X / 16 | clut << 6) << 16 | (u32)(64 + 16 * k + (flip ? LINE_H : 0)) << 8;
    p[3] = (u32)(y0 & 0xFFFF) << 16 | (u32)((x0 + w) & 0xFFFF);
    p[4] = (u32)(TEXT_PAGE | 1 << 5) << 16 | (u32)(64 + 16 * k + (flip ? LINE_H : 0)) << 8 | (u32)slot_w[k];
    p[5] = (u32)((y0 + h) & 0xFFFF) << 16 | (u32)(x0 & 0xFFFF);
    p[6] = (u32)(64 + 16 * k + (flip ? 0 : LINE_H)) << 8;
    p[7] = (u32)((y0 + h) & 0xFFFF) << 16 | (u32)((x0 + w) & 0xFFFF);
    p[8] = (u32)(64 + 16 * k + (flip ? 0 : LINE_H)) << 8 | (u32)slot_w[k];
}

/* a name's bar behind it (front.anm 23 and 24): the PC's sum, in screen coordinates */
static void draw_bar(AnmVm *bg, AnmVm *name, int bar, int right)
{
    bg->pos[0] = name->pos[0] + (right ? FX(128) - FX(bar) * 16 / 15 / 2 : FX(bar) * 16 / 15 / 2 - FX(128 + 16));
    bg->pos[1] = name->pos[1];
    bg->sx = FX(bar) / 14;
    anm_draw_2d(bg);
}

/* DrawStageElements: in the field's clip */
void banner_draw(void)
{
    static char stage_text[] = "STAGE 0";
    AnmVm *vm = &name_vm[S_STAGE];
    u32 *p;

    if (vm->flags & VM_VISIBLE) {
        draw_line(S_STAGE, vm, 0, C_CYAN, region_x, region_y);
        stage_text[6] = (char)('0' + stage_no);
        hud_print(stage_no < 6 ? 168 : 136, 198, stage_no < 6 ? stage_text : stage_no == 6 ? "FINAL STAGE" : "EXTRA STAGE",
                  (vm->color & 0xFF000000) | 0xFFFF40);
    }
    draw_line(S_SONG, &name_vm[S_SONG], 1, C_CYAN, region_x, region_y);
    if (bomb_face.flags & VM_VISIBLE)
        anm_draw_2d(&bomb_face);
    if (spell_face.flags & VM_VISIBLE)
        anm_draw_2d(&spell_face);
    if (name_vm[S_BOMB].flags & VM_VISIBLE && slot_line[S_BOMB] >= 0) {
        draw_bar(&bomb_bg, &name_vm[S_BOMB], bomb_bar, 0);
        draw_line(S_BOMB, &name_vm[S_BOMB], -1, C_BOMB, 0, 0);
    }
    if (name_vm[S_SPELL].flags & VM_VISIBLE && slot_line[S_SPELL] >= 0) {
        draw_bar(&spell_bg, &name_vm[S_SPELL], spell_bar, 1);
        draw_line(S_SPELL, &name_vm[S_SPELL], 1, C_SPELL, 0, 0);
    }
    p = prim(1);
    p[0] = 0xE6000000;
    anm_page = 0xFFFFFFFF;              /* the next sprite sets its own page */
}
