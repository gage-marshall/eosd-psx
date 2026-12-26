/*
 * The bosses' special moves: the decomp's EnemyEclInstr.cpp (g_EclExInsn), in fixed point. ECL's
 * EX_INS_CALL runs one now; EX_INS_REPEAT sets one to run every frame after the script (the context's
 * func, kept on its call stack as the PC's funcSetFunc). arg is the instruction's second word, or 0
 * when repeated (the repeated ones don't read it).
 */
#include "types.h"
#include "fx.h"
#include "rng.h"
#include "gm.h"
#include "anm.h"
#include "bullet.h"
#include "effect.h"
#include "player.h"
#include "sound.h"
#include "enemy.h"
#include "exins.h"

#define RAD(d)          ((s32)((d) * 205887L / 180))    /* RADIANS(d), 16.16 */
#define SIZE_MEDIUM     30          /* BULLET_SIZE_MEDIUM */
#define LASER_BEAM      1
#define FAN_AIMED       0           /* BulletAimMode */
#define FAN             1
#define WHITE16         15          /* BulletColor16 */
#define DARK_RED16      1
#define RED16           2
#define CYAN16          8
#define BLUE8           3           /* BulletColor8 */
#define GREEN8          5
#define TYPE_BALL       3           /* BulletType */
#define TYPE_DAGGER     8
#define ENEMY_END       0x1A5       /* ANM_SCRIPT_ENEMY_END */
#define CENTER_X        FX(192)     /* GAME_REGION_CENTER_X */
#define CENTER_Y        FX(224)

int gm_time_stopped;                /* GameManager's isTimeStopped: Sakuya's */

static int live(Bullet *b)
{
    return b->state != BULLET_INACTIVE && b->state != BULLET_DESPAWNING;
}

static void zero_shooter(Shooter *s)
{
    u8 *p = (u8 *)s;
    int i;

    for (i = 0; i < (int)sizeof *s; i++)
        p[i] = 0;
}

/* 0: CirnoRainbowBallJank. arg 0 freezes every bullet white; 1 sends them off at random */
static void cirno_rainbow(Enemy *e, s32 arg)
{
    Bullet *b = bullets;
    int i;

    effect_spawn(PARTICLE_FLASH, e->pos[0], e->pos[1], 1, 0xFFFFFFFF);
    for (i = 0; i < MAX_ENEMY_BULLETS; i++, b++) {
        if (!live(b))
            continue;
        bullet_recolor(b, WHITE16);
        if (arg == 0) {
            b->speed = 0;
            b->vx = b->vy = 0;
        } else if (arg == 1) {
            b->ex_flags |= EX_ACCELERATION;
            b->ex_duration = 220;
            b->timer = 0;
            fx_sincosmul(&b->accx, &b->accy, fx_rand(FX_2PI) - FX_PI, FX(1) / 100);
        }
    }
}

/* 1: ShootAtRandomArea: the enemy's pattern from a random point in an arg x 0.75 arg box about it */
static void random_area(Enemy *e, s32 arg)
{
    s32 r = FX(arg);

    e->shot.x = fx_rand(r) + e->pos[0] - r / 2;
    r = r * 3 / 4;
    e->shot.y = fx_rand(r) + e->pos[1] - r / 2;
    bullets_spawn_pattern(&e->shot);
}

/* 2: ShootStarPattern, repeated: a five-pointed star drawn from the boss toward the player, int2 of
   int3 frames along, float3 its size */
static s32 star_from[2], star_to[2], star_angle[6];

static void star_pattern(Enemy *e, s32 arg)
{
    s32 t, lerp, bx, by, ox, oy, mx, my, speed;
    int i;

    (void)arg;
    if (e->ctx.i[1] >= e->ctx.i[2]) {
        e->ctx.func = -1;
        return;
    }
    if (e->ctx.i[1] == 0) {
        star_from[0] = e->pos[0], star_from[1] = e->pos[1];
        star_to[0] = player.x, star_to[1] = player.y;
        star_angle[0] = fx_rand(FX_2PI) - FX_PI;
        star_angle[1] = fx_reduce_add(star_angle[0], FX_PI * 4 / 5);
    }
    if (e->ctx.i[1] % 30 == 0) {
        star_angle[0] = star_angle[1];
        for (i = 1; i < 6; i++)
            star_angle[i] = fx_reduce_add(star_angle[i - 1], FX_PI * 4 / 5);
    }
    if (e->ctx.i[1] % 6 == 0) {
        t = fxdiv(FX(e->ctx.i[1]), FX(e->ctx.i[2]));
        lerp = t / 10;
        bx = star_from[0] + fxmul(star_to[0] - star_from[0], lerp);
        by = star_from[1] + fxmul(star_to[1] - star_from[1], lerp);
        t += FX(1) / 2;
        e->shot.angle1 = fxmul(FX_PI / 3, t);
        lerp = FX(e->ctx.i[1] % 30) / 30;
        for (i = 0; i < 5; i++) {
            fx_sincosmul(&ox, &oy, star_angle[i], e->ctx.f[2]);
            fx_sincosmul(&mx, &my, star_angle[i + 1], e->ctx.f[2]);
            e->shot.x = bx + ox + fxmul(mx - ox, lerp);
            e->shot.y = by + oy + fxmul(my - oy, lerp);
            speed = e->shot.speed1;
            e->shot.speed1 = fx_rand(e->shot.speed2) + e->shot.speed1;
            bullets_spawn_pattern(&e->shot);
            e->shot.speed1 = speed;
            e->shot.angle1 -= fxmul(FX_PI / 6, t);
        }
        sound_play(SOUND_BULLET_4);
    }
    e->ctx.i[1]++;
}

/* 3: PatchouliShottypeSetVars: her three cards for the player's shot type */
static void patchouli_vars(Enemy *e, s32 arg)
{
    static s8 cards[4][3] = {       /* Lava Cromlech 0, Forest Blaze 1, Water Elf 2, Mercury Poison 3,
                                       Emerald Megalith 4 */
        {0, 3, 1}, {2, 3, 4}, {1, 4, 0}, {4, 2, 3}
    };
    int s = player.shot & 3;

    (void)arg;
    e->ctx.i[0] = cards[s][0];
    e->ctx.i[1] = cards[s][1];
    e->ctx.i[2] = cards[s][2];
}

/* 4: Stage56Func4: arg 0 or 1 sets the time stop; 2 turns some of the big bullets green and sends them
   off (14 below Hard, 52 from it) */
static void time_stop(Enemy *e, s32 arg)
{
    Bullet *b = bullets;
    int i, left;
    s32 dx, dy;

    if (arg < 2) {
        effect_spawn(PARTICLE_FLASH, e->pos[0], e->pos[1], 1, 0xFFFFFFFF);
        gm_time_stopped = arg;
    } else {
        left = difficulty <= NORMAL ? 14 : 52;
        for (i = 0; i < MAX_ENEMY_BULLETS; i++, b++) {
            if (!live(b))
                continue;
            if (b->height >= SIZE_MEDIUM && b->color != GREEN8 && (rng_u16() & 3) == 0) {
                bullet_recolor(b, GREEN8);
                dx = b->x - player.x, dy = b->y - player.y;
                if (fx_length(dx, dy) > FX(128))
                    b->angle = difficulty <= NORMAL ? fx_rand(FX_PI * 3 / 4) + FX_PI / 4 : fx_rand(FX_2PI);
                else
                    b->angle = fx_atan2(dy, dx) + FX_HALF_PI + fx_rand(FX_2PI);
                fx_sincosmul(&b->vx, &b->vy, b->angle, b->speed);
                if (--left == 0)
                    break;
            }
        }
    }
    e->ctx.i[1] = 0;
}

/* 5: Stage5Func5, repeated: every 9 frames a sweep of daggers from a point off to the player's side */
static void dagger_sweep(Enemy *e, s32 arg)
{
    static Shooter s;
    s32 ix, iy, ox, oy, mx, my, n, seed, c, sn, angle, t;
    int k, i;

    (void)arg;
    if (e->ctx.i[1] % 9 == 0) {
        k = e->ctx.i[1] / 9;
        zero_shooter(&s);
        s.sprite = TYPE_DAGGER;
        s.aim = FAN_AIMED;
        s.count1 = difficulty <= NORMAL ? 1 : 3;
        s.count2 = 1;
        s.angle2 = FX_PI / 6;
        seed = FX(1) / 2 - FX(k) / 18;
        mx = player.x - e->pos[0], my = player.y - e->pos[1];
        n = fx_length(mx, my);
        ix = n ? fxdiv(mx, n) : 0, iy = n ? fxdiv(my, n) : 0;
        ix *= k & 1 ? -256 : 256, iy *= k & 1 ? -256 : 256;
        ox = fxmul(mx, seed) + ix, oy = fxmul(my, seed) + iy;
        ix = -ix, iy = -iy;
        c = fx_cos(fx_ba(FX_PI / 4)), sn = fx_sin(fx_ba(FX_PI / 4));
        mx = ix, my = iy;
        ix = fxmul(mx, c) + fxmul(my, sn);
        iy = -fxmul(mx, sn) + fxmul(my, c);
        c = fx_cos(fx_ba(-FX_PI / 18)), sn = fx_sin(fx_ba(-FX_PI / 18));
        s.angle1 = 0;
        angle = -FX_PI / 4;
        for (i = 0; i < 9; i++, angle += FX_PI / 18) {
            mx = ix, my = iy;
            ix = fxmul(mx, c) + fxmul(my, sn);
            iy = -fxmul(mx, sn) + fxmul(my, c);
            s.x = ix + e->pos[0] + ox;
            s.y = iy + e->pos[1] + oy;
            s.speed1 = FX(2);
            if ((k & 1) && difficulty <= NORMAL)
                s.angle1 = angle;
            s.color = BLUE8;
            bullets_spawn_pattern(&s);
        }
        sound_play(SOUND_BULLET);
        (void)t;
    }
    e->ctx.i[1]++;
}

/* 6: BatWingEffect, repeated: dim blue sparks off the boss in a pair of wings */
static void bat_wings(Enemy *e, s32 arg)
{
    struct Effect *fx;
    int m, k;
    s32 dist, ang, x, y, vx, vy;

    (void)arg;
    if (e->invisible) {
        for (k = 0; k < e->orbit_count; k++)    /* ResetOrbitEffects */
            if (e->orbit[k]) {
                effect_fade(e->orbit[k]);
                e->orbit[k] = 0;
            }
        e->orbit_count = 0;
        return;
    }
    e->bat_angle += RAD(1);
    if (e->bat_angle >= RAD(45))
        e->bat_angle -= RAD(90);
    if (e->bat_timer > 120 || (e->bat_timer > 60 && e->bat_timer % 2 == 0) ||
        (e->bat_timer > 30 && e->bat_timer % 4 == 0) || e->bat_timer % 8 == 0) {
        m = e->bat_timer % 16;
        m = (int)rng_u16_range(m / 2) + m / 2;
        dist = FX(m) * 160 / 16 + FX(32);
        ang = e->bat_angle - m * RAD(180) / 40;
        for (k = 0; k < 2; k++) {
            fx_sincosmul(&x, &y, ang, dist);
            x = k ? e->pos[0] - x : e->pos[0] + x;
            y = e->pos[1] + y;
            fx = effect_spawn(PARTICLE_DIM_SPARK, x, y, 1, 0xFF3030FF);
            vx = (fx_rand(FX(40)) - FX(20)) / 60;
            vy = FX(8) * m / 60 - FX(4) / 15;
            if (fx)
                effect_set_motion(fx, vx, vy, -vx / 120, -vy / 120);
        }
    }
    e->bat_timer++;
}

/* 7: Stage6Func7: two webs of lasers (arg 0) or of the enemy's own pattern (arg 1) about the boss */
static void laser_web(Enemy *e, s32 arg)
{
    static Shooter s;
    s32 px[8], py[8], ang, diff, len, r = fx_rand(FX_2PI), dx, dy;
    int outer, inner, i;

    for (outer = 0; outer < 2; outer++) {
        ang = outer == 0 ? -FX_PI + r : -FX_PI * 7 / 8 + r;
        diff = outer == 0 ? FX_PI / 4 : -FX_PI / 4;
        for (i = 0; i < 8; i++) {
            fx_sincosmul(&dx, &dy, ang, FX(32));
            px[i] = e->pos[0] + dx, py[i] = e->pos[1] + dy;
            ang += FX_PI / 4;
        }
        ang = outer == 0 ? -FX_PI + r : -FX_PI * 7 / 8 + r;
        for (inner = 0; inner < 3; inner++) {
            len = inner < 2 ? FX(112) : FX(480);
            for (i = 0; i < 8; i++) {
                if (arg == 0) {
                    zero_shooter(&s);
                    s.x = px[i], s.y = py[i];
                    s.sprite = LASER_BEAM;
                    s.color = difficulty <= NORMAL ? RED16 : CYAN16;
                    s.angle1 = ang;
                    s.speed1 = 0;
                    s.ex_f[0] = 0;
                    s.ex_f[1] = s.ex_f[2] = difficulty <= NORMAL ? len : FX(440);
                    s.ex_f[3] = difficulty <= NORMAL ? FX(28) : FX(20);
                    s.ex_i[0] = inner * 16 + 60;
                    s.ex_i[1] = 90 - inner * 16;
                    s.ex_i[2] = 16;
                    s.ex_i[3] = 50;
                    s.ex_i[4] = 16;
                    s.flags = 2;            /* LASER_FLAG_UNUSED */
                    laser_spawn(&s, 0);
                } else {
                    e->shot.x = px[i], e->shot.y = py[i];
                    bullets_spawn_pattern(&e->shot);
                }
                fx_sincosmul(&dx, &dy, ang, len);
                px[i] += dx, py[i] += dy;
                ang += FX_PI / 4;
            }
            ang += diff - FX_2PI;
        }
    }
}

/* 8: Stage6Func8: a dark red ball over every big bullet; int3 their count */
static void big_to_balls(Enemy *e, s32 arg)
{
    static Shooter s;
    Bullet *b = bullets;
    int i, n = 0;

    (void)arg;
    for (i = 0; i < MAX_ENEMY_BULLETS; i++, b++) {
        if (!live(b) || b->height < SIZE_MEDIUM)
            continue;
        zero_shooter(&s);
        s.x = b->x, s.y = b->y;
        s.sprite = TYPE_BALL;
        s.color = DARK_RED16;
        s.angle1 = fx_rand(FX_2PI) - FX_PI;
        s.speed1 = 0;
        s.count1 = s.count2 = 1;
        s.flags = EX_SPAWN_EFFECT_LONG;
        s.aim = FAN;
        bullets_spawn_pattern(&s);
        n++;
    }
    e->ctx.i[2] = n;
}

static void release(Bullet *b, s32 angle)       /* the still small bullets: off, accelerating */
{
    b->ex_flags |= EX_ACCELERATION;
    bullet_recolor(b, RED16);
    b->speed = FX(1) / 100;
    b->timer = 0;
    b->ex_duration = 120;
    fx_sincosmul(&b->accx, &b->accy, angle, FX(1) / 100);
}

/* 9: Stage6Func9: the still small bullets start off, turned by their distance from the boss */
static void release_spiral(Enemy *e, s32 arg)
{
    Bullet *b = bullets;
    s32 r = fx_rand(FX_2PI) - FX_PI, d;
    int i;

    (void)arg;
    effect_spawn(PARTICLE_FLASH, e->pos[0], e->pos[1], 1, 0xFFFFFFFF);
    for (i = 0; i < MAX_ENEMY_BULLETS; i++, b++) {
        if (!live(b) || b->height >= SIZE_MEDIUM || b->speed != 0)
            continue;
        d = fx_length(e->pos[0] - b->x, e->pos[1] - b->y);
        release(b, fxmul(d, FX_PI) / 256 + r);
    }
}

/* 11: Stage6Func11: the same, at random angles */
static void release_random(Enemy *e, s32 arg)
{
    Bullet *b = bullets;
    int i;

    (void)arg;
    (void)fx_rand(FX_2PI);              /* the PC draws an unused angle first */
    effect_spawn(PARTICLE_FLASH, e->pos[0], e->pos[1], 1, 0xFFFFFFFF);
    for (i = 0; i < MAX_ENEMY_BULLETS; i++, b++) {
        if (!live(b) || b->height >= SIZE_MEDIUM || b->speed != 0)
            continue;
        release(b, fx_rand(FX_2PI) - FX_PI);
    }
}

/* 10: BatTransformation, repeated: the wings, and while a bomb runs Remilia is a swarm of bats */
static void bat_transform(Enemy *e, s32 arg)
{
    if (e->life <= 0)
        return;
    bat_wings(e, arg);
    if (player.bomb.active) {
        if (e->pose_left >= 0) {
            anm_set_script(&e->vm, ENEMY_END);
            e->pose_left = -1;
        }
        e->interactable = 0;
        e->transform_timer = 60;
    } else if (e->transform_timer > 0 && --e->transform_timer == 0) {
        if (e->pose_left < 0) {
            anm_set_script(&e->vm, 0x100 + 160);
            e->pose_left = 161;
        }
        e->interactable = 1;
    }
}

/* 12: Stage4Func12: the enemy's pattern from 64 along each of its first 8 lasers */
static void along_lasers(Enemy *e, s32 arg)
{
    int i, k;
    s32 dx, dy;

    (void)arg;
    for (i = 0; i < 8; i++) {
        k = e->lasers[i];
        if (k < 0 || !lasers[k].used)
            continue;
        fx_sincosmul(&dx, &dy, lasers[k].angle, FX(64));
        e->shot.x = e->pos[0] + dx, e->shot.y = e->pos[1] + dy;
        bullets_spawn_pattern(&e->shot);
    }
}

/* 13: StageXFunc13, every 6th call: arg copies of the pattern on a ring of float3 about the centre */
static void ring_patterns(Enemy *e, s32 arg)
{
    static Shooter s;
    s32 ang = e->ctx.f[1];
    int i;

    if (e->ctx.i[2] % 6 == 0 && arg > 0) {
        s = e->shot;
        for (i = 0; i < arg; i++, ang += FX_2PI / arg) {
            fx_sincosmul(&s.x, &s.y, ang, e->ctx.f[2]);
            s.x += CENTER_X, s.y += CENTER_Y;
            s.angle1 = ang + e->ctx.f[0];
            bullets_spawn_pattern(&s);
        }
    }
    e->ctx.i[2]++;
}

/* 14: StageXFunc14: the pattern every 48 along each live laser; int3 how many lasers */
static void along_lasers_all(Enemy *e, s32 arg)
{
    Laser *l;
    int i, k;
    s32 off, c, sn;

    (void)arg;
    e->ctx.i[2] = 0;
    for (i = 0; i < 8; i++) {
        k = e->lasers[i];
        if (k < 0 || !lasers[k].used)
            continue;
        l = &lasers[k];
        c = fx_cos(fx_ba(l->angle)), sn = fx_sin(fx_ba(l->angle));
        for (off = l->start; l->end > off; off += FX(48)) {
            e->shot.x = fxmul(c, off) + l->x;
            e->shot.y = fxmul(sn, off) + l->y;
            bullets_spawn_pattern(&e->shot);
        }
        e->ctx.i[2]++;
    }
}

/* 15: StageXFunc15: still small bullets near each big one start off, fanned out from the boss */
static void fan_from_big(Enemy *e, s32 arg)
{
    Bullet *b = bullets, *in;
    int i, j, n = 0;
    s32 ea, a;

    for (i = 0; i < MAX_ENEMY_BULLETS; i++, b++) {
        if (!live(b) || b->height < SIZE_MEDIUM)
            continue;
        n++;
        ea = fx_atan2(b->y - e->pos[1], b->x - e->pos[0]);
        for (j = 0, in = bullets; j < MAX_ENEMY_BULLETS; j++, in++) {
            if (!live(in) || in->height >= SIZE_MEDIUM || in->speed != 0 ||
                fx_length(in->x - b->x, in->y - b->y) >= FX(64))
                continue;
            in->ex_flags |= EX_ACCELERATION;
            in->speed = FX(1) / 100;
            in->timer = 0;
            in->ex_duration = 120;
            a = fx_atan2(in->y - e->pos[1], in->x - e->pos[0]);
            in->angle = fxmul(a - ea, FX(22) / 10) + ea;
            fx_sincosmul(&in->accx, &in->accy, in->angle, FX(1) / 100);
            bullet_recolor(in, in->color + 1);
        }
    }
    bat_transform(e, arg);
    e->ctx.i[2] = n;
}

/* 16: FlandreFinalContextUpdate: her last card's rings tighten as her life runs down (or after 7200) */
static s32 ramp_down(s32 high, s32 low, s32 life)  /* RAMP_DOWN_RANGE(high, low, life, 6000), 16.16 */
{
    return high - low / 6000 * life;
}

static void flandre_final(Enemy *e, s32 arg)
{
    s32 life = e->phase_timer >= 7200 ? 0 : e->life, r;

    if (arg == 0) {
        e->ctx.f[2] = ramp_down(FX(2), FX(1), life);
        e->ctx.c[0] = 40 + life * 240 / 6000;           /* RAMP_UP_RANGE(40, 240, life, 6000) */
    } else {
        r = ramp_down(FX(320), FX(160), life);
        e->ctx.f[1] = fx_rand(r) + FX(192) - r / 2;
        r = ramp_down(FX(128), FX(64), life);
        e->ctx.f[2] = fx_rand(r) + FX(96) - r / 2;
    }
}

static void (*funcs[EXINS_COUNT])(Enemy *, s32) = {
    cirno_rainbow, random_area, star_pattern, patchouli_vars, time_stop, dagger_sweep, bat_wings,
    laser_web, big_to_balls, release_spiral, bat_transform, release_random, along_lasers, ring_patterns,
    along_lasers_all, fan_from_big, flandre_final
};

void exins_call(Enemy *e, int k, s32 arg)
{
    if (k >= 0 && k < EXINS_COUNT)
        funcs[k](e, arg);
}
