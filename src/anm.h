/*
 * The game's sprite animation: the decomp's AnmManager and AnmVm, in fixed point.
 *
 * Sheets are tools/convert.py's .spt files, read from the host (gen/anm/NAME.spt). Like the PC, a sheet
 * is loaded with an id offset, and its sprites and scripts take global ids from there; a script's sprite
 * numbers are its own sheet's. Positions stay in the PC's 640x480 pixels (16.16) and are halved only
 * when drawn, so the game's maths is unchanged. Rotations are binary angles (2^32 a turn).
 */
#ifndef ANM_H
#define ANM_H

#include "types.h"

#define ANM_SPRITES 2048
#define ANM_SCRIPTS 2048

/* flags: the PC's AnmVmFlags, bit for bit */
#define VM_VISIBLE      0x0001
#define VM_VISIBLE_OVR  0x0002  /* the engine's own say on visibility */
#define VM_ADDITIVE     0x0004  /* blend mode */
#define VM_COLOR_ADD    0x0008  /* colour op: texture + colour instead of texture * colour */
#define VM_POS_OFFSET   0x0020  /* position mode: moves change the offset, not the position */
#define VM_FLIP_X       0x0040
#define VM_FLIP_Y       0x0080
#define VM_ANCHOR_LEFT  0x0100
#define VM_ANCHOR_TOP   0x0200
#define VM_INTERP_SHIFT 10      /* 2 bits: 0 linear, 1 decelerate, 2 decelerate fast */
#define VM_INTERP_MASK  0x0C00
#define VM_NO_ZWRITE    0x1000
#define VM_STOPPED      0x2000
#define VM_FAST_ALPHA   0x4000  /* the engine's: a normal sprite under 50% drawn additively, colour scaled by alpha */
#define VM_SNAP_HALF    0x8000  /* the engine's: between 25% and 75% drawn at a flat 50%, unmixed (the player's shots) */

typedef struct AnmSheet AnmSheet;

typedef struct {
    AnmSheet *sheet;
    s16 pw, ph;             /* size in PC pixels */
    u8 u, v, w, h;          /* texels, in the sheet's texture page */
    u16 clut;               /* CLUT field of its palette's normal variant; variant n is clut + 64 * n */
    u16 tpage;              /* texture page bits: x / 64, y / 256 << 4, depth << 7 */
    u16 pal;                /* palette within the sheet */
    u16 pad;
    /* ready-made packet words, for hand-written drawing loops (normal blend, normal CLUT) */
    u32 tex_rect;           /* clut << 16 | v << 8 | u: a rectangle's, and a quad's first corner */
    u32 size_rect;          /* h << 16 | w */
    u32 tex_q1, tex_q2, tex_q3;     /* a quad's other corners; tex_q1 carries the texture page */
    s32 off_rect;           /* the rectangle's top left from its centre, as an XY word (Y * 65536 + X) */
} AnmSprite;

typedef struct {
    s32 rot[3], rotvel[3];  /* binary angles */
    s32 sx, sy;             /* scale, 16.16 */
    s32 sfx, sfy;           /* scale interpolation target; scale speed when no interpolation runs */
    s32 six, siy;           /* scale interpolation start */
    s32 uvx, uvy;           /* texture scroll, 16.16 of the texture */
    u32 color;              /* 0xAARRGGBB, as the PC */
    u32 color0, color1;     /* colour interpolation start, end */
    s32 pos[3], offset[3];  /* PC pixels, 16.16 */
    s32 p0[3], p1[3];       /* position interpolation start, end */
    u8 *script, *ip;
    AnmSprite *sprite;
    s32 time;               /* script time, frames */
    s32 tscale, tpos, tcolor;
    s32 last_sprite_time;
    u16 flags;
    s16 dcolor, dscale, dpos;   /* interpolation durations */
    s16 autorotate, interrupt;
    s16 sprite_id, base_sprite_id, script_id;
} AnmVm;

#define FX(n)   ((s32)(n) << 16)

void anm_init(void);
int anm_load(char *name, int id_offset);        /* gen/anm/NAME.spt: 0, or -1 */
void anm_unload_all(void);
int anm_load_backdrop(char *name);              /* gen/bd/NAME.bd into the backdrop's VRAM: 0, or -1 */
void anm_backdrop_view(int top);                /* a tall backdrop's top row shown (the staff roll's scroll) */

void anm_set_script(AnmVm *vm, int script_id);  /* SetNewScript: position cleared, run from the start */
void anm_execute(AnmVm *vm, u8 *script);        /* SetAndExecuteScript */
int anm_run(AnmVm *vm);                         /* one frame of the script: 1 running, 0 stopped */
int anm_run_quick(AnmVm *vm);
u16 anm_tint(AnmSprite *s, int variant, u32 rgb);  /* the CLUT of s's colours plus rgb (the colour-add op) */
void anm_quads_begin(int n);                    /* additive quads straight into one list run, room for n */
int anm_quads_add(AnmVm *vm);                   /* 1 drawn; 0 not this kind or no room: end, draw, begin */
void anm_quads_end(void);            /* anm_run's idle frame, exact; 0: not this case, run anm_run */
int anm_set_sprite(AnmVm *vm, int sprite_id);
#define anm_should_draw(vm) ((vm)->sprite != 0)

/* drawing, into this frame's list, in call order */
void anm_frame_begin(void);                     /* after frame_begin, before any drawing below */
void anm_darken(int level);                     /* the playfield, black at level of 255 (bombs) */
void anm_draw_backdrop(int bright);             /* 0..255: 255 as it is, 0 black */
int anm_draw_2d(AnmVm *vm);
int anm_draw_2d_rotated(AnmVm *vm);
/* a sprite's rotated corners, kept by its owner and worked out again only when its turn, scale or
   sprite changes: offsets from the centre in 16ths of a PSX pixel */
typedef struct {
    s32 rot, sx, sy;
    AnmSprite *spr;
    s16 d[8];
} AnmCorners;

int anm_draw_cached(AnmVm *vm, AnmCorners *c);     /* anm_draw_fast, with rotated sprites kept in c */
void anm_corners(AnmVm *vm, AnmCorners *c);         /* work out c for vm's sprite, turn and scale */
extern u32 anm_page;                                /* the page bits the list has set: kept by batch writers */
u32 *anm_staging(int k);        /* 448 words for an upload_later, k 0-7 */
int anm_sprite_wraps(AnmSprite *s);    /* its sheet scrolls its texture: aligned in VRAM to its size */
void anm_draw_tiled(AnmVm *vm);     /* a sprite larger than its texture, repeating it (scrolled by uvx, uvy) */
int anm_draw_fast(AnmVm *vm);       /* the same, quicker for unrotated, unscaled, opaque white sprites */
extern int anm_tint_uploads, anm_fast, anm_slow;        /* this frame's tinted CLUTs made, and draws */

extern AnmSprite *anm_sprites[ANM_SPRITES];
extern u8 *anm_scripts[ANM_SCRIPTS];

/* binary-angle sine and cosine, scaled by 1 << 14 */
extern short sin14tab[4096];
#define isin14(a)   (sin14tab[(u32)(a) >> 20])
#define icos14(a)   (sin14tab[((u32)(a) + 0x40000000) >> 20])

#endif
