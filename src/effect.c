/* Particles: EffectManager.cpp in fixed point. */
#include "gm.h"
#include "effect.h"
#include "anm.h"
#include "fx.h"

#define REGION_X    region_x    /* the game region's place: gm.c, moved by the screen shake */
#define REGION_Y    region_y

typedef struct Effect {
    AnmVm vm;
    EffectState s;
} Effect;

static Effect effects[MAX_EFFECTS];
static int next_effect;
int effect_count;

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

void effects_init(void)
{
    int i;

    for (i = 0; i < MAX_EFFECTS; i++)
        effects[i].s.used = 0;
    next_effect = 0;
    effect_count = 0;
}

Effect *effect_spawn(int id, s32 x, s32 y, int count, u32 tint)
{
    Effect *e = &effects[next_effect];
    int i;

    if (id < 0 || id >= 20 || count <= 0)
        return 0;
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
    return 0;                           /* full: the last ones are dropped */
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

void effects_update(void)
{
    Effect *e = effects;
    EffectState *s;
    int i;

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
        s->timer++;
    }
}

/* The commonest effect, an unrotated scaled additive sprite (sparks, glows), straight into one open run of
   the list rather than through anm_draw_2d's general path: the same quad, word for word (its corners as
   anm_draw_2d works them, its colour scaled by alpha as emit's additive case, the additive CLUT). The
   quad's own page word sets the GPU's page, so anm_page follows it. Anything else closes the run and goes
   the long way, keeping the pool's order. */
#define RND(v)  (((v) + 0x8000) >> 16)
#define QXY(x, y)   ((u32)(y) << 16 | ((u32)(x) & 0xFFFF))

static u32 *bp, *bfirst, *blast;

static void run_close(void)
{
    if (bp)
        prim_close(bfirst, blast, bp);
    bp = 0;
}

static int draw_quick(AnmVm *vm)
{
    AnmSprite *s = vm->sprite;
    u32 c = vm->color, a = c >> 24, r, g, b, page, *p;
    s32 w2, h2, left, top;
    int x0, y0, x1, y1, u0, v0, u1, v1;

    if (!s || !c || vm->rot[2] || (vm->sx == FX(1) && vm->sy == FX(1)) ||
        (vm->flags & (VM_VISIBLE | VM_VISIBLE_OVR | VM_ADDITIVE | VM_COLOR_ADD | VM_ANCHOR_LEFT | VM_ANCHOR_TOP))
        != (VM_VISIBLE | VM_VISIBLE_OVR | VM_ADDITIVE))
        return 0;
    w2 = s->pw * vm->sx;
    h2 = s->ph * vm->sy;
    left = vm->pos[0] - (w2 >> 1);
    top = vm->pos[1] - (h2 >> 1);
    x0 = RND(left) >> 1;
    y0 = RND(top) >> 1;
    x1 = RND(left + w2) >> 1;
    y1 = RND(top + h2) >> 1;
    if ((c & 0x00FFFFFF) == 0x00FFFFFF)
        r = g = b = (a * 65535) >> 17;              /* 255 * 257: the same sum, once */
    else {
        r = ((c >> 16 & 255) * a * 257) >> 17;
        g = ((c >> 8 & 255) * a * 257) >> 17;
        b = ((c & 255) * a * 257) >> 17;
    }
    page = s->tpage | 1 << 5;
    u0 = s->u, v0 = s->v, u1 = s->u + s->w, v1 = s->v + s->h;
    if (u1 > 255)
        u1 = 255;
    if (v1 > 255)
        v1 = 255;
    blast = bp;
    *bp = 9u << 24 | ((u32)(bp + 10) & 0x00FFFFFF);
    p = bp + 1;
    bp += 10;
    p[0] = 0x2E000000 | b << 16 | g << 8 | r;
    p[1] = QXY(x0, y0);
    p[2] = (u32)(u16)(s->clut + 64) << 16 | v0 << 8 | u0;
    p[3] = QXY(x1, y0);
    p[4] = page << 16 | v0 << 8 | u1;
    p[5] = QXY(x0, y1);
    p[6] = v1 << 8 | u0;
    p[7] = QXY(x1, y1);
    p[8] = v1 << 8 | u1;
    anm_page = page;
    return 1;
}

void effects_draw(void)
{
    Effect *e = effects;
    int i, n = effect_count;

    bp = 0;
    for (i = 0; i < MAX_EFFECTS; i++, e++) {
        if (!e->s.used)
            continue;
        e->vm.pos[0] = e->s.x + REGION_X;
        e->vm.pos[1] = e->s.y + REGION_Y;
        if (!bp && n > 0) {
            bfirst = bp = prim_open(n * 10 + 4);
            blast = 0;
        }
        n--;
        if (bp && draw_quick(&e->vm))
            continue;
        run_close();
        anm_draw_2d_rotated(&e->vm);
    }
    run_close();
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
