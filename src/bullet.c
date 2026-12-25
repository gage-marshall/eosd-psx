/*
 * Enemy bullets: BulletManager.cpp in fixed point. SpawnSingleBullet, SpawnBulletPattern, the
 * despawns, BulletManager_OnUpdate's bullet half and the bullet draws, in the PC's order of work.
 */
#include "bullet.h"
#include "fx.h"
#include "player.h"
#include "rng.h"

#define REGION_X    FX(32)
#define REGION_Y    FX(16)
#define REGION_W    FX(384)
#define REGION_H    FX(448)

#define SCRIPT_RING_BALL    0x201
#define SCRIPT_BALL         0x203
#define SCRIPT_FIREBALL     0x207

Bullet bullets[MAX_ENEMY_BULLETS];
int bullet_count;
static int next_bullet;

/* g_BulletAnmScripts: the bullet, its fast, normal and slow spawn effects, its despawn effect */
static short scripts[BULLET_TYPES][5] = {
    {0x200, 0x20E, 0x20F, 0x210, 0x20B},    /* pellet: tiny */
    {0x201, 0x211, 0x212, 0x213, 0x20C},    /* ring ball: small */
    {0x202, 0x211, 0x212, 0x213, 0x20C},    /* rice */
    {0x203, 0x211, 0x212, 0x213, 0x20C},    /* ball */
    {0x204, 0x211, 0x212, 0x213, 0x20C},    /* kunai */
    {0x205, 0x211, 0x212, 0x213, 0x20C},    /* shard */
    {0x206, 0x214, 0x214, 0x214, 0x20D},    /* big ball: large */
    {0x207, 0x214, 0x214, 0x214, 0x20D},    /* fireball: medium, with the large effects */
    {0x208, 0x214, 0x214, 0x214, 0x20D},    /* dagger: large */
    {0x29A, 0x29C, 0x29C, 0x29C, 0x29B},    /* bubble: huge */
};
static AnmVm templates[BULLET_TYPES][5];
static s32 graze_size[BULLET_TYPES];
static u8 heights[BULLET_TYPES];

/* g_BulletSpawnEffects16Colors and 8Colors: white, red, blue, green, yellow */
static u8 effect16[16] = {0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 4, 4, 4, 0};
static u8 effect8[8] = {0, 1, 1, 2, 2, 3, 4, 0};

int bullets_init(void)
{
    int i, j, h;

    if (anm_load("etama3", 0x200) || anm_load("etama4", 0x29A))
        return -1;
    for (i = 0; i < BULLET_TYPES; i++) {
        for (j = 0; j < 5; j++)
            anm_set_script(&templates[i][j], scripts[i][j]);
        templates[i][0].base_sprite_id = templates[i][0].sprite_id;
        h = templates[i][0].sprite ? templates[i][0].sprite->ph : 16;
        heights[i] = (u8)h;
        if (h <= 8)
            graze_size[i] = FX(4);
        else if (h <= 16)
            graze_size[i] = i == 2 || i == 5 ? FX(4) : i == 4 ? FX(5) : FX(6);
        else if (h <= 32)
            graze_size[i] = i == 7 ? FX(11) : i == 8 ? FX(9) : FX(16);
        else
            graze_size[i] = FX(32);
    }
    for (i = 0; i < MAX_ENEMY_BULLETS; i++)
        bullets[i].state = BULLET_INACTIVE;
    next_bullet = 0;
    return 0;
}

/* the colour of a bullet's spawn and despawn effects, by its size */
static int effect_color(Bullet *b, int color)
{
    if (b->height <= 16)
        return effect16[color & 15];
    if (b->height <= 32)
        return b->type == 7 ? 1 : effect8[color & 7];
    return color;
}

static int spawn_single(Shooter *s, int i1, int i2, s32 aim)
{
    Bullet *b = &bullets[next_bullet];
    s32 angle = 0, speed;
    int i, type = s->sprite;

    for (i = 0; i < MAX_ENEMY_BULLETS; i++) {
        if (++next_bullet >= MAX_ENEMY_BULLETS)
            next_bullet = 0;
        if (b->state != BULLET_INACTIVE) {
            b++;
            if (next_bullet == 0)
                b = &bullets[0];
            continue;
        }
        break;
    }
    if (i >= MAX_ENEMY_BULLETS)
        return 1;
    speed = s->speed1 - (s->speed1 - s->speed2) * i2 / s->count2;
    switch (s->aim) {
    case 0:                             /* fan, aimed */
    case 1:                             /* fan */
        if (s->count1 & 1)
            angle += ((i1 + 1) / 2) * s->angle2;
        else
            angle += (i1 / 2) * s->angle2 + s->angle2 / 2;
        if (i1 & 1)
            angle = -angle;
        if (s->aim == 0)
            angle += aim;
        angle += s->angle1;
        break;
    case 2:                             /* circle, aimed */
        angle += aim;
        /* fall through */
    case 3:
        angle += i1 * FX_2PI / s->count1;
        angle += i2 * s->angle2 + s->angle1;
        break;
    case 4:                             /* offset circle, aimed */
        angle += aim;
        /* fall through */
    case 5:
        angle += FX_PI / s->count1;
        angle += i1 * FX_2PI / s->count1;
        angle += s->angle1;
        break;
    case 6:                             /* random angle */
        angle = fx_rand(s->angle1 - s->angle2) + s->angle2;
        break;
    case 7:                             /* random speed */
        speed = fx_rand(s->speed1 - s->speed2) + s->speed2;
        angle += i1 * FX_2PI / s->count1;
        angle += i2 * s->angle2 + s->angle1;
        break;
    case 8:                             /* random */
        angle = fx_rand(s->angle1 - s->angle2) + s->angle2;
        speed = fx_rand(s->speed1 - s->speed2) + s->speed2;
        break;
    }
    b->state = BULLET_FIRED;
    b->speed = speed;
    b->angle = fx_reduce(angle);
    b->x = s->x;
    b->y = s->y;
    fx_sincosmul(&b->vx, &b->vy, b->angle, speed);
    b->ex_flags = (u16)s->flags;
    b->color = s->color;
    b->type = (u8)type;
    b->height = heights[type];
    b->gw = b->gh = graze_size[type];
    b->grazed = 0;
    b->oob = 0;
    b->timer = 0;
    b->main_sprite = (s16)(templates[type][0].sprite_id + s->color);
    b->despawn_sprite = (s16)(templates[type][4].sprite_id + effect_color(b, s->color));
    if (b->ex_flags & (EX_SPAWN_EFFECT_SHORT | EX_SPAWN_EFFECT | EX_SPAWN_EFFECT_LONG)) {
        i = b->ex_flags & EX_SPAWN_EFFECT_SHORT ? 1 : b->ex_flags & EX_SPAWN_EFFECT ? 2 : 3;
        b->vm = templates[type][i];
        anm_set_sprite(&b->vm, b->vm.sprite_id + effect_color(b, s->color));
        b->state = (u8)(BULLET_FIRED + i);
    } else {
        b->vm = templates[type][0];
        anm_set_sprite(&b->vm, b->main_sprite);
    }
    if (b->ex_flags & EX_ACCELERATION) {
        /* the PC aims the acceleration with the angle before it is reduced */
        fx_sincosmul(&b->accx, &b->accy, s->ex_f[1] <= -FX(999) ? angle : s->ex_f[1], s->ex_f[0]);
        b->ex_duration = s->ex_i[0] > 0 ? s->ex_i[0] : 99999;
    } else if (b->ex_flags & EX_VELOCITY) {
        b->ex_vel = s->ex_f[0];
        b->ex_angvel = s->ex_f[1];
        b->ex_duration = s->ex_i[0];
    }
    if (b->ex_flags & EX_ANGLE) {
        b->ex_angle = s->ex_f[0];
        b->ex_speed = s->ex_f[1] >= 0 ? s->ex_f[1] : speed;
        b->ex_interval = s->ex_i[0];
        b->ex_count_max = s->ex_i[1];
        b->ex_count = 0;
    }
    if (b->ex_flags & EX_BOUNCE) {
        b->ex_speed = s->ex_f[0] >= 0 ? s->ex_f[0] : speed;
        b->ex_count_max = s->ex_i[0];
        b->ex_count = 0;
    }
    return 0;
}

void bullets_spawn_pattern(Shooter *s)
{
    int i1, i2;
    s32 aim = player_angle_to(s->x, s->y);

    for (i1 = 0; i1 < s->count2; i1++)
        for (i2 = 0; i2 < s->count1; i2++)
            if (spawn_single(s, i2, i1, aim))
                return;
    /* EX_SPAWN_SOUND: sounds come with phase 6 */
}

static void start_despawn(Bullet *b)
{
    b->state = BULLET_DESPAWNING;
    b->vm = templates[b->type][4];
    anm_set_sprite(&b->vm, b->despawn_sprite);
}

void bullets_despawn(int items)
{
    int i;
    Bullet *b = bullets;

    for (i = 0; i < MAX_ENEMY_BULLETS; i++, b++) {
        if (b->state == BULLET_INACTIVE || b->state == BULLET_DESPAWNING)
            continue;
        if (items)
            b->state = BULLET_INACTIVE;     /* and a star item, when items exist */
        else
            start_despawn(b);
    }
}

int bullets_despawn_for_score(int max)
{
    int i, total = 0, score = 2000;
    Bullet *b = bullets;

    for (i = 0; i < MAX_ENEMY_BULLETS; i++, b++) {
        if (b->state == BULLET_INACTIVE)
            continue;
        total += score;
        score += 10;
        if (score > max)
            score = max;
        if (b->state != BULLET_DESPAWNING)
            start_despawn(b);
    }
    return total;
}

static int in_bounds(Bullet *b)         /* GameManager::IsInBounds with the sprite's size */
{
    s32 hw = FX(b->vm.sprite ? b->vm.sprite->pw : 16) / 2, hh = FX(b->vm.sprite ? b->vm.sprite->ph : 16) / 2;

    return !(b->x + hw < 0 || b->x - hw > REGION_W || b->y + hh < 0 || b->y - hh > REGION_H);
}

/* EX_ANGLE_*: speed ramps down to 0 over each interval, then turns */
static void angle_step(Bullet *b, int flag)
{
    s32 speed;

    if (b->timer >= b->ex_interval * (b->ex_count + 1)) {
        if (++b->ex_count >= b->ex_count_max)
            b->ex_flags &= ~flag;
        if (flag == EX_ANGLE_ADD)
            b->angle = b->angle + b->ex_angle;
        else if (flag == EX_ANGLE_SET)
            b->angle = b->ex_angle;
        else
            b->angle = player_angle_to(b->x, b->y) + b->ex_angle;
        b->speed = b->ex_speed;
        speed = b->speed;
    } else
        speed = b->speed - b->speed * (b->timer - b->ex_interval * b->ex_count) / b->ex_interval;
    fx_sincosmul(&b->vx, &b->vy, b->angle, speed);
}

void bullets_update(void)
{
    int i, r;
    Bullet *b = bullets;

    bullet_count = 0;
    for (i = 0; i < MAX_ENEMY_BULLETS; i++, b++) {
        if (b->state == BULLET_INACTIVE)
            continue;
        bullet_count++;
        switch (b->state) {
        case BULLET_SPAWNING_FAST:
            b->x += b->vx / 2;
            b->y += b->vy / 2;
            if (anm_run(&b->vm))
                break;
            goto spawned;
        case BULLET_SPAWNING_NORMAL:
            b->x += b->vx * 2 / 5;
            b->y += b->vy * 2 / 5;
            if (anm_run(&b->vm))
                break;
            goto spawned;
        case BULLET_SPAWNING_SLOW:
            b->x += b->vx / 3;
            b->y += b->vy / 3;
            if (anm_run(&b->vm))
                break;
        spawned:
            b->state = BULLET_FIRED;
            b->timer = 0;
            b->vm = templates[b->type][0];
            anm_set_sprite(&b->vm, b->main_sprite);
            /* fall through */
        case BULLET_FIRED:
            if (b->ex_flags) {
                if (b->ex_flags & EX_SPEEDUP) {
                    if (b->timer <= 16)
                        fx_sincosmul(&b->vx, &b->vy, b->angle, FX(5) - FX(5) * b->timer / 16 + b->speed);
                    else
                        b->ex_flags ^= EX_SPEEDUP;
                } else if (b->ex_flags & EX_ACCELERATION) {
                    if (b->timer >= b->ex_duration)
                        b->ex_flags &= ~EX_ACCELERATION;
                    else {
                        b->vx += b->accx;
                        b->vy += b->accy;
                        b->angle = fx_atan2(b->vy, b->vx);
                    }
                } else if (b->ex_flags & EX_VELOCITY) {
                    if (b->timer >= b->ex_duration)
                        b->ex_flags &= ~EX_VELOCITY;
                    else {
                        b->angle = fx_reduce_add(b->angle, b->ex_angvel);
                        b->speed += b->ex_vel;
                        fx_sincosmul(&b->vx, &b->vy, b->angle, b->speed);
                    }
                }
                if (b->ex_flags & EX_ANGLE_ADD)
                    angle_step(b, EX_ANGLE_ADD);
                else if (b->ex_flags & EX_ANGLE_SET)
                    angle_step(b, EX_ANGLE_SET);
                else if (b->ex_flags & EX_ANGLE_PLAYER)
                    angle_step(b, EX_ANGLE_PLAYER);
                else if (b->ex_flags & EX_BOUNCE) {
                    if (!in_bounds(b)) {
                        if (b->x < 0 || b->x >= REGION_W)
                            b->angle = fx_reduce(-b->angle - FX_PI);
                        if (b->y < 0 || ((b->ex_flags & EX_BOUNCE_TBLR) && b->y >= REGION_H))
                            b->angle = -b->angle;
                        b->speed = b->ex_speed;
                        fx_sincosmul(&b->vx, &b->vy, b->angle, b->speed);
                        if (++b->ex_count >= b->ex_count_max)
                            b->ex_flags &= b->ex_flags & EX_BOUNCE_TBLR ? ~EX_BOUNCE_TBLR : ~EX_BOUNCE_TLR;
                    }
                }
            }
            b->x += b->vx;
            b->y += b->vy;
            if (!in_bounds(b)) {
                if (!(b->ex_flags & (EX_ANGLE | EX_BOUNCE)) && b->oob == 0) {
                    b->state = BULLET_INACTIVE;
                    continue;
                } else if (++b->oob >= 256) {
                    b->state = BULLET_INACTIVE;
                    continue;
                }
            } else
                b->oob = 0;
            if (!b->grazed) {
                if (player_check_graze(b->x, b->y, b->gw, b->gh)) {
                    b->grazed = 1;
                    goto grazed;
                }
            } else {
            grazed:
                r = player_check_collision(b->x, b->y, b->gw, b->gh);
                if (r)
                    start_despawn(b);
            }
            anm_run(&b->vm);
            break;
        case BULLET_DESPAWNING:
            b->x += b->vx / 2;
            b->y += b->vy / 2;
            if (!anm_run(&b->vm)) {
                b->state = BULLET_INACTIVE;
                continue;
            }
            break;
        }
        b->timer++;
    }
}

static void draw_one(Bullet *b)
{
    AnmVm *vm = &b->vm;

    vm->pos[0] = b->x + REGION_X;
    vm->pos[1] = b->y + REGION_Y;
    vm->color |= 0x00FFFFFF;
    if (vm->autorotate)
        vm->rot[2] = (s32)fx_ba(FX_HALF_PI - b->angle);
    anm_draw_2d_rotated(vm);
}

/* BulletManager_OnDraw: big bullets, then round small ones, then the other small ones, then pellets */
void bullets_draw(void)
{
    int i, pass;
    Bullet *b;

    for (pass = 0; pass < 4; pass++)
        for (i = 0, b = bullets; i < MAX_ENEMY_BULLETS; i++, b++) {
            if (b->state == BULLET_INACTIVE)
                continue;
            if (pass == 0 ? b->height > 16
                : pass == 1 ? b->height == 16 && (b->type == 1 || b->type == 3)
                : pass == 2 ? b->height == 16 && b->type != 1 && b->type != 3
                : b->height == 8)
                draw_one(b);
        }
}
