/* Particles: EffectManager.cpp in fixed point. */
#include "effect.h"
#include "anm.h"
#include "fx.h"

#define REGION_X    FX(32)
#define REGION_Y    FX(16)

typedef struct {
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

void effect_spawn(int id, s32 x, s32 y, int count, u32 tint)
{
    Effect *e = &effects[next_effect];
    int i;

    if (id < 0 || id >= 20 || count <= 0)
        return;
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
                return;
        }
        e = next_effect ? e + 1 : &effects[0];
    }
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
        case CB_ORBIT:                  /* the boss's orbiting lights: with the boss */
            break;
        }
        if (!anm_run(&e->vm))
            s->used = 0;
        s->timer++;
    }
}

void effects_draw(void)
{
    Effect *e = effects;
    int i;

    for (i = 0; i < MAX_EFFECTS; i++, e++) {
        if (!e->s.used)
            continue;
        e->vm.pos[0] = e->s.x + REGION_X;
        e->vm.pos[1] = e->s.y + REGION_Y;
        anm_draw_2d_rotated(&e->vm);
    }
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
