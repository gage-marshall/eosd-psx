/*
 * The stage's 3D background: the decomp's Stage (Stage.cpp) on the GTE.
 *
 * gen/st/stageN.stb (tools/std.py) holds the PC's objects (lists of textured quads), where they are
 * placed, and the camera's script; the quads' sprites and scripts are stgNbg.anm's. The PC draws each
 * quad as a D3D sprite in 3D, seen by SetupCamera's camera (a 30 degree field of view over the game
 * region, 836 pixels from it, turned by the script's facing) through linear fog. Here the GTE projects
 * each corner, and the fog darkens each corner's colour toward black (exact for a black fog; Stage 1's
 * is near black). Draw order is the PC's (layer, then placement); it has a depth buffer, we don't.
 *
 * Coordinates: the PC's pixels with y down, as its sprites' (the world's y is their negative). Quads'
 * scripts are all static in shape, so every quad of one script shares one VM.
 */
#include <stdio.h>
#include "types.h"
#include "anm.h"
#include "host.h"
#include "gte.h"
#include "fx.h"
#include "gm.h"
#include "stage.h"

#define STAGEBG     0x300           /* ANM_OFFSET_STAGEBG */
#define MAX_SCRIPTS 64
#define MAX_QUADS   64              /* in one object */
#define CAM_DIST    836             /* SetupCamera: 224 / tan(15 degrees) */
#define NEAR_Z      100             /* the PC's near plane */

typedef struct { s8 layer; u8 pad; u16 first, count; s16 pos[3], size[3], pad2; } Obj;
typedef struct { s16 script, pos[3], size[2]; } Quad;
typedef struct { s16 obj, pos[3]; } Inst;
typedef struct { s32 time; s16 op, pad; s32 a[3]; } Op;

enum { OP_POS_KEY, OP_FOG, OP_FACING, OP_FACING_LERP, OP_FOG_LERP, OP_PAUSE };

static u32 file[16 * 1024 / 4];
static Obj *objs;
static Quad *quads;
static Inst *insts;
static Op *ops;
static int nobj, ninst, nops, loaded;
u32 stage_tv, stage_tr, stage_te, stage_n;
#define T1  (*(volatile u32 *)0x1F801110)
static AnmVm vms[MAX_SCRIPTS];
static u32 vm_stamp[MAX_SCRIPTS];
static int cache_ok;
static u8 used[MAX_SCRIPTS];
static u16 by_layer[256], layer_at[5];     /* placements by layer, in the file's order */

static s32 time, ip;
static s32 pos[3], pos0[3], pos1[3], t0, t1;            /* camera position, 16.16 */
static s32 face[3], face0[3], face1[3], face_dur, face_t;  /* facing, 16.16 */
typedef struct { u32 color; s32 near, far; } Sky;       /* planes 16.16 */
static Sky sky, sky0, sky1;
static s32 sky_dur, sky_t;
int stage_unpause;

static s32 rot[9];                  /* the camera, 4.12, for screen-like vectors */
static u32 rot_packed[5];
static int FIELD_LEFT, FIELD_RIGHT, FIELD_TOP, FIELD_BOTTOM;  /* the shaken field, PSX pixels */

static int isqrt(u32 n)
{
    u32 r = 0, b = 1u << 30;

    while (b > n)
        b >>= 2;
    while (b) {
        if (n >= r + b) {
            n -= r + b;
            r = (r >> 1) + b;
        } else
            r >>= 1;
        b >>= 2;
    }
    return (int)r;
}

/* SetupCamera: eye at (192, 224, -836 fz), looking at (192 + fx, 224 - fy, 0) with y up the screen */
static void camera(void)
{
    s32 z[3], x[3], y[3], n;

    z[0] = face[0] >> 12;                       /* 16ths of a pixel */
    z[1] = face[1] >> 12;                       /* the world's y: up the screen */
    z[2] = (CAM_DIST * face[2]) >> 12;
    n = isqrt((u32)(z[0] * z[0] + z[1] * z[1] + z[2] * z[2]));
    if (!n)
        n = 1;
    z[0] = z[0] * 4096 / n, z[1] = z[1] * 4096 / n, z[2] = z[2] * 4096 / n;
    n = isqrt((u32)(z[2] * z[2] + z[0] * z[0]));    /* x = normalize(up x z) = (zz, 0, -zx) */
    if (!n)
        n = 1;
    x[0] = z[2] * 4096 / n, x[1] = 0, x[2] = -z[0] * 4096 / n;
    y[0] = (z[1] * x[2] - z[2] * x[1]) >> 12;  /* y = z x x */
    y[1] = (z[2] * x[0] - z[0] * x[2]) >> 12;
    y[2] = (z[0] * x[1] - z[1] * x[0]) >> 12;
    /* rows x, -y, z of the world's; a screen-like vector's y is the world's negative */
    rot[0] = x[0], rot[1] = -x[1], rot[2] = x[2];
    rot[3] = -y[0], rot[4] = y[1], rot[5] = -y[2];
    rot[6] = z[0], rot[7] = -z[1], rot[8] = z[2];
    mat_pack((int *)rot, rot_packed);
}

static u8 songs[4];

int stage_song(int k)               /* the stage's song k (0 its own, 1 the boss's): th06_NN, or 0 */
{
    return k >= 0 && k < 4 ? songs[k] : 0;
}

int stage_load(int stage)
{
    static char name[] = "st/stage0.stb", sheet[] = "stg0bg";
    u32 *h;
    int n, i, k;

    loaded = 0;
    name[8] = (char)('0' + stage);
    sheet[3] = (char)('0' + stage);
    n = host_load(name, file, sizeof file);
    if (n < 28 || file[0] != 0x30425453) {     /* 'STB0' */
        printf("stage: no %s (%d)\n", name, n);
        return -1;
    }
    h = file;
    for (k = 0; k < 4; k++)
        songs[k] = ((u8 *)file)[28 + k];
    if ((h[1] >> 16) > 512 || (h[1] & 0xFFFF) > 64) {
        printf("stage: %s too big\n", name);
        return -1;
    }
    if (anm_load(sheet, STAGEBG))
        return -1;
    nobj = (int)(h[1] & 0xFFFF);
    ninst = (int)(h[2] & 0xFFFF);
    nops = (int)(h[2] >> 16);
    objs = (Obj *)((u8 *)file + h[3]);
    quads = (Quad *)((u8 *)file + h[4]);
    insts = (Inst *)((u8 *)file + h[5]);
    ops = (Op *)((u8 *)file + h[6]);
    for (k = 0; k < MAX_SCRIPTS; k++)
        used[k] = 0;
    for (i = 0; i < (int)(h[1] >> 16); i++)
        if ((u16)quads[i].script < MAX_SCRIPTS && !used[quads[i].script]) {
            used[quads[i].script] = 1;
            anm_set_script(&vms[quads[i].script], STAGEBG + quads[i].script);
        }
    if (ninst > 256)
        ninst = 256;
    for (k = 0, n = 0; k < 4; k++) {
        layer_at[k] = (u16)n;
        for (i = 0; i < ninst; i++)
            if ((u16)insts[i].obj < (u16)nobj && objs[insts[i].obj].layer == k)
                by_layer[n++] = (u16)i;
    }
    layer_at[4] = (u16)n;
    gte_on();
    time = 0;
    ip = 0;
    for (k = 0; k < 3; k++)
        pos[k] = pos0[k] = pos1[k] = 0;
    t0 = t1 = 0;
    face[0] = face[1] = 0, face[2] = FX(1);
    for (k = 0; k < 3; k++)
        face0[k] = face1[k] = face[k];
    face_dur = 1, face_t = 0;
    sky.color = 0xFF000000, sky.near = FX(200), sky.far = FX(500);
    sky0 = sky1 = sky;
    sky_dur = 0;
    stage_unpause = 0;
    camera();
    cache_ok = 0;
    for (k = 0; k < MAX_SCRIPTS; k++)
        vm_stamp[k] = 0;
    loaded = 1;
    return 0;
}

static s32 lerp(s32 a, s32 b, s32 t, s32 d)     /* a + (b - a) t / d, without overflow */
{
    return a + (s32)(((b - a) / 256) * t / d * 256 + ((b - a) % 256) * t / d);
}

/* Stage_OnUpdate */
void stage_update(void)
{
    Op *op;
    int k;

    if (!loaded)
        return;
    for (;;) {
        op = &ops[ip];
        switch (op->op) {
        case OP_POS_KEY:
            if (op->time == -1) {
                for (k = 0; k < 3; k++)
                    pos[k] = pos0[k] = op->a[k];
            } else if (time >= op->time) {
                for (k = 0; k < 3; k++)
                    pos[k] = pos0[k] = op->a[k];
                t0 = op->time;
                ip++;
                op++;
                while (op->op != OP_POS_KEY)
                    op++;
                t1 = op->time;
                for (k = 0; k < 3; k++)
                    pos1[k] = op->a[k];
            }
            break;
        case OP_FOG:
            if (time >= op->time) {
                sky.color = (u32)op->a[0], sky.near = op->a[1], sky.far = op->a[2];
                ip++;
                sky1 = sky;
                continue;
            }
            break;
        case OP_FOG_LERP:
            if (time >= op->time) {
                sky0 = sky;
                sky_dur = op->a[0];
                sky_t = 0;
                ip++;
                continue;
            }
            break;
        case OP_FACING:
            if (time >= op->time) {
                for (k = 0; k < 3; k++)
                    face0[k] = face1[k], face1[k] = op->a[k];
                ip++;
                continue;
            }
            break;
        case OP_FACING_LERP:
            if (time >= op->time) {
                face_dur = op->a[0];
                face_t = 0;
                ip++;
                continue;
            }
            break;
        case OP_PAUSE:
            if (stage_unpause) {
                ip++;
                stage_unpause = 0;
                continue;
            }
            break;
        }
        break;
    }
    op = &ops[ip];
    if (op->time != -1 && t1 != t0)
        for (k = 0; k < 3; k++)
            pos[k] = lerp(pos0[k], pos1[k], time - t0, t1 - t0);
    if (face_dur) {
        if (face_t < face_dur)
            face_t++;
        for (k = 0; k < 3; k++)
            face[k] = lerp(face0[k], face1[k], face_t, face_dur);
    }
    if (sky_dur) {
        sky_t++;
        if (sky_t > sky_dur)
            sky_t = sky_dur;
        for (k = 0; k < 32; k += 8)
            sky.color = (sky.color & ~(0xFFu << k)) |
                        (u32)lerp((s32)(sky0.color >> k & 0xFF), (s32)(sky1.color >> k & 0xFF), sky_t, sky_dur) << k;
        sky.near = lerp(sky0.near, sky1.near, sky_t, sky_dur);
        sky.far = lerp(sky0.far, sky1.far, sky_t, sky_dur);
        if (sky_t >= sky_dur)
            sky_dur = 0;
    }
    if (op->op != OP_PAUSE)
        time++;
    for (k = 0; k < MAX_SCRIPTS; k++)
        if (used[k])
            anm_run(&vms[k]);
}

u32 stage_fog_rgb(void)             /* the fog's colour, as a GPU colour word */
{
    return (sky.color >> 16 & 0xFF) | (sky.color & 0xFF00) | (sky.color & 0xFF) << 16;
}

static u32 vin[(MAX_QUADS * 4 + 9) * 2], sxy[MAX_QUADS * 4 + 9], sz[MAX_QUADS * 4 + 9];

/* RenderObjects' test, with this copy's translation set: any of the object's box corners projecting
   within the field's height. A flat object (no depth, all of Stage 1's) has four. */
static int visible(Obj *o)
{
    s32 x0 = o->pos[0], y0 = o->pos[1], z0 = o->pos[2];
    s32 x1 = x0 + o->size[0], y1 = y0 + o->size[1], z1 = z0 + o->size[2];
    s32 top = 0, bottom = 0, k, n = o->size[2] ? 8 : 4, y;
    u32 *v = vin;

    for (k = 0; k < n; k++) {
        v[0] = VXY(k & 1 ? x1 : x0, k & 2 ? y1 : y0);
        v[1] = (u32)(k & 4 ? z0 : z1);
        v += 2;
    }
    for (; k % 3; k++, v += 2)
        v[0] = v[-2], v[1] = v[-1];
    gte_rtpt(vin, sxy, sz, k);
    for (k = 0; k < n; k++) {
        if (sz[k] < NEAR_Z)
            continue;
        y = SY(sxy[k]);
        if (y >= FIELD_TOP && y <= FIELD_BOTTOM)
            return 1;
        top |= y < FIELD_TOP;
        bottom |= y > FIELD_BOTTOM;
    }
    return top && bottom;           /* spanning the field: the PC's test misses this; it doesn't happen there */
}

/*
 * Every quad's corners and texture words, worked out once: the quads' scripts are static, so this is
 * done again only when a script's VM changes. Corners are the object's own (the quad's position on);
 * the GTE's translation places each copy of the object.
 */
#define MAX_ALL     512
static u32 cverts[MAX_ALL * 8 + 16];    /* per object, 4 corners a quad, padded to 3 vertices */
static u32 cvert_at[64];                /* each object's first word in cverts */
static u8 obj_white[64];                /* every quad white: the hand-written loop */
static s32 obj_reach[64];               /* the farthest any of its corners is from its origin, about */
static u32 cuv[MAX_ALL][4];             /* the packet's texture words; [0]'s top byte 0 when not drawn */
static u32 crgb[MAX_ALL];               /* the command (semi or not) | colour; 0xFFFFFF for white */

static u32 stamp(AnmVm *vm)
{
    return (u32)vm->sprite ^ (u32)vm->sx * 3 ^ (u32)vm->sy * 5 ^ (u32)vm->flags * 7 ^ vm->color * 11 ^
           (u32)vm->rot[0] * 13 ^ (u32)vm->rot[1] * 17;
}

static void build_cache(void)
{
    Obj *o;
    Quad *q;
    AnmVm *vm;
    AnmSprite *sp;
    u32 *v = cverts;
    s32 bx, by, bz, w, h, cx, cy, sxs, sys, a;
    int i, k, n, qi, u0, u1, v0, v1, t;

    for (i = 0; i < nobj && i < 64; i++) {
        o = &objs[i];
        cvert_at[i] = (u32)(v - cverts);
        obj_white[i] = 1;
        obj_reach[i] = 0;
        n = o->count;
        for (k = 0, q = &quads[o->first]; k < n; k++, q++) {
            qi = o->first + k;
            vm = &vms[(u16)q->script < MAX_SCRIPTS ? q->script : 0];
            sp = vm->sprite;
            bx = q->pos[0], by = q->pos[1], bz = q->pos[2];
            a = (s32)(vm->color >> 24);
            cuv[qi][0] = 0;
            if (!sp || !(vm->flags & VM_VISIBLE) || !(vm->flags & VM_VISIBLE_OVR) || a < 64) {
                v[0] = v[2] = v[4] = v[6] = VXY(bx, by);
                v[1] = v[3] = v[5] = v[7] = (u32)bz;
                v += 8;
                continue;
            }
            sxs = q->size[0] ? FX(q->size[0]) / sp->pw : vm->sx;
            sys = q->size[1] ? FX(q->size[1]) / sp->ph : vm->sy;
            w = (sp->pw * sxs) >> 16;
            h = (sp->ph * sys) >> 16;
            if (w < 0)
                w = -w;
            if (h < 0)
                h = -h;
            cx = vm->flags & VM_ANCHOR_LEFT ? bx + w / 2 : bx;
            cy = vm->flags & VM_ANCHOR_TOP ? by + h / 2 : by;
            w /= 2, h /= 2;
            if (vm->rot[0] == (s32)0x80000000 && vm->rot[1] == (s32)0x80000000)
                w = -w, h = -h;             /* a half turn about X, then Y: one about Z */
            v[0] = VXY(cx - w, cy - h), v[1] = (u32)bz;
            v[2] = VXY(cx + w, cy - h), v[3] = (u32)bz;
            v[4] = VXY(cx - w, cy + h), v[5] = (u32)bz;
            v[6] = VXY(cx + w, cy + h), v[7] = (u32)bz;
            v += 8;
            t = (cx < 0 ? -cx : cx) + (cy < 0 ? -cy : cy) + (bz < 0 ? -bz : bz) + (w < 0 ? -w : w) + (h < 0 ? -h : h);
            if (t > obj_reach[i])
                obj_reach[i] = t;
            u0 = sp->u, v0 = sp->v;
            u1 = u0 + sp->w, v1 = v0 + sp->h;
            if (u1 > 255)
                u1 = 255;
            if (v1 > 255)
                v1 = 255;
            if (vm->flags & VM_FLIP_X)
                t = u0, u0 = u1, u1 = t;
            if (vm->flags & VM_FLIP_Y)
                t = v0, v0 = v1, v1 = t;
            cuv[qi][0] = (u32)(sp->clut + (a < 192 ? 128 : 0)) << 16 | (u32)v0 << 8 | (u32)u0 | 1u << 31;
            cuv[qi][1] = (u32)sp->tpage << 16 | (u32)v0 << 8 | (u32)u1;
            cuv[qi][2] = (u32)v1 << 8 | (u32)u0;
            cuv[qi][3] = (u32)v1 << 8 | (u32)u1;
            crgb[qi] = (a < 192 ? 0x3E000000u : 0x3C000000u) | (vm->color & 0xFFFFFF);
            if ((vm->color & 0xFFFFFF) != 0xFFFFFF)
                obj_white[i] = 0;
        }
        k = n * 4;
        while (k % 3)
            v[0] = v[-2], v[1] = v[-1], v += 2, k++;
    }
    cache_ok = 1;
}

/* fog, by depth in 32s: the colour word of white, 0x80 as it is down to 0 at the far plane */
#define FOG_N   2048
static u32 fogtab[FOG_N];
static s32 fog_built_near = -1, fog_built_far = -1;

static void build_fog(s32 near, s32 far)
{
    s32 i, f, d = far - near;

    for (i = 0; i < FOG_N; i++) {
        f = i * 32 + 16 - near;
        f = f <= 0 ? 128 : f >= d ? 0 : 128 - f * 128 / d;
        fogtab[i] = (u32)f * 0x010101;
    }
    fog_built_near = near, fog_built_far = far;
}

#define FOG(z)  fogtab[(z) >> 5]

static u32 tint(u32 white, u32 rgb)     /* the fog's grey times a colour: 0xRRGGBB to a colour word */
{
    u32 f = white & 0xFF;

    return ((rgb >> 16 & 0xFF) * f >> 8) | ((rgb >> 8 & 0xFF) * f >> 8) << 8 | ((rgb & 0xFF) * f >> 8) << 16;
}

typedef struct {
    u32 *sxy, *sz, (*uv)[4], *rgb;
    s32 n;
    u32 *fog;
    s32 lo_x, hi_x, lo_y, hi_y;
    u32 *last;
    s32 drawn;
    u32 far;
} EmitCtx;
u32 *stage_emit_s(EmitCtx *c, u32 *bp);
static EmitCtx ec;

static void draw_object(Obj *o, Inst *in)
{
    int n = o->count, i, j, qi;
    u32 *p, c, code;
    s32 lo_x = FIELD_LEFT, hi_x = FIELD_RIGHT, lo_y = FIELD_TOP, hi_y = FIELD_BOTTOM;
    s32 x0, x1, x2, x3, y0, y1, y2, y3;
    u32 *uv;

    u32 *first, *end;

    i = (int)T1;
    gte_rtpt(cverts + cvert_at[in->obj], sxy, sz, (n * 4 + 2) / 3 * 3);
    stage_tr += (T1 - (u32)i) & 0xFFFF;
    if (obj_white[in->obj]) {
        ec.sxy = sxy, ec.sz = sz, ec.uv = cuv + o->first, ec.rgb = crgb + o->first, ec.n = n, ec.fog = fogtab;
        ec.lo_x = lo_x, ec.hi_x = hi_x, ec.lo_y = lo_y, ec.hi_y = hi_y;
        ec.last = 0, ec.drawn = 0, ec.far = (u32)(sky.far >> 16);
        first = prim_open(n * 13);
        end = stage_emit_s(&ec, first);
        prim_close(first, ec.last, end);
        stage_quads += ec.drawn;
        return;
    }
    for (i = 0, j = 0, qi = o->first; i < n; i++, j += 4, qi++) {
        uv = cuv[qi];
        if (!uv[0])
            continue;
        if (sz[j] < NEAR_Z || sz[j + 1] < NEAR_Z || sz[j + 2] < NEAR_Z || sz[j + 3] < NEAR_Z)
            continue;
        x0 = SX(sxy[j]), x1 = SX(sxy[j + 1]), x2 = SX(sxy[j + 2]), x3 = SX(sxy[j + 3]);
        if ((x0 > hi_x && x1 > hi_x && x2 > hi_x && x3 > hi_x) || (x0 < lo_x && x1 < lo_x && x2 < lo_x && x3 < lo_x))
            continue;
        y0 = SY(sxy[j]), y1 = SY(sxy[j + 1]), y2 = SY(sxy[j + 2]), y3 = SY(sxy[j + 3]);
        if ((y0 > hi_y && y1 > hi_y && y2 > hi_y && y3 > hi_y) || (y0 < lo_y && y1 < lo_y && y2 < lo_y && y3 < lo_y))
            continue;
        c = crgb[qi];
        code = c & 0xFF000000;
        p = prim(12);
        if ((c & 0xFFFFFF) == 0xFFFFFF) {
            p[0] = code | FOG(sz[j]);
            p[3] = FOG(sz[j + 1]);
            p[6] = FOG(sz[j + 2]);
            p[9] = FOG(sz[j + 3]);
        } else {
            p[0] = code | tint(FOG(sz[j]), c);
            p[3] = tint(FOG(sz[j + 1]), c);
            p[6] = tint(FOG(sz[j + 2]), c);
            p[9] = tint(FOG(sz[j + 3]), c);
        }
        p[1] = sxy[j];
        p[2] = uv[0] & 0x7FFFFFFF;
        p[4] = sxy[j + 1];
        p[5] = uv[1];
        p[7] = sxy[j + 2];
        p[8] = uv[2];
        p[10] = sxy[j + 3];
        p[11] = uv[3];
        stage_quads++;
    }
}

int stage_quads;

/* Stage_OnDrawHighPrio and LowPrio: the four layers, in the shaken field */
void stage_draw(void)
{
    Inst *in;
    Obj *o;
    s32 e[3], t[3];
    int layer, k, i;
    u32 st;
    s32 tz, far = sky.far >> 16;

    stage_quads = 0;
    stage_n++;
    if (!loaded)
        return;
    for (k = 0; k < MAX_SCRIPTS; k++)
        if (used[k] && (st = stamp(&vms[k])) != vm_stamp[k])
            vm_stamp[k] = st, cache_ok = 0;
    if (!cache_ok)
        build_cache();
    camera();
    /* T = -R (eye + position) */
    e[0] = FX(192) + pos[0];
    e[1] = FX(224) + pos[1];
    e[2] = -CAM_DIST * face[2] + pos[2];
    for (k = 0; k < 3; k++)
        t[k] = -((rot[3 * k] * (e[0] >> 12) + rot[3 * k + 1] * (e[1] >> 12) + rot[3 * k + 2] * (e[2] >> 12)) >> 16);
    gte_set_rt(rot_packed, t[0], t[1], t[2]);
    gte_set_screen((region_x + FX(192)) / 2, (region_y + FX(224)) / 2, CAM_DIST / 2);
    FIELD_LEFT = region_x >> 17, FIELD_TOP = region_y >> 17;
    FIELD_RIGHT = FIELD_LEFT + 192, FIELD_BOTTOM = FIELD_TOP + 224;
    if (sky.near >> 16 != fog_built_near || sky.far >> 16 != fog_built_far)
        build_fog(sky.near >> 16, sky.far >> 16);
    for (layer = 0; layer < 4; layer++)
        for (i = layer_at[layer]; i < layer_at[layer + 1]; i++) {
            in = &insts[by_layer[i]];
            o = &objs[in->obj];
            k = (int)T1;
            /* this copy: T + R * its position; wholly beyond the fog, or behind the eye, not drawn */
            tz = t[2] + ((rot[6] * in->pos[0] + rot[7] * in->pos[1] + rot[8] * in->pos[2]) >> 12);
            if (tz - obj_reach[in->obj] > far || tz + obj_reach[in->obj] < NEAR_Z) {
                stage_tv += (T1 - (u32)k) & 0xFFFF;
                continue;
            }
            gte_set_rt(rot_packed,
                       t[0] + ((rot[0] * in->pos[0] + rot[1] * in->pos[1] + rot[2] * in->pos[2]) >> 12),
                       t[1] + ((rot[3] * in->pos[0] + rot[4] * in->pos[1] + rot[5] * in->pos[2]) >> 12), tz);
            if (visible(o)) {
                stage_tv += (T1 - (u32)k) & 0xFFFF;
                k = (int)T1;
                draw_object(o, in);
                stage_te += (T1 - (u32)k) & 0xFFFF;
            } else
                stage_tv += (T1 - (u32)k) & 0xFFFF;
        }
    anm_page = 0xFFFFFFFF;
}
