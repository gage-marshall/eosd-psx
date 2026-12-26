/*
 * Sprite animation: loading sheets into VRAM, running their scripts (the decomp's AnmManager::RunAnm,
 * in fixed point) and drawing sprites at half scale.
 *
 * VRAM: the SDK's framebuffers take x 0-319, y 0-479, and its font x 640. The backdrop (16bpp, 320x240)
 * goes at (320, 0). Sheets (8bpp, up to 256x256 texels) go in the texture pages at x 768 and 896,
 * y 0 and 256, each page split in a left and a right half (u 0-127, 128-255) filled top down. CLUTs take
 * rows 480-511 in four columns (x 0, 256, 512 and 768, below the lower pages' 224 rows): sheets from the
 * first row on, tinted copies (colour op add) from the last row back. The dialogue's text lines and their CLUTs sit at (384, 256) (msg.c).
 *
 * Alpha: a sprite drawn normally is opaque at alpha 192 and up, at 50% (its fade CLUT) from 64, and not
 * drawn below that; additive sprites scale their vertex colour by alpha, which is exact.
 */
#include "fs.h"
#include "anm.h"
#include "rng.h"

#define BD_X        320
#define BD_PAGE0    ((BD_X / 64) | 2 << 7)              /* 16bpp, x 320-575 */
#define BD_PAGE1    (((BD_X + 256) / 64) | 2 << 7)      /* x 576-831 */

/* the fade pattern: an 8x8 4bpp texture at (320, 256), below the backdrop's ring and left of the text
   slots, and 16-entry CLUTs under it, four a row, CLUT n drawing the pattern's first n of 16 levels */
#define DITHER_X    320
#define DITHER_Y    256
#define DITHER_PAGE ((DITHER_X / 64) | (DITHER_Y / 256) << 4)     /* 4bpp */
#define DITHER_CLUT(n)  ((u16)((DITHER_X + 16 * ((n) & 3)) / 16 | (DITHER_Y + 8 + ((n) >> 2)) << 6))

#define CLUT_ROWS   128
#define TINT_ROWS   16

#define LOADBUF     (150 * 1024)            /* a backdrop's 240 rows exactly; sheets are 36 KB at most */
#define ARENA       (192 * 1024)

struct AnmSheet {
    int nspr, nclut;
    AnmSprite *spr;
    u16 *cluts;             /* every CLUT, in RAM too: tinted copies are made from them */
    u8 *alpha;              /* each palette entry's alpha (256 a palette), or 0: for additive tints */
    int clut_row;           /* its first CLUT row */
    int wrap;               /* its scripts scroll the texture: placed at a multiple of its size */
};

AnmSprite *anm_sprites[ANM_SPRITES];
u8 *anm_scripts[ANM_SCRIPTS];
static s16 script_offset[ANM_SCRIPTS];

static u32 loadbuf[LOADBUF / 4];

/* staging for text lines uploaded at the frame's end (upload_later): the load buffer's tail, idle in
   play. 8 of 448 words (a 256 x 14 4bpp line); a sheet loaded the same frame would spoil one */
u32 *anm_staging(int k)
{
    return loadbuf + LOADBUF / 4 - 448 * ((k & 7) + 1);
}
static u32 arena[ARENA / 4];
static u32 arena_used;

/* the sheets' texture pages, 8bpp, filled in this order. The 5th and 6th sit under the dialogue's text
   slots and stop above the CLUT rows at y 480. The 7th and 8th share VRAM with the backdrop (x 320-639):
   only the game, with no backdrop, gets that far. */
#define NPAGES  8
static struct { s16 x, y, h; } pages[NPAGES] = {
    { 768, 0, 256 }, { 896, 0, 256 }, { 768, 256, 224 }, { 896, 256, 224 }, { 512, 256, 224 }, { 640, 256, 224 },
    { 640, 0, 256 }, { 512, 0, 240 }
};
static u16 page_fill[NPAGES][2];
static int clut_used;

static struct { u16 src; u16 clut; u32 rgb; } tints[TINT_ROWS];
static int tint_count, tint_next;

u32 anm_page;                       /* the texture page and blend bits the list has set */
#define cur_page anm_page
#define tint anm_tint

#define U16AT(p, o) (*(u16 *)((u8 *)(p) + (o)))
#define U32AT(p, o) (*(u32 *)((u8 *)(p) + (o)))

static void *alloc(u32 n)
{
    void *p;

    n = (n + 3) & ~3;
    if (arena_used + n > ARENA)
        return 0;
    p = (u8 *)arena + arena_used;
    arena_used += n;
    return p;
}

static void copy(void *dst, void *src, u32 n)
{
    u8 *d = dst, *s = src;

    while (n--)
        *d++ = *s++;
}

static void path(char *out, char *dir, char *name, char *ext)
{
    while (*dir)
        *out++ = *dir++;
    while (*name)
        *out++ = *name++;
    while (*ext)
        *out++ = *ext++;
    *out = 0;
}

static int clut_x(int row) { return row / 32 * 256; }
static int clut_y(int row) { return 480 + row % 32; }
static u16 clut_field(int row) { return (u16)(clut_x(row) / 16 | clut_y(row) << 6); }

void anm_init(void)
{
    static u8 bayer[8][8] = {
        { 0, 32, 8, 40, 2, 34, 10, 42 }, { 48, 16, 56, 24, 50, 18, 58, 26 },
        { 12, 44, 4, 36, 14, 46, 6, 38 }, { 60, 28, 52, 20, 62, 30, 54, 22 },
        { 3, 35, 11, 43, 1, 33, 9, 41 }, { 51, 19, 59, 27, 49, 17, 57, 25 },
        { 15, 47, 7, 39, 13, 45, 5, 37 }, { 63, 31, 55, 23, 61, 29, 53, 21 }
    };
    static u16 tex[8][4];               /* 8x8 at 4bpp, padded to 16 texels a row for the upload */
    static u16 cluts[256];
    int x, y, n, i;

    for (y = 0; y < 8; y++)
        for (x = 0; x < 8; x++)
            tex[y][x / 4] |= (u16)((bayer[y][x] / 4) << (x % 4 * 4));
    upload(DITHER_X, DITHER_Y, 4, 8, (u32 *)tex);
    for (n = 0; n < 16; n++)            /* CLUT n: levels below n marked (black, STP), the rest clear */
        for (i = 0; i < 16; i++)
            cluts[16 * n + i] = (u16)(i < n ? 0x8000 : 0);
    upload(DITHER_X, DITHER_Y + 8, 64, 4, (u32 *)cluts);
    anm_unload_all();
}

void anm_unload_all(void)
{
    int i;

    for (i = 0; i < ANM_SPRITES; i++)
        anm_sprites[i] = 0;
    for (i = 0; i < ANM_SCRIPTS; i++) {
        anm_scripts[i] = 0;
        script_offset[i] = 0;
    }
    for (i = 0; i < NPAGES; i++)
        page_fill[i][0] = page_fill[i][1] = 0;
    arena_used = 0;
    clut_used = 0;
    tint_count = tint_next = 0;
}

/* A place for a texture of w x h texels: its page, and the u and v it starts at there. */
static int place(int w, int h, int align, int *page, int *u0, int *v0)
{
    int i, half, y;

    for (i = 0; i < NPAGES; i++) {
        if (w <= 128) {
            for (half = 0; half < 2; half++) {
                y = (page_fill[i][half] + align - 1) / align * align;
                if (y + h <= pages[i].h) {
                    *page = i;
                    *u0 = half * 128;
                    *v0 = y;
                    page_fill[i][half] = y + h;
                    return 0;
                }
            }
        } else {
            y = page_fill[i][0] > page_fill[i][1] ? page_fill[i][0] : page_fill[i][1];
            y = (y + align - 1) / align * align;
            if (y + h <= pages[i].h) {
                *page = i;
                *u0 = 0;
                *v0 = y;
                page_fill[i][0] = page_fill[i][1] = y + h;
                return 0;
            }
        }
    }
    return -1;
}

int anm_load(char *name, int id_offset)
{
    char file[48];
    int n, i, nspr, nscr, tw, th, nclut, page, u0, v0, row, id, target;
    u32 o_spr, o_clut, o_tex, o_scr, blen;
    AnmSheet *sh;
    u8 *rec, *blob;
    u16 tpage;

    path(file, "anm/", name, ".spt");
    upload_flush();                     /* text lines staged in loadbuf's tail */
    n = fs_load(file, loadbuf, LOADBUF);
    if (n < 48 || loadbuf[0] != 0x31545053 || U16AT(loadbuf, 4) != 2) {   /* 'SPT1', version 2 */
        printf("anm: can't load %s (%d)\n", file, n);
        return -1;
    }
    if (U16AT(loadbuf, 6) & 2) {
        printf("anm: %s is not an 8bpp sheet\n", file);
        return -1;
    }
    target = U16AT(loadbuf, 6) & 1;     /* a render target (text.anm): scripts and sprite sizes, no texture */
    nspr = U16AT(loadbuf, 8);
    nscr = U16AT(loadbuf, 10);
    tw = U16AT(loadbuf, 12);
    th = U16AT(loadbuf, 14);
    nclut = U16AT(loadbuf, 16);
    o_spr = U32AT(loadbuf, 24);
    o_clut = U32AT(loadbuf, 28);
    o_tex = U32AT(loadbuf, 32);
    o_scr = U32AT(loadbuf, 36);
    blen = U32AT(loadbuf, 40);

    if (target)
        page = u0 = v0 = nclut = 0;
    else if (place(tw, th, U16AT(loadbuf, 6) & 8 ? th : 1, &page, &u0, &v0)) {
        printf("anm: no room in VRAM for %s (%dx%d)\n", file, tw, th);
        return -1;
    }
    if (nclut && clut_x(clut_used) != clut_x(clut_used + nclut - 1))    /* a sheet's CLUTs stay in one column */
        clut_used = (clut_used / 32 + 1) * 32;
    if (clut_used + nclut > CLUT_ROWS - TINT_ROWS) {
        printf("anm: no room for %s's CLUTs\n", file);
        return -1;
    }
    row = clut_used;
    clut_used += nclut;

    sh = alloc(sizeof *sh);
    sh->spr = alloc(nspr * sizeof(AnmSprite));
    sh->cluts = alloc(nclut * 512);
    blob = alloc(nscr * 8 + blen);
    if (!blob) {
        printf("anm: out of memory loading %s\n", file);
        return -1;
    }
    sh->nspr = nspr;
    sh->nclut = nclut;
    sh->clut_row = row;
    sh->wrap = (U16AT(loadbuf, 6) & 8) != 0;

    if (!target)
        upload(pages[page].x + u0 / 2, pages[page].y + v0, tw / 2, th, (u32 *)((u8 *)loadbuf + o_tex));
    for (i = 0; i < nclut; i++)
        upload(clut_x(row + i), clut_y(row + i), 256, 1, (u32 *)((u8 *)loadbuf + o_clut + 512 * i));
    copy(sh->cluts, (u8 *)loadbuf + o_clut, nclut * 512);
    copy(blob, (u8 *)loadbuf + o_scr, nscr * 8 + blen);
    sh->alpha = 0;
    if (U32AT(loadbuf, 44) && nclut) {          /* 256 alphas a palette, a palette every 3 CLUTs */
        sh->alpha = alloc(nclut / 3 * 256);
        if (sh->alpha)
            copy(sh->alpha, (u8 *)loadbuf + U32AT(loadbuf, 44), nclut / 3 * 256);
    }

    tpage = (u16)(pages[page].x / 64 | pages[page].y / 256 << 4 | 1 << 7);
    for (i = 0; i < nspr; i++) {
        AnmSprite *s = &sh->spr[i];

        rec = (u8 *)loadbuf + o_spr + 16 * i;
        s->sheet = sh;
        s->pw = U16AT(rec, 6);
        s->ph = U16AT(rec, 8);
        s->u = (u8)(rec[10] + u0);
        s->v = (u8)(rec[11] + v0);
        s->w = rec[12];
        s->h = rec[13];
        s->pal = U16AT(rec, 14);
        s->clut = clut_field(row + 3 * s->pal);
        s->tpage = tpage;
        s->tex_rect = (u32)s->clut << 16 | s->v << 8 | s->u;
        s->size_rect = (u32)s->h << 16 | s->w;
        s->tex_q1 = (u32)tpage << 16 | s->v << 8 | (s->u + s->w > 255 ? 255 : s->u + s->w);
        s->tex_q2 = (u32)(s->v + s->h > 255 ? 255 : s->v + s->h) << 8 | s->u;
        s->tex_q3 = (s->tex_q2 & 0xFF00) | (s->tex_q1 & 0xFF);
        s->off_rect = -(s32)(s->h / 2) * 65536 - s->w / 2;
        id = U16AT(rec, 0) + id_offset;
        if (id < ANM_SPRITES)
            anm_sprites[id] = s;
    }
    for (i = 0; i < nscr; i++) {
        id = U32AT(blob, 8 * i) + id_offset;
        if (id < ANM_SCRIPTS) {
            anm_scripts[id] = blob + nscr * 8 + U32AT(blob, 8 * i + 4);
            script_offset[id] = (s16)id_offset;
        }
    }
    return 0;
}

/* The backdrop's VRAM is a ring of 256 rows: image row r at VRAM row r & 255, drawn from v = the view's
   top row & 255, which the GPU wraps. A backdrop taller than 240 rows (the staff roll's) shows its
   bottom 240 first and keeps the rows above in the load buffer, idle then, to upload as it scrolls up. */
static int bd_h = 240, bd_loaded, bd_view;

static void bd_rows(int r0, int n, u32 *src)            /* image rows r0.. into the ring */
{
    int k;

    while (n > 0) {
        k = 256 - (r0 & 255);
        if (k > n)
            k = n;
        upload(BD_X, r0 & 255, 320, k, src);
        src += 160 * k;
        r0 += k;
        n -= k;
    }
}

int anm_load_backdrop(char *name)
{
    char file[48];
    int fd, n, h, extra;

    path(file, "bd/", name, ".bd");
    upload_flush();
    fd = fs_open(file);
    n = fd < 0 ? -1 : fs_read(fd, loadbuf, 8);
    h = U16AT(loadbuf, 6);
    extra = h - 240;
    if (n != 8 || loadbuf[0] != 0x31444B42 || U16AT(loadbuf, 4) != 320 || extra < 0 ||
        640 * extra > LOADBUF - 448 * 4 * 8) {
        printf("anm: can't load %s (%d)\n", file, n);       /* 'BKD1', 320 wide, 240 to 473 high */
        if (fd >= 0)
            fs_close(fd);
        return -1;
    }
    fs_seek(fd, 8 + 640 * extra);               /* the bottom 240 rows, shown first */
    n = fs_read(fd, loadbuf, 640 * 240);
    if (n == 640 * 240)
        bd_rows(extra, 240, loadbuf);
    if (extra) {                                            /* the rows above, kept */
        fs_seek(fd, 8);
        n = fs_read(fd, loadbuf, 640 * extra) == 640 * extra ? n : -1;
    }
    fs_close(fd);
    bd_h = h;
    bd_loaded = bd_view = extra;
    if (n != 640 * 240) {
        printf("anm: %s is short\n", file);
        return -1;
    }
    return 0;
}

/* a tall backdrop's view: its top row, the rows coming into view uploaded at the frame's end */
void anm_backdrop_view(int top)
{
    int k = 0;

    if (top < 0)
        top = 0;
    if (top > bd_h - 240)
        top = bd_h - 240;
    while (bd_loaded > top && k++ < 4) {
        bd_loaded--;
        upload_later(BD_X, bd_loaded & 255, 320, 1, loadbuf + 160 * bd_loaded);
    }
    bd_view = top < bd_loaded ? bd_loaded : top;
}

/* ---- scripts --------------------------------------------------------------------------------------- */

#define INS_TIME(p)     (*(s16 *)(p))
#define INS_OP(p)       ((p)[2])
#define INS_NEXT(p)     ((p) + 4 + (p)[3])
#define ARG(i)          (((s32 *)(ins + 4))[i])

int anm_set_sprite(AnmVm *vm, int id)
{
    if (id < 0 || id >= ANM_SPRITES || !anm_sprites[id])
        return -1;
    vm->sprite_id = (s16)id;
    vm->sprite = anm_sprites[id];
    return 0;
}

static void vm_initialize(AnmVm *vm)
{
    int i;

    vm->uvx = vm->uvy = 0;
    vm->sfx = vm->sfy = 0;
    for (i = 0; i < 3; i++)
        vm->rot[i] = vm->rotvel[i] = 0;
    vm->sx = vm->sy = FX(1);
    vm->dscale = 0;
    vm->dcolor = 0;
    vm->color = 0xFFFFFFFF;
    vm->flags = VM_VISIBLE | VM_VISIBLE_OVR;
    vm->autorotate = 0;
    vm->interrupt = 0;
    vm->dpos = 0;
    vm->time = 0;
}

void anm_execute(AnmVm *vm, u8 *script)
{
    vm_initialize(vm);
    vm->script = vm->ip = script;
    vm->time = 0;
    vm->flags &= ~VM_VISIBLE;
    if (script)
        anm_run(vm);
}

void anm_set_script(AnmVm *vm, int id)
{
    int i;

    vm->script_id = (s16)id;
    for (i = 0; i < 3; i++)
        vm->pos[i] = vm->offset[i] = 0;
    anm_execute(vm, anm_scripts[id]);
}

/* a * f / 65536 for f in 0..65536, without overflow */
static s32 mulfrac(s32 a, s32 f)
{
    s32 hi = a >> 16;
    u32 lo = (u32)a & 0xFFFF;

    return hi * f + (s32)((lo * (u32)f) >> 16);
}

int anm_run(AnmVm *vm)
{
    u8 *ins, *next;
    s32 *dst, f, g;
    int i, c0, c1, c;
    u32 col;

    if (!vm->ip)
        return 0;
    if (vm->interrupt)
        goto run_interrupt;

    while (ins = vm->ip, INS_TIME(ins) <= vm->time) {
        switch (INS_OP(ins)) {
        case 0:                                     /* delete */
            vm->flags &= ~VM_VISIBLE;
            /* fall through */
        case 15:                                    /* static */
            vm->ip = 0;
            return 0;
        case 1:                                     /* sprite */
            vm->flags |= VM_VISIBLE;
            anm_set_sprite(vm, ARG(0) + script_offset[vm->script_id]);
            vm->last_sprite_time = vm->time;
            break;
        case 16:                                    /* random sprite */
            vm->flags |= VM_VISIBLE;
            anm_set_sprite(vm, ARG(0) + rng_u16_range((u32)ARG(1)) + script_offset[vm->script_id]);
            vm->last_sprite_time = vm->time;
            break;
        case 2:                                     /* scale */
            vm->sx = ARG(0);
            vm->sy = ARG(1);
            break;
        case 3:                                     /* alpha */
            vm->color = (vm->color & 0x00FFFFFF) | (u32)(ARG(0) & 0xFF) << 24;
            break;
        case 4:                                     /* colour */
            vm->color = (vm->color & 0xFF000000) | ((u32)ARG(0) & 0x00FFFFFF);
            break;
        case 5:                                     /* jump */
            vm->ip = vm->script + ARG(0);
            vm->time = INS_TIME(vm->ip);
            continue;
        case 7:                                     /* flip x */
            vm->flags ^= VM_FLIP_X;
            vm->sx = -vm->sx;
            break;
        case 25:                                    /* position mode */
            vm->flags = (u16)((vm->flags & ~VM_POS_OFFSET) | (ARG(0) & 1 ? VM_POS_OFFSET : 0));
            break;
        case 8:                                     /* flip y */
            vm->flags ^= VM_FLIP_Y;
            vm->sy = -vm->sy;
            break;
        case 9:                                     /* rotation */
            vm->rot[0] = ARG(0);
            vm->rot[1] = ARG(1);
            vm->rot[2] = ARG(2);
            break;
        case 10:                                    /* rotation speed */
            vm->rotvel[0] = ARG(0);
            vm->rotvel[1] = ARG(1);
            vm->rotvel[2] = ARG(2);
            break;
        case 11:                                    /* scale speed */
            vm->sfx = ARG(0);
            vm->sfy = ARG(1);
            vm->dscale = 0;
            break;
        case 30:                                    /* scale, interpolated */
            vm->sfx = ARG(0);
            vm->sfy = ARG(1);
            vm->dscale = *(u16 *)(ins + 12);
            vm->tscale = 0;
            vm->six = vm->sx;
            vm->siy = vm->sy;
            break;
        case 12:                                    /* alpha, interpolated */
            vm->color0 = vm->color;
            vm->color1 = (vm->color & 0x00FFFFFF) | (u32)(ARG(0) & 0xFF) << 24;
            vm->dcolor = (s16)ARG(1);
            vm->tcolor = 0;
            break;
        case 13:
            vm->flags |= VM_ADDITIVE;
            break;
        case 14:
            vm->flags &= ~VM_ADDITIVE;
            break;
        case 17:                                    /* move */
            dst = vm->flags & VM_POS_OFFSET ? vm->offset : vm->pos;
            dst[0] = ARG(0);
            dst[1] = ARG(1);
            dst[2] = ARG(2);
            break;
        case 20:                                    /* move, decelerating fast */
            vm->flags = (u16)((vm->flags & ~VM_INTERP_MASK) | 2 << VM_INTERP_SHIFT);
            goto move_interp;
        case 19:                                    /* move, decelerating */
            vm->flags = (u16)((vm->flags & ~VM_INTERP_MASK) | 1 << VM_INTERP_SHIFT);
            goto move_interp;
        case 18:                                    /* move, linear */
            vm->flags &= ~VM_INTERP_MASK;
        move_interp:
            dst = vm->flags & VM_POS_OFFSET ? vm->offset : vm->pos;
            for (i = 0; i < 3; i++) {
                vm->p0[i] = dst[i];
                vm->p1[i] = ARG(i);
            }
            vm->dpos = (s16)ARG(3);
            vm->tpos = 0;
            break;
        case 24:                                    /* halt, invisible */
            vm->flags &= ~VM_VISIBLE;
            /* fall through */
        case 21:                                    /* halt: wait for an interrupt */
            if (!vm->interrupt) {
                vm->flags |= VM_STOPPED;
                vm->time--;                         /* time doesn't advance while halted */
                goto done;
            }
        run_interrupt:
            next = 0;
            ins = vm->script;
            while ((INS_OP(ins) != 22 || vm->interrupt != ARG(0)) && INS_OP(ins) != 0 && INS_OP(ins) != 15) {
                if (INS_OP(ins) == 22 && ARG(0) == -1)
                    next = ins;
                ins = INS_NEXT(ins);
            }
            vm->interrupt = 0;
            vm->flags &= ~VM_STOPPED;
            if (INS_OP(ins) != 22) {
                if (!next) {
                    vm->time--;
                    goto done;
                }
                ins = next;
            }
            ins = INS_NEXT(ins);
            vm->ip = ins;
            vm->time = INS_TIME(ins);
            vm->flags |= VM_VISIBLE;
            continue;
        case 29:                                    /* visible */
            vm->flags = (u16)((vm->flags & ~VM_VISIBLE) | (ARG(0) & 1));
            break;
        case 23:                                    /* anchor top left */
            vm->flags |= VM_ANCHOR_LEFT | VM_ANCHOR_TOP;
            break;
        case 26:
            vm->autorotate = (s16)ARG(0);
            break;
        case 27:                                    /* scroll x */
            vm->uvx += ARG(0);
            if (vm->uvx >= FX(1))
                vm->uvx -= FX(1);
            else if (vm->uvx < 0)
                vm->uvx += FX(1);
            break;
        case 28:                                    /* scroll y */
            vm->uvy += ARG(0);
            if (vm->uvy >= FX(1))
                vm->uvy -= FX(1);
            else if (vm->uvy < 0)
                vm->uvy += FX(1);
            break;
        case 31:
            vm->flags = (u16)((vm->flags & ~VM_NO_ZWRITE) | (ARG(0) & 1 ? VM_NO_ZWRITE : 0));
            break;
        default:                                    /* nop, interrupt label */
            break;
        }
        vm->ip = INS_NEXT(ins);
    }

done:
    vm->rot[0] += vm->rotvel[0];                    /* binary angles wrap by themselves */
    vm->rot[1] += vm->rotvel[1];
    vm->rot[2] += vm->rotvel[2];

    if (vm->dscale > 0) {
        vm->tscale++;
        if (vm->tscale >= vm->dscale) {
            vm->sy = vm->sfy;
            vm->sx = vm->sfx;
            vm->dscale = 0;
            vm->sfx = vm->sfy = 0;
        } else {
            f = (vm->tscale << 16) / vm->dscale;
            vm->sx = vm->six + mulfrac(vm->sfx - vm->six, f);
            vm->sy = vm->siy + mulfrac(vm->sfy - vm->siy, f);
        }
        if (vm->flags & VM_FLIP_X)
            vm->sx = -vm->sx;
        if (vm->flags & VM_FLIP_Y)
            vm->sy = -vm->sy;
    } else {
        vm->sy += vm->sfy;
        vm->sx += vm->sfx;
    }

    if (vm->dcolor > 0) {
        vm->tcolor++;
        f = vm->tcolor >= vm->dcolor ? 65536 : (vm->tcolor << 16) / vm->dcolor;
        col = 0;
        for (i = 0; i < 32; i += 8) {
            c0 = (int)(vm->color0 >> i & 0xFF);
            c1 = (int)(vm->color1 >> i & 0xFF);
            c = c0 + (((c1 - c0) * f) >> 16);
            if (c < 0)
                c = 0;
            if (c > 255)
                c = 255;
            col |= (u32)c << i;
        }
        vm->color = col;
        if (vm->tcolor >= vm->dcolor)
            vm->dcolor = 0;
    }

    if (vm->dpos) {
        f = vm->tpos >= vm->dpos ? 65536 : (vm->tpos << 16) / vm->dpos;
        switch ((vm->flags & VM_INTERP_MASK) >> VM_INTERP_SHIFT) {
        case 1:                                     /* 1 - (1 - t)^2, in 14 bits */
            g = (65536 - f) >> 2;
            g = (g * g) >> 14;
            f = 65536 - (g << 2);
            break;
        case 2:                                     /* 1 - (1 - t)^4 */
            g = (65536 - f) >> 2;
            g = (g * g) >> 14;
            g = (g * g) >> 14;
            f = 65536 - (g << 2);
            break;
        }
        dst = vm->flags & VM_POS_OFFSET ? vm->offset : vm->pos;
        for (i = 0; i < 3; i++)
            dst[i] = vm->p0[i] + mulfrac(vm->p1[i] - vm->p0[i], f);
        if (vm->tpos >= vm->dpos)
            vm->dpos = 0;
        vm->tpos++;
    }
    vm->time++;
    return 1;
}

/* ---- drawing --------------------------------------------------------------------------------------- */

#define XY(x, y)    ((u32)(y) << 16 | ((u32)(x) & 0xFFFF))

int anm_tint_uploads, anm_fast, anm_slow;

void anm_frame_begin(void)
{
    anm_tint_uploads = anm_fast = anm_slow = 0;
    cur_page = 0xFFFFFFFF;
}

/* prim, but a full packet buffer gets a scratch primitive (never drawn) instead of a null pointer */
static u32 *pr(int words)
{
    static u32 scratch[16];
    u32 *p = prim(words);

    return p ? p : scratch;
}

static void set_page(u32 bits)
{
    u32 *p;

    if (bits != cur_page) {
        p = pr(1);
        p[0] = 0xE1000000 | bits | 1 << 10;         /* no dither; drawing to the display area allowed */
        cur_page = bits;
    }
}

/* A CLUT row like src (sheet palette p, variant v) with rgb added to every colour: the PC's colour op
   add. Made on first use and kept, a few at a time. */
u16 anm_tint(AnmSprite *s, int variant, u32 rgb)
{
    static u16 row[256];
    AnmSheet *sh = s->sheet;
    u16 src = (u16)(s->clut + 64 * variant), *in;
    int i, r, g, b, t;
    u32 e;

    for (i = 0; i < tint_count; i++)
        if (tints[i].src == src && tints[i].rgb == rgb)
            return tints[i].clut;
    in = sh->cluts + 256 * (3 * s->pal + variant);
    r = (int)(rgb >> 19 & 31);
    g = (int)(rgb >> 11 & 31);
    b = (int)(rgb >> 3 & 31);
    for (i = 0; i < 256; i++) {
        e = in[i];
        if (e) {
            /* the additive variant is premultiplied: (texel + rgb) * alpha = its entry + rgb * alpha */
            int k = variant == 1 && sh->alpha ? sh->alpha[256 * s->pal + i] : 255;
            int er = (int)(e & 31) + r * k / 255, eg = (int)(e >> 5 & 31) + g * k / 255;
            int eb = (int)(e >> 10 & 31) + b * k / 255;
            e = (e & 0x8000) | (u32)(er > 31 ? 31 : er) | (u32)(eg > 31 ? 31 : eg) << 5 |
                (u32)(eb > 31 ? 31 : eb) << 10;
        }
        row[i] = (u16)e;
    }
    anm_tint_uploads++;
    t = tint_next;
    tint_next = (tint_next + 1) % TINT_ROWS;
    if (tint_count < TINT_ROWS)
        tint_count++;
    upload(clut_x(CLUT_ROWS - 1 - t), clut_y(CLUT_ROWS - 1 - t), 256, 1, (u32 *)row);
    tints[t].src = src;
    tints[t].rgb = rgb;
    tints[t].clut = clut_field(CLUT_ROWS - 1 - t);
    return tints[t].clut;
}

static void rect_prim(int x, int y, AnmSprite *s, u16 clut, u32 vcol, u32 abr)
{
    u32 *p;

    set_page(s->tpage | abr << 5);
    p = pr(4);
    p[0] = 0x66000000 | vcol;                       /* textured rectangle, semi-transparent, modulated */
    p[1] = XY(x, y);
    p[2] = (u32)clut << 16 | s->v << 8 | s->u;
    p[3] = (u32)s->h << 16 | s->w;
}

/* corners: top left, top right, bottom left, bottom right */
static void quad_prim(int *xy, AnmSprite *s, u16 clut, u32 vcol, u32 abr)
{
    u32 *p, page = s->tpage | abr << 5;
    int u0 = s->u, v0 = s->v, u1 = s->u + s->w, v1 = s->v + s->h;

    if (u1 > 255)
        u1 = 255;
    if (v1 > 255)
        v1 = 255;
    p = pr(9);
    p[0] = 0x2E000000 | vcol;                       /* textured quad, semi-transparent, modulated */
    p[1] = XY(xy[0], xy[1]);
    p[2] = (u32)clut << 16 | v0 << 8 | u0;
    p[3] = XY(xy[2], xy[3]);
    p[4] = page << 16 | v0 << 8 | u1;
    p[5] = XY(xy[4], xy[5]);
    p[6] = v1 << 8 | u0;
    p[7] = XY(xy[6], xy[7]);
    p[8] = v1 << 8 | u1;
    cur_page = page;
}

/* a textured quad's 9 words at p, corners: top left, top right, bottom left, bottom right */
static void quad_words(u32 *p, int *xy, AnmSprite *s, u16 clut, u32 vcol, u32 abr)
{
    u32 page = s->tpage | abr << 5;
    int u0 = s->u, v0 = s->v, u1 = s->u + s->w, v1 = s->v + s->h;

    if (u1 > 255)
        u1 = 255;
    if (v1 > 255)
        v1 = 255;
    p[0] = 0x2E000000 | vcol;                       /* textured quad, semi-transparent, modulated */
    p[1] = XY(xy[0], xy[1]);
    p[2] = (u32)clut << 16 | v0 << 8 | u0;
    p[3] = XY(xy[2], xy[3]);
    p[4] = page << 16 | v0 << 8 | u1;
    p[5] = XY(xy[4], xy[5]);
    p[6] = v1 << 8 | u0;
    p[7] = XY(xy[6], xy[7]);
    p[8] = v1 << 8 | u1;
}

/* a textured rectangle's 5 words at p, its page first */
static void rect_words(u32 *p, int x, int y, AnmSprite *s, u16 clut, u32 vcol, u32 abr)
{
    p[0] = 0xE1000000 | s->tpage | abr << 5 | 1 << 10;
    p[1] = 0x66000000 | vcol;                       /* textured rectangle, semi-transparent, modulated */
    p[2] = XY(x, y);
    p[3] = (u32)clut << 16 | s->v << 8 | s->u;
    p[4] = (u32)s->h << 16 | s->w;
}

/* a sprite pass in one node: optionally a mask mode first (mode + 1; 0 for none), then the primitive */
static void pass(int quad, int *xy, AnmSprite *s, u16 clut, u32 vcol, u32 abr, int mask)
{
    int k = mask ? 1 : 0;
    u32 *p = pr((quad ? 9 : 5) + k);

    if (k)
        p[0] = 0xE6000000 | (u32)(mask - 1);
    if (quad)
        quad_words(p + k, xy, s, clut, vcol, abr);
    else
        rect_words(p + k, xy[0], xy[1], s, clut, vcol, abr);
    cur_page = s->tpage | abr << 5;
}

/* dither_mask's commands, then the mask check on, as one node */
static u32 rest_window = 0xE2000000;   /* the texture window dither_node puts back: anm_draw_tiled's, or none */

static void dither_node(int x0, int y0, int x1, int y1, int n)
{
    u32 *p = pr(9);

    p[0] = 0xE6000001;                              /* set the mask bit */
    p[1] = 0xE2000000 | 31 | 31 << 5 | ((DITHER_Y & 255) / 8) << 15;    /* window: 8x8 at the pattern */
    p[2] = 0xE1000000 | DITHER_PAGE | 1 << 5 | 1 << 10;
    p[3] = 0x67000000;                              /* textured rectangle, semi-transparent, raw */
    p[4] = XY(x0, y0);
    p[5] = (u32)DITHER_CLUT(n) << 16 | (y0 & 255) << 8 | (x0 & 255);
    p[6] = (u32)(y1 - y0) << 16 | (u32)(x1 - x0);
    p[7] = rest_window;
    p[8] = 0xE6000002;                              /* check it */
    cur_page = DITHER_PAGE | 1 << 5;
}

static void mask_mode(u32 bits)                     /* GP0(E6): 1 sets the mask bit, 2 checks it */
{
    u32 *p = pr(1);

    p[0] = 0xE6000000 | bits;
}

/* Draw a VM's sprite at the rectangle or quad worked out by the callers. Additive sprites scale their
   colour by alpha, which is exact. A normal sprite is opaque from alpha 248 and hidden below 8; between
   them it mixes, pixel by pixel in an ordered pattern, two of the three ways the GPU can draw it: not at
   all, 50% (its fade CLUT) and opaque. Below 128, a share of the pixels gets the 50% sprite; from 128, a
   share gets the opaque one and the rest the 50% one. The mixed result averages to the right alpha
   (to 1/32), with no flicker. */
static void emit(AnmVm *vm, int quad, int *xy)
{
    AnmSprite *s = vm->sprite;
    u32 c = vm->color, a = c >> 24, r = c >> 16 & 255, g = c >> 8 & 255, b = c & 255, vcol, abr;
    u16 cl[3];
    int add = vm->flags & VM_COLOR_ADD, n = 0, i, x0, y0, x1, y1, v;

    if (vm->flags & VM_ADDITIVE || (vm->flags & VM_FAST_ALPHA && a < 128)) {
        abr = 1;
        cl[1] = add ? tint(s, 1, c & 0xFFFFFF) : (u16)(s->clut + 64);
        if (add)
            r = g = b = 255;
        r = (r * a * 257) >> 17;                    /* x / 255 * 128: 255 is the GPU's neutral 128 */
        g = (g * a * 257) >> 17;
        b = (b * a * 257) >> 17;
        vcol = b << 16 | g << 8 | r;
        if (quad)
            quad_prim(xy, s, cl[1], vcol, abr);
        else
            rect_prim(xy[0], xy[1], s, cl[1], vcol, abr);
        return;
    }
    if (a < 8)
        return;
    if (add)
        r = g = b = 255;
    r = (r * 257) >> 9;
    g = (g * 257) >> 9;
    b = (b * 257) >> 9;
    vcol = b << 16 | g << 8 | r;
    abr = 0;
    for (i = 0; i <= 2; i += 2)
        cl[i] = add ? tint(s, i, c & 0xFFFFFF) : (u16)(s->clut + 64 * i);

    if (a < 128)
        n = 16 - (int)((a + 4) >> 3);               /* pixels of 16 left out */
    else if (a < 248)
        n = (int)(((255 - a) * 16 + 63) / 127);     /* pixels of 16 at 50%, the rest opaque */
    if (n) {
        if (quad) {
            x0 = x1 = xy[0];
            y0 = y1 = xy[1];
            for (i = 2; i < 8; i += 2) {
                v = xy[i];
                if (v < x0) x0 = v;
                if (v > x1) x1 = v;
                v = xy[i + 1];
                if (v < y0) y0 = v;
                if (v > y1) y1 = v;
            }
        } else {
            x0 = xy[0];
            y0 = xy[1];
            x1 = x0 + s->w;
            y1 = y0 + s->h;
        }
        if (x1 - x0 > 1023 || y1 - y0 > 511)
            n = 0;                                  /* too big for one rectangle: drawn unmixed */
    }
    if (vm->flags & VM_SNAP_HALF && a >= 64 && a < 192)
        n = 16;                                     /* the plain 50% sprite: no pattern, no mask passes */
    /* each pass one node, the mask commands folded in: the GPU list's calls are the cost here */
    if (a < 128 || n >= 16) {                       /* the 50% sprite, on the pixels left unmarked */
        if (n && n < 16)
            dither_node(x0, y0, x1, y1, n);
        pass(quad, xy, s, cl[2], vcol, abr, 0);
        if (n && n < 16)
            mask_mode(0);
    } else {                                        /* opaque where unmarked, then 50% over it all */
        if (n)
            dither_node(x0, y0, x1, y1, n);
        pass(quad, xy, s, cl[0], vcol, abr, 0);
        if (n)
            pass(quad, xy, s, cl[2], vcol, abr, 1);     /* mask mode 0 first */
    }
}

#define RND(v)  (((v) + 0x8000) >> 16)              /* 16.16 to the nearest whole */

static int drawable(AnmVm *vm)
{
    return vm->sprite && (vm->flags & VM_VISIBLE) && (vm->flags & VM_VISIBLE_OVR) && vm->color != 0;
}

/* the playfield darkened, for the bombs: black at level of 255. The GPU can only halve what is there,
   so it goes in steps: none, 50% (one black 50/50 rectangle), 75% (two) */
void anm_darken(int level)
{
    int n = level < 64 ? 0 : level < 160 ? 1 : 2;
    u32 *p;

    set_page(0);                                    /* blend mode 0: (B + F) / 2, with F black */
    while (n-- > 0) {
        p = pr(3);
        p[0] = 0x62000000;                          /* flat rectangle, semi-transparent, black */
        p[1] = XY(16, 8);                           /* the game region, (32, 16) on the PC */
        p[2] = 224 << 16 | 192;
    }
}

void anm_draw_backdrop(int bright)
{
    u32 m = ((u32)bright * 257) >> 9, *p;

    set_page(BD_PAGE0);
    p = pr(4);
    p[0] = 0x64000000 | m << 16 | m << 8 | m;       /* textured rectangle, opaque, modulated */
    p[1] = XY(0, 0);
    p[2] = (u32)(bd_view & 255) << 8;
    p[3] = 240 << 16 | 256;
    set_page(BD_PAGE1);
    p = pr(4);
    p[0] = 0x64000000 | m << 16 | m << 8 | m;
    p[1] = XY(256, 0);
    p[2] = (u32)(bd_view & 255) << 8;
    p[3] = 240 << 16 | 64;
}

int anm_draw_2d(AnmVm *vm)
{
    AnmSprite *s = vm->sprite;
    s32 w2, h2, left, top;
    int xy[8];

    if (!drawable(vm))
        return -1;
    w2 = s->pw * vm->sx;                            /* PC width, 16.16 */
    h2 = s->ph * vm->sy;
    left = vm->flags & VM_ANCHOR_LEFT ? vm->pos[0] : vm->pos[0] - (w2 >> 1);
    top = vm->flags & VM_ANCHOR_TOP ? vm->pos[1] : vm->pos[1] - (h2 >> 1);
    xy[0] = xy[4] = RND(left) >> 1;
    xy[1] = xy[3] = RND(top) >> 1;
    if (vm->sx == FX(1) && vm->sy == FX(1)) {
        emit(vm, 0, xy);
        return 0;
    }
    xy[2] = xy[6] = RND(left + w2) >> 1;
    xy[5] = xy[7] = RND(top + h2) >> 1;
    emit(vm, 1, xy);
    return 0;
}

/* anm_draw_2d_rotated, with a short way for the commonest sprite: unrotated, unscaled, opaque, normal
   blend, white. The same rectangle as the long way, from the sprite's ready-made words. */
int anm_draw_fast(AnmVm *vm)
{
    AnmSprite *s = vm->sprite;
    u32 *p;

    if (vm->rot[2] || vm->sx != FX(1) || vm->sy != FX(1) || vm->color != 0xFFFFFFFF ||
        (vm->flags & (VM_VISIBLE | VM_VISIBLE_OVR | VM_ADDITIVE | VM_COLOR_ADD | VM_ANCHOR_LEFT |
                      VM_ANCHOR_TOP | VM_FAST_ALPHA)) != (VM_VISIBLE | VM_VISIBLE_OVR) || !s)
    {
        anm_slow++;
        return anm_draw_2d_rotated(vm);
    }
    anm_fast++;
    set_page(s->tpage);
    p = pr(4);
    p[0] = 0x66808080;                              /* textured rectangle, semi-transparent, modulated */
    p[1] = XY(RND(vm->pos[0] - ((s32)s->pw << 15)) >> 1, RND(vm->pos[1] - ((s32)s->ph << 15)) >> 1);
    p[2] = s->tex_rect;
    p[3] = s->size_rect;
    return 0;
}

/* a sprite's quad corners from its centre, in 16ths of a PSX pixel, as anm_draw_2d_rotated works them */
void anm_corners(AnmVm *vm, AnmCorners *c)
{
    AnmSprite *s = vm->sprite;
    s32 hw, hh, sn, cs, cx, cy;
    int i;

    c->rot = vm->rot[2];
    c->spr = s;
    c->sx = vm->sx;
    c->sy = vm->sy;
    hw = RND((s->pw * vm->sx) >> 1) * 8;
    hh = RND((s->ph * vm->sy) >> 1) * 8;
    sn = isin14(vm->rot[2]);
    cs = icos14(vm->rot[2]);
    cx = hw * cs, cy = hh * sn, sn = hw * sn, cs = hh * cs;    /* four products, not sixteen: the same sums */
    c->d[0] = (s16)((-cx - cy) >> 14);
    c->d[1] = (s16)((-cs + sn) >> 14);
    c->d[2] = (s16)((cx - cy) >> 14);
    c->d[3] = (s16)((-cs - sn) >> 14);
    c->d[4] = (s16)((-cx + cy) >> 14);
    c->d[5] = (s16)((cs + sn) >> 14);
    c->d[6] = (s16)((cx + cy) >> 14);
    c->d[7] = (s16)((cs - sn) >> 14);
}

/* A bullet's sprite as a quad from corners kept until it turns, scales or changes sprite. Two kinds come
   this way: opaque white (normal blend), and the spawn flares and fade-outs (VM_FAST_ALPHA, white, not
   opaque), drawn additively with their colour scaled by alpha: exact over black, a little bright over
   light backgrounds. Anything else, and unrotated
   unscaled sprites, go the other ways. */
int anm_draw_cached(AnmVm *vm, AnmCorners *c)
{
    AnmSprite *s = vm->sprite;
    s32 x, y, hw, hh, sn, cs, cx, cy;
    u32 *p, f = vm->flags, a = vm->color >> 24, vcol = 0x808080, t0, t1;
    int i;

    if (!s || (f & (VM_VISIBLE | VM_VISIBLE_OVR | VM_ADDITIVE | VM_COLOR_ADD | VM_ANCHOR_LEFT |
                    VM_ANCHOR_TOP)) != (VM_VISIBLE | VM_VISIBLE_OVR) || (vm->color & 0xFFFFFF) != 0xFFFFFF)
        return anm_draw_fast(vm);
    if (f & VM_FAST_ALPHA && a < 255) {
        if (!a)
            return -1;
        a = (a * 257) >> 9;                         /* x / 255 * 128 */
        vcol = a << 16 | a << 8 | a;
        t0 = s->tex_rect + (64 << 16);              /* the additive CLUT */
        t1 = s->tex_q1 | 1 << 21;                   /* blend mode 1: B + F */
    } else if (a != 255 || (vm->rot[2] == 0 && vm->sx == FX(1) && vm->sy == FX(1))) {
        return anm_draw_fast(vm);
    } else {
        t0 = s->tex_rect;
        t1 = s->tex_q1;                             /* carries the texture page: normal blend */
    }
    if (c->spr != s && c->spr && c->spr->pw == s->pw && c->spr->ph == s->ph)
        c->spr = s;                                 /* the corners are its size's: still good */
    if (c->rot != vm->rot[2] || c->spr != s || c->sx != vm->sx || c->sy != vm->sy)
        anm_corners(vm, c);
    x = RND(vm->pos[0]) * 8 + 8;
    y = RND(vm->pos[1]) * 8 + 8;
    p = pr(9);
    p[0] = 0x2E000000 | vcol;                       /* textured quad, semi-transparent, modulated */
    p[1] = XY((x + c->d[0]) >> 4, (y + c->d[1]) >> 4);
    p[2] = t0;
    p[3] = XY((x + c->d[2]) >> 4, (y + c->d[3]) >> 4);
    p[4] = t1;
    p[5] = XY((x + c->d[4]) >> 4, (y + c->d[5]) >> 4);
    p[6] = s->tex_q2;
    p[7] = XY((x + c->d[6]) >> 4, (y + c->d[7]) >> 4);
    p[8] = s->tex_q3;
    cur_page = t1 >> 16;
    return 0;
}

int anm_draw_2d_rotated(AnmVm *vm)
{
    AnmSprite *s = vm->sprite;
    s32 x, y, hw, hh, sn, cs, cx, cy, qc, qd;
    int xy[8];

    if (vm->rot[2] == 0)
        return anm_draw_2d(vm);
    if (!drawable(vm))
        return -1;
    /* in 16ths of a PSX pixel: PC pixels times 8 */
    x = RND(vm->pos[0]) * 8;
    y = RND(vm->pos[1]) * 8;
    hw = RND((s->pw * vm->sx) >> 1) * 8;
    hh = RND((s->ph * vm->sy) >> 1) * 8;
    if (vm->flags & VM_ANCHOR_LEFT)
        x += hw;
    if (vm->flags & VM_ANCHOR_TOP)
        y += hh;
    sn = isin14(vm->rot[2]);
    cs = icos14(vm->rot[2]);
    cx = hw * cs, cy = hh * sn, qc = hh * cs, qd = hw * sn;    /* four products, not sixteen: the same sums */
    xy[0] = (int)((((-cx - cy) >> 14) + x + 8) >> 4);
    xy[1] = (int)((((-qc + qd) >> 14) + y + 8) >> 4);
    xy[2] = (int)((((cx - cy) >> 14) + x + 8) >> 4);
    xy[3] = (int)((((-qc - qd) >> 14) + y + 8) >> 4);
    xy[4] = (int)((((-cx + cy) >> 14) + x + 8) >> 4);
    xy[5] = (int)((((qc + qd) >> 14) + y + 8) >> 4);
    xy[6] = (int)((((cx + cy) >> 14) + x + 8) >> 4);
    xy[7] = (int)((((qc - qd) >> 14) + y + 8) >> 4);
    emit(vm, 1, xy);
    return 0;
}

/* A sprite larger than its texture, repeating it (the spell card backgrounds: the converter packs one
   tile, the texels' size, and keeps the sprite's size). The tiles start the scroll's fraction of a tile
   up and left of the sprite's top left, and the caller's clip rectangle trims them to it. */
void anm_draw_tiled(AnmVm *vm)
{
    static AnmVm t;
    static AnmSprite ts;
    AnmSprite *s = vm->sprite;
    s32 tw, th, x0, y0, x1, y1, x, y;

    if (!s || !(vm->flags & VM_VISIBLE) || !(vm->flags & VM_VISIBLE_OVR))
        return;
    ts = *s;
    ts.pw = (s16)(s->w * 2);
    ts.ph = (s16)(s->h * 2);
    tw = fxmul(FX(ts.pw), vm->sx);
    th = fxmul(FX(ts.ph), vm->sy);
    if (tw <= 0 || th <= 0)
        return;
    x0 = vm->pos[0] - fxmul(vm->uvx, tw);
    y0 = vm->pos[1] - fxmul(vm->uvy, th);
    x1 = vm->pos[0] + fxmul(FX(s->pw), vm->sx);
    y1 = vm->pos[1] + fxmul(FX(s->ph), vm->sy);
    if ((vm->flags & (VM_ANCHOR_LEFT | VM_ANCHOR_TOP)) == (VM_ANCHOR_LEFT | VM_ANCHOR_TOP) && !vm->rot[2] &&
        vm->sx == FX(1) && vm->sy == FX(1) && anm_sprite_wraps(s) && s->w >= 8 && s->h >= 8 &&
        !(s->w & (s->w - 1)) && !(s->h & (s->h - 1)) && vm->color) {
        /* One rectangle, the texture repeating in a window the tile's size (its sheet is aligned to it):
           the tiles' texels exactly, as tile k starts at the first's left plus k tiles. 58 tiles through
           the general path were 60 lines a frame at Flandre's last card. */
        int xy[8], l0 = (int)(RND(x0) >> 1), t0 = (int)(RND(y0) >> 1);
        u32 *p, win = 0xE2000000 | ((~(u32)(s->w - 1) & 0xFF) >> 3) | ((~(u32)(s->h - 1) & 0xFF) >> 3) << 5 |
                      (u32)(s->u >> 3) << 10 | (u32)(s->v >> 3) << 15;

        xy[0] = (int)(RND(vm->pos[0]) >> 1), xy[1] = (int)(RND(vm->pos[1]) >> 1);
        ts.u = (u8)(s->u + ((xy[0] - l0) & (s->w - 1)));
        ts.v = (u8)(s->v + ((xy[1] - t0) & (s->h - 1)));
        ts.w = 255, ts.h = 255;             /* the caller's clip trims it to the field, as the tiles */
        t = *vm;
        t.sprite = &ts;
        p = pr(1);
        p[0] = win;
        rest_window = win;
        emit(&t, 0, xy);
        rest_window = 0xE2000000;
        p = pr(1);
        p[0] = 0xE2000000;
        return;
    }
    t = *vm;
    t.sprite = &ts;
    for (y = y0; y < y1; y += th)
        for (x = x0; x < x1; x += tw) {
            t.pos[0] = x;
            t.pos[1] = y;
            anm_draw_2d_rotated(&t);
        }
}

int anm_sprite_wraps(AnmSprite *s)     /* its sheet scrolls: aligned in VRAM for a texture window */
{
    return s && s->sheet && s->sheet->wrap;
}
