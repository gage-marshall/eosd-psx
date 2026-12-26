/* Particles: EffectManager.cpp in fixed point. */
#include "gm.h"
#include "effect.h"
#include "anm.h"
#include "fx.h"
#include "bullet.h"

#define REGION_X    region_x    /* the game region's place: gm.c, moved by the screen shake */
#define REGION_Y    region_y

typedef struct Effect {
    AnmVm vm;
    EffectState s;
} Effect;

static Effect effects[MAX_EFFECTS];
static int next_effect;
int effect_count;

/* Flandre's dim sparks fill the pool on Extra; past DIM_SPARK_CAP live ones, new ones are skipped
   (as dropped ones: see drop()). */
#ifndef DIM_SPARK_CAP
#define DIM_SPARK_CAP   150
#endif
static int dim_live;


#define CB_NONE         0
#define CB_SPRAY        1
#define CB_SPRAY_LARGE  2
#define CB_MOVE         3
#define CB_ORBIT        4
#define CB_ATTRACT      5
#define CB_ATTRACT_SLOW 6

/* g_Effects: the script (etama4's, from 0x29d; the spell card background is eff0N's 0x2b3) and how
   each moves */
static s16 scripts[20] = {
    0x29D, 0x29E, 0x29F, 0x2A0, 0x2A3, 0x2A4, 0x2A5, 0x2A6, 0x2A7, 0x2A8, 0x2A9, 0x2AA, 0x2AB, 0x2AC,
    0x2AC, 0x2AC, 0x2B3, 0x2A1, 0x2A2, 0x2AD
};
static u8 moves[20] = {
    CB_NONE, CB_NONE, CB_NONE, CB_SPRAY_LARGE, CB_SPRAY, CB_SPRAY, CB_SPRAY, CB_SPRAY, CB_SPRAY, CB_SPRAY,
    CB_SPRAY, CB_SPRAY, CB_NONE, CB_ORBIT, CB_ORBIT, CB_ORBIT, CB_NONE, CB_ATTRACT, CB_ATTRACT_SLOW, CB_MOVE
};

/* A dropped effect (the cap, or a full pool) still draws the random numbers a kept one would: the
   PC (512 slots) keeps them, and so the patterns after it don't shift. Its script's first instructions
   (a random sprite) run now, on a stand-in, as anm_set_script would; its movement's (a burst or an
   aim) wait for the end of the next effects_update, where the kept one's first update would draw
   them. Nothing in that loop is gameplay, so the order within it doesn't matter. */
#define MAX_DROPPED     64
static s8 dropped[MAX_DROPPED];
static int ndropped;
static Effect ghost;

static void drop(int id)
{
    anm_set_script(&ghost.vm, scripts[id]);
    if (moves[id] != CB_NONE && moves[id] != CB_MOVE && moves[id] != CB_ORBIT && ndropped < MAX_DROPPED)
        dropped[ndropped++] = (s8)id;
}

void effects_init(void)
{
    int i;

    for (i = 0; i < MAX_EFFECTS; i++)
        effects[i].s.used = 0;
    next_effect = 0;
    dim_live = 0;
    ndropped = 0;
    effect_count = 0;
}

Effect *effect_spawn(int id, s32 x, s32 y, int count, u32 tint)
{
    Effect *e = &effects[next_effect];
    int i;

    if (id < 0 || id >= 20 || count <= 0)
        return 0;
    if (id == PARTICLE_DIM_SPARK) {
        if (dim_live >= DIM_SPARK_CAP) {
            while (count-- > 0)
                drop(id);
            return 0;
        }
        dim_live++;
    }
    for (i = 0; i < MAX_EFFECTS; i++) {
        if (++next_effect >= MAX_EFFECTS)
            next_effect = 0;
        if (!e->s.used) {
            e->s.used = 1;
            e->s.id = (s8)id;
            e->s.x = x;
            e->s.y = y;
            e->s.vx = e->s.vy = e->s.ax = e->s.ay = 0;
            anm_set_script(&e->vm, scripts[id]);
            e->vm.color = tint;
            e->s.timer = 0;
            e->s.fading = 0;
            e->s.fade_timer = 0;
            if (--count == 0)
                return e;
        }
        e = next_effect ? e + 1 : &effects[0];
    }
    while (count-- > 0)                 /* full: the last ones are dropped */
        drop(id);
    return 0;
}

/* Effect_BossOrbit: the light sits on a circle about the boss, perpendicular to the axis dir, and turns
   about that axis. The PC rotates (axis x z) by a quaternion; seen from the front that is the unit
   vector v = (ay, -ax) normalised, turned by the angle about the axis:
       x = r (vx cos t - az vy sin t),  y = r (vy cos t + az vx sin t)
   (its depth only moves it in z, which the playfield doesn't show). An axis along z leaves v zero, the
   PC's bug included: that light stays on the boss. */
Effect *effect_orbit(s32 x, s32 y, u32 tint, s32 *dir)
{
    Effect *e = effect_spawn(PARTICLE_BOSS_ORBIT, x, y, 1, tint);
    s32 ax = dir[0] >> 8, ay = dir[1] >> 8, az = dir[2] >> 8;     /* 8.8, so the squares fit */
    s32 len = (s32)fx_isqrt((u32)(ax * ax + ay * ay + az * az));
    s32 l2;

    if (!e)
        return 0;
    e->s.radius = 0;
    e->s.angle = 0;
    e->s.ox = x;
    e->s.oy = y;
    e->s.dx = e->s.dy = e->s.az = 0;
    if (len == 0)
        return e;
    ax = (ax << 16) / len;              /* the axis, unit, 16.16 */
    ay = (ay << 16) / len;
    e->s.az = (az << 16) / len;
    l2 = (s32)fx_isqrt((u32)((ax >> 8) * (ax >> 8) + (ay >> 8) * (ay >> 8)));    /* |(ay, -ax)|, 8.8 */
    if (l2 > 0) {
        e->s.dx = (ay >> 8 << 16) / l2;
        e->s.dy = (-ax >> 8 << 16) / l2;
    }
    return e;
}

void effect_orbit_follow(Effect *e, s32 x, s32 y, s32 radius)
{
    e->s.ox = x;
    e->s.oy = y;
    if (e->s.radius < radius)
        e->s.radius += 19661;           /* 0.3 */
    e->s.angle += 42949673;             /* the PC's pi / 100 a frame, doubled by its quaternion */
}

void effect_fade(Effect *e)
{
    e->s.fading = 1;
}

/* where an orbiting light is this frame; 1 when its fade has finished */
static int orbit(Effect *e)
{
    EffectState *s = &e->s;
    s32 c = fx_cos(s->angle), sn = fx_sin(s->angle), f;

    s->x = s->ox + fxmul(s->radius, fxmul(s->dx, c) - fxmul(fxmul(s->az, s->dy), sn));
    s->y = s->oy + fxmul(s->radius, fxmul(s->dy, c) + fxmul(fxmul(s->az, s->dx), sn));
    if (s->fading) {
        if (++s->fade_timer >= 16)
            return 1;
        f = FX(1) - FX(s->fade_timer) / 16;     /* 1 - t / 16 */
        e->vm.color = (e->vm.color & 0xFFFFFF) | (u32)(f * 255 >> 16) << 24;
        e->vm.sx = e->vm.sy = FX(2) - f;
    }
    return 0;
}

/* the sprays' random burst: (rand(256) - 128) * num / den, slowing to a stop over `stop` frames */
static void burst(EffectState *s, s32 num, s32 den, s32 stop)
{
    s->vx = (fx_rand(FX(256)) - FX(128)) * num / den;
    s->vy = (fx_rand(FX(256)) - FX(128)) * num / den;
    s->ax = -s->vx / stop;
    s->ay = -s->vy / stop;
}

static void attract(EffectState *s, int frames)
{
    s32 r;

    if (s->timer == 0) {
        s->ox = s->x;
        s->oy = s->y;
        fx_sincosmul(&s->dx, &s->dy, fx_rand(FX_2PI) - FX_PI, FX(1));
    }
    r = FX(256) - FX(256) / frames * s->timer;
    s->x = fxmul(r, s->dx) + s->ox;
    s->y = fxmul(r, s->dy) + s->oy;
}

#include "anmquick.h"

#define INS_TIME(p)     (*(s16 *)(p))     /* as anm.c's */

/* The per-frame sprite loops and what they call, together: effects_update (with its own anm_run_quick, anmquick.h), effects_draw,
   the quad writer (anm_quads_*) and lasers_draw. The I-cache is 4 KB and direct-mapped: a loop and the
   function it calls every time must not fall on the same lines, and code within 4 KB of each other never
   does. (Moved apart, the effect update cost 75 lines a frame in Stage 6 instead of 53.) */

void effects_update(void)
{
    Effect *e = effects;
    EffectState *s;
    int i, dim = 0;

    effect_count = 0;
    for (i = 0; i < MAX_EFFECTS; i++, e++) {
        s = &e->s;
        if (!s->used)
            continue;
        effect_count++;
        switch (moves[s->id]) {
        case CB_SPRAY:
            if (s->timer == 0)
                burst(s, 1, 12, 19);
            goto move;
        case CB_SPRAY_LARGE:
            if (s->timer == 0)
                burst(s, 4, 33, 20);
            /* fall through */
        case CB_MOVE:
        move:
            s->x += s->vx;
            s->y += s->vy;
            s->vx += s->ax;
            s->vy += s->ay;
            break;
        case CB_ATTRACT:
            attract(s, 60);
            break;
        case CB_ATTRACT_SLOW:
            attract(s, 240);
            break;
        case CB_ORBIT:                  /* the boss's orbiting lights: the boss moves them */
            if (orbit(e)) {
                s->used = 0;
                continue;
            }
            break;
        }
        if (!anm_run_quick(&e->vm) && !anm_run(&e->vm))
            s->used = 0;
        else
            dim += s->id == PARTICLE_DIM_SPARK;
        s->timer++;
    }
    dim_live = dim;
    for (i = 0; i < ndropped; i++) {    /* the dropped ones' first update, on the stand-in */
        ghost.s.id = dropped[i];
        ghost.s.timer = 0;
        switch (moves[ghost.s.id]) {
        case CB_SPRAY:          burst(&ghost.s, 1, 12, 19); break;
        case CB_SPRAY_LARGE:    burst(&ghost.s, 4, 33, 20); break;
        case CB_ATTRACT:        attract(&ghost.s, 60); break;
        case CB_ATTRACT_SLOW:   attract(&ghost.s, 240); break;
        }
    }
    ndropped = 0;
}

/* the additive ones (sparks, glows: most of them) straight into one list run, anything else the long way,
   the pool's order kept */
void effects_draw(void)
{
    Effect *e = effects;
    int i, n = effect_count, open = 0;

    for (i = 0; i < MAX_EFFECTS; i++, e++) {
        if (!e->s.used)
            continue;
        e->vm.pos[0] = e->s.x + REGION_X;
        e->vm.pos[1] = e->s.y + REGION_Y;
        if (!open && n > 0) {
            anm_quads_begin(n);
            open = 1;
        }
        n--;
        if (anm_quads_add(&e->vm))
            continue;
        anm_quads_end();
        open = 0;
        anm_draw_2d_rotated(&e->vm);
    }
    anm_quads_end();
}

/* Additive sprites straight into one open run of the list (anm_quads_begin, _add, _end): the quad
   anm_draw_2d_rotated draws for a scaled or turned one, word for word (corners, colour scaled by alpha,
   the additive or tinted CLUT), without its calls. Each quad sets its own page, so anm_page follows.
   _add returns 0 for anything else (unscaled and unturned: a rectangle; anchored; not additive), and
   for a full run: the caller ends the run, draws it the long way, and begins again. */
#define RND(v)  (((v) + 0x8000) >> 16)
#define QXY(x, y)   ((u32)(y) << 16 | ((u32)(x) & 0xFFFF))

static u32 *qp, *qfirst, *qlast, *qend;

void anm_quads_begin(int n)
{
    qfirst = qp = prim_open(n * 10 + 4);
    qlast = 0;
    qend = qp ? qp + n * 10 : 0;
}

void anm_quads_end(void)
{
    if (qp)
        prim_close(qfirst, qlast, qp);
    qp = 0;
}

int anm_quads_add(AnmVm *vm)
{
    AnmSprite *s = vm->sprite;
    u32 c = vm->color, a = c >> 24, r, g, b, page, *p;
    s32 w2, h2, left, top, x, y, hw, hh, sn, cs, qa, qb, qc, qd;
    int xy[8], i, u1, v1;
    u16 clut;

    if (!qp || qp + 10 > qend || !s || !c ||
        (vm->flags & (VM_VISIBLE | VM_VISIBLE_OVR | VM_ADDITIVE | VM_ANCHOR_LEFT | VM_ANCHOR_TOP))
        != (VM_VISIBLE | VM_VISIBLE_OVR | VM_ADDITIVE))
        return 0;
    if (vm->rot[2]) {                               /* anm_draw_2d_rotated's corners */
        x = RND(vm->pos[0]) * 8;
        y = RND(vm->pos[1]) * 8;
        hw = RND((s->pw * vm->sx) >> 1) * 8;
        hh = RND((s->ph * vm->sy) >> 1) * 8;
        sn = isin14(vm->rot[2]);
        cs = icos14(vm->rot[2]);
        qa = hw * cs, qb = hh * sn, qc = hh * cs, qd = hw * sn;   /* four products, not sixteen: the same sums */
        xy[0] = (int)((((-qa - qb) >> 14) + x + 8) >> 4);
        xy[1] = (int)((((-qc + qd) >> 14) + y + 8) >> 4);
        xy[2] = (int)((((qa - qb) >> 14) + x + 8) >> 4);
        xy[3] = (int)((((-qc - qd) >> 14) + y + 8) >> 4);
        xy[4] = (int)((((-qa + qb) >> 14) + x + 8) >> 4);
        xy[5] = (int)((((qc + qd) >> 14) + y + 8) >> 4);
        xy[6] = (int)((((qa + qb) >> 14) + x + 8) >> 4);
        xy[7] = (int)((((qc - qd) >> 14) + y + 8) >> 4);
    } else {                                        /* anm_draw_2d's */
        if (vm->sx == FX(1) && vm->sy == FX(1))
            return 0;
        w2 = s->pw * vm->sx;
        h2 = s->ph * vm->sy;
        left = vm->pos[0] - (w2 >> 1);
        top = vm->pos[1] - (h2 >> 1);
        xy[0] = xy[4] = RND(left) >> 1;
        xy[1] = xy[3] = RND(top) >> 1;
        xy[2] = xy[6] = RND(left + w2) >> 1;
        xy[5] = xy[7] = RND(top + h2) >> 1;
    }
    if (vm->flags & VM_COLOR_ADD) {                 /* emit's additive case */
        clut = anm_tint(s, 1, c & 0xFFFFFF);
        r = g = b = (a * 65535) >> 17;
    } else {
        clut = (u16)(s->clut + 64);
        if ((c & 0x00FFFFFF) == 0x00FFFFFF)
            r = g = b = (a * 65535) >> 17;          /* 255 * 257, once */
        else {
            r = ((c >> 16 & 255) * a * 257) >> 17;
            g = ((c >> 8 & 255) * a * 257) >> 17;
            b = ((c & 255) * a * 257) >> 17;
        }
    }
    page = s->tpage | 1 << 5;
    u1 = s->u + s->w;
    v1 = s->v + s->h;
    if (u1 > 255)
        u1 = 255;
    if (v1 > 255)
        v1 = 255;
    p = qp;
    *p = 9u << 24 | ((u32)(p + 10) & 0x00FFFFFF);
    p[1] = 0x2E000000 | b << 16 | g << 8 | r;
    p[2] = QXY(xy[0], xy[1]);
    p[3] = (u32)clut << 16 | s->v << 8 | s->u;
    p[4] = QXY(xy[2], xy[3]);
    p[5] = page << 16 | s->v << 8 | u1;
    p[6] = QXY(xy[4], xy[5]);
    p[7] = v1 << 8 | s->u;
    p[8] = QXY(xy[6], xy[7]);
    p[9] = v1 << 8 | u1;
    qlast = p;
    qp = p + 10;
    anm_page = page;
    return 1;
}

/* the enemies' lasers: body, then glow; bullets_draw calls it first */
void lasers_draw(void)
{
    Laser *l = lasers;
    s32 cx, cy, mid, k;
    int i;

    /* body then glow, each laser; additive, so mostly straight into one list run (anm_quads_add) */
    anm_quads_begin(2 * MAX_ENEMY_LASERS);
    for (i = 0; i < MAX_ENEMY_LASERS; i++, l++) {
        if (!l->used)
            continue;
        fx_sincosmul(&cx, &cy, l->angle, FX(1));
        mid = (l->end - l->start) / 2 + l->start;
        l->vm.pos[0] = fxmul(cx, mid) + l->x + REGION_X;
        l->vm.pos[1] = fxmul(cy, mid) + l->y + REGION_Y;
        if (!anm_quads_add(&l->vm)) {
            anm_quads_end();
            anm_draw_2d_rotated(&l->vm);
            anm_quads_begin(2 * (MAX_ENEMY_LASERS - i));
        }
        if (l->start < FX(16) || l->speed == 0) {
            l->glow.pos[0] = fxmul(cx, l->start) + l->x + REGION_X;
            l->glow.pos[1] = fxmul(cy, l->start) + l->y + REGION_Y;
            l->glow.color = l->vm.color | 0xFF000000;
            l->glow.flags |= VM_COLOR_ADD;
            k = fxmul(l->max_width / 10, fxdiv(FX(16) - l->start, FX(16)));
            if (k < 0)
                k = l->max_width / 10;
            l->glow.sx = l->glow.sy = k;
            if (!anm_quads_add(&l->glow)) {
                anm_quads_end();
                anm_draw_2d_rotated(&l->glow);
                anm_quads_begin(2 * (MAX_ENEMY_LASERS - i));
            }
        }
    }
    anm_quads_end();
}

void effects_debug(void)
{
    int i, n = 0;

    for (i = 0; i < MAX_EFFECTS && n < 12; i++)
        if (effects[i].s.used) {
            n++;
            printf("effect %d: id %d script %d sprite %d at %d,%d color %x flags %x sx %d\n", i, effects[i].s.id,
                   effects[i].vm.script_id, effects[i].vm.sprite_id, (int)(effects[i].s.x >> 16),
                   (int)(effects[i].s.y >> 16), (int)effects[i].vm.color, effects[i].vm.flags,
                   (int)effects[i].vm.sx);
        }
}

void effect_set_motion(struct Effect *e, s32 vx, s32 vy, s32 ax, s32 ay)    /* velocity, acceleration */
{
    e->s.vx = vx, e->s.vy = vy, e->s.ax = ax, e->s.ay = ay;
}
