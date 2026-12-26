/*
 * Enemy bullets: BulletManager.cpp in fixed point. SpawnSingleBullet, SpawnBulletPattern, the
 * despawns, BulletManager_OnUpdate's bullet half and the bullet draws, in the PC's order of work.
 */
#include "sound.h"
#include "bullet.h"
#include "fx.h"
#include "player.h"
#include "item.h"
#include "gm.h"
#include "hud.h"

#define RND(v)  (((v) + 0x8000) >> 16)              /* 16.16 to the nearest whole, as anm.c */


#define REGION_X    region_x    /* the game region's place: gm.c, moved by the screen shake */
#define REGION_Y    region_y
#define REGION_W    FX(384)
#define REGION_H    FX(448)

typedef struct { s32 hx0, hy0, hx1, hy1, done; } MoveCtx;
typedef struct { u32 *p, *last, page; s32 rx, ry; } PackCtx;
Bullet *bullets_move_s(Bullet *b, Bullet *end, MoveCtx *m);        /* bulletasm.s */
int bullets_pack_s(Bullet **list, int n, PackCtx *c);

#define OFS(t, f)   ((int)(u32)&((t *)0)->f)

/* the offsets bulletasm.s is written for: 0 if they hold */
int bullets_asm_check(void)
{
    static int want[] = {
        292, 200, 204, 208, 212, 248, 268, 272, 280, 282, 286, 289, 168, 172, 176, 180, 184,
        8, 24, 28, 56, 120, 124, 148, 4, 6, 14, 20, 24, 28, 32, 36
    };
    int have[32], i;

    have[0] = sizeof(Bullet);
    have[1] = OFS(Bullet, x);
    have[2] = OFS(Bullet, y);
    have[3] = OFS(Bullet, vx);
    have[4] = OFS(Bullet, vy);
    have[5] = OFS(Bullet, timer);
    have[6] = OFS(Bullet, gw);
    have[7] = OFS(Bullet, gh);
    have[8] = OFS(Bullet, ex_flags);
    have[9] = OFS(Bullet, oob);
    have[10] = OFS(Bullet, state);
    have[11] = OFS(Bullet, grazed);
    have[12] = OFS(Bullet, corners.rot);
    have[13] = OFS(Bullet, corners.sx);
    have[14] = OFS(Bullet, corners.sy);
    have[15] = OFS(Bullet, corners.spr);
    have[16] = OFS(Bullet, corners.d[0]);
    have[17] = OFS(AnmVm, rot[2]);
    have[18] = OFS(AnmVm, sx);
    have[19] = OFS(AnmVm, sy);
    have[20] = OFS(AnmVm, color);
    have[21] = OFS(AnmVm, ip);
    have[22] = OFS(AnmVm, sprite);
    have[23] = OFS(AnmVm, flags);
    have[24] = OFS(AnmSprite, pw);
    have[25] = OFS(AnmSprite, ph);
    have[26] = OFS(AnmSprite, tpage);
    have[27] = OFS(AnmSprite, tex_rect);
    have[28] = OFS(AnmSprite, size_rect);
    have[29] = OFS(AnmSprite, tex_q1);
    have[30] = OFS(AnmSprite, tex_q2);
    have[31] = OFS(AnmSprite, tex_q3);
    for (i = 0; i < 32; i++)
        if (have[i] != want[i]) {
            printf("bulletasm.s: offset %d is %d, written for %d\n", i, have[i], want[i]);
            return -1;
        }
    if (OFS(Bullet, vm) != 0 || EX_MOVES != 0xDF1 ||
        REGION_W != FX(384) || REGION_H != FX(448)) {
        printf("bulletasm.s: written for another layout\n");
        return -1;
    }
    return 0;
}
static int use_asm;

/* a bullet that faces its way: its turn, from its heading (kept here so bulletasm.s can read it) */
static void face(Bullet *b)
{
    if (b->vm.autorotate)
        b->vm.rot[2] = (s32)fx_ba(FX_HALF_PI - b->angle);
}


#define SCRIPT_RING_BALL    0x201
#define SCRIPT_BALL         0x203
#define SCRIPT_FIREBALL     0x207

#define SCRIPT_LINE_LASER   0x209
#define SPRITE_SPAWN_BIG    (0x200 + 140)   /* ANM_SPRITE_BULLET_SPAWN_BIG_BALL */
#define LASER_GRAZE_RATE    12

Bullet bullets[MAX_ENEMY_BULLETS];
Laser lasers[MAX_ENEMY_LASERS];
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

    use_asm = !bullets_asm_check();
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
    for (i = 0; i < MAX_ENEMY_LASERS; i++)
        lasers[i].used = 0;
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
        b->vm = templates[type][i];     /* a copy, not anm_set_script: this runs deep in an enemy's script, and
                                           restarting adds three frames to a stack with little to spare */
        anm_set_sprite(&b->vm, b->vm.sprite_id + effect_color(b, s->color));
        b->state = (u8)(BULLET_FIRED + i);
    } else {
        b->vm = templates[type][0];
        anm_set_sprite(&b->vm, b->main_sprite);
    }
    face(b);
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
                goto out;
out:
    if (s->flags & EX_SPAWN_SOUND)
        sound_play(s->sfx);
}

/* A clear starts every bullet's despawn effect together, and bullets of a type run the same script from
   the same point in step: they share one animation, run once a frame, rather than each copying and running
   its own (a 172-byte copy each, uncached). A group is for one type, begun in one update phase (dtick), and
   joins nothing once it has run. Its bullets keep their own sprite (despawn_sprite). */
#define DGROUPS     24
typedef struct {
    AnmVm vm;
    u32 born, ran;              /* dtick when begun, and when last run */
    s8 alive, type;
} DGroup;
static DGroup dgroups[DGROUPS];
static AnmCorners dcorners[DGROUPS];
static u32 dtick = 1;
static int dlast = -1;

static void start_despawn(Bullet *b)
{
    DGroup *g;
    int k = dlast;

    b->state = BULLET_DESPAWNING;
    if (k < 0 || dgroups[k].type != b->type || dgroups[k].born != dtick || dgroups[k].ran == dtick)
        for (k = 0, g = dgroups; k < DGROUPS; k++, g++) {
            if (g->alive && g->type == b->type && g->born == dtick && g->ran != dtick)
                break;
            /* free: ended before this update (its bullets all saw that), or left unrun for two updates
               (every despawning bullet runs its group each update, so it has none: a reset dropped them) */
            if (g->ran != dtick && (!g->alive || g->ran + 1 < dtick && g->born + 1 < dtick)) {
                g->vm = templates[b->type][4];
                g->born = dtick;
                g->ran = 0;
                g->alive = 1;
                g->type = (s8)b->type;
                dcorners[k].spr = 0;
                break;
            }
        }
    if (k < DGROUPS) {
        dlast = k;
        b->dg = (s8)k;
        return;
    }
    b->dg = -1;                                         /* none free: its own, as before */
    b->vm = templates[b->type][4];
    anm_set_sprite(&b->vm, b->despawn_sprite);
}

/* a despawning bullet's step: 0 when its animation has ended */
static int despawn_run(Bullet *b)
{
    DGroup *g;

    if (b->dg < 0)
        return anm_run(&b->vm);
    g = &dgroups[b->dg];
    if (g->ran != dtick) {
        g->ran = dtick;
        g->alive = (s8)(anm_run(&g->vm) != 0);
    }
    return g->alive;
}

/* the vm to draw a despawning bullet with: its group's, with its own sprite */
static AnmVm *despawn_vm(Bullet *b)
{
    static AnmVm tmp;

    if (b->dg < 0)
        return &b->vm;
    tmp = dgroups[b->dg].vm;
    anm_set_sprite(&tmp, b->despawn_sprite);
    return &tmp;
}

/* a cancelled laser's star items: one every 32 pixels along it */
static void laser_stars(Laser *l)
{
    s32 off = l->start, cx, cy;

    fx_sincosmul(&cx, &cy, l->angle, FX(1));
    while (l->end > off) {
        item_spawn(fxmul(cx, off) + l->x, fxmul(cy, off) + l->y, ITEM_STAR, ITEM_MAGNETED);
        off += FX(32);
    }
}

void bullets_despawn(int items)
{
    int i;
    Bullet *b = bullets;
    Laser *l = lasers;

    for (i = 0; i < MAX_ENEMY_BULLETS; i++, b++) {
        if (b->state == BULLET_INACTIVE || b->state == BULLET_DESPAWNING)
            continue;
        if (items) {
            item_spawn(b->x, b->y, ITEM_STAR, ITEM_MAGNETED);
            b->state = BULLET_INACTIVE;
        } else
            start_despawn(b);
    }
    for (i = 0; i < MAX_ENEMY_LASERS; i++, l++) {
        if (!l->used)
            continue;
        if (l->state < LASER_DESPAWNING) {
            l->state = LASER_DESPAWNING;
            l->timer = 0;
            if (items)
                laser_stars(l);
        }
        l->hitbox_end_delay = 0;
    }
}

int bullets_despawn_for_score(int max, int items)
{
    int i, total = 0, score = 2000;
    Bullet *b = bullets;
    Laser *l = lasers;

    for (i = 0; i < MAX_ENEMY_BULLETS; i++, b++) {
        if (b->state == BULLET_INACTIVE)
            continue;
        if (items)
            item_spawn(b->x, b->y, ITEM_STAR, ITEM_MAGNETED);
        total += score;
        hud_popup(b->x, b->y, score, score >= max ? COLOR_POPUP_YELLOW : COLOR_POPUP_WHITE);
        score += 10;
        if (score > max)
            score = max;
        if (b->state != BULLET_DESPAWNING)
            start_despawn(b);
    }
    for (i = 0; i < MAX_ENEMY_LASERS; i++, l++) {
        if (!l->used)
            continue;
        if (l->state < LASER_DESPAWNING) {
            l->state = LASER_DESPAWNING;
            l->timer = 0;
            if (items) {
                item_spawn(l->x, l->y, ITEM_STAR, ITEM_MAGNETED);
                laser_stars(l);
            }
        }
        l->hitbox_end_delay = 0;
    }
    add_score(total);
    if (total)
        hud_bonus(total);
    return total;
}

int laser_spawn(Shooter *s, int aimed)
{
    int i;
    Laser *l = lasers;

    for (i = 0; i < MAX_ENEMY_LASERS; i++, l++) {
        if (l->used)
            continue;
        anm_set_script(&l->vm, s->sprite + SCRIPT_LINE_LASER);
        anm_set_sprite(&l->vm, l->vm.sprite_id + s->color);
        anm_execute(&l->glow, 0);       /* SetNewSprite: no script, just the sprite */
        anm_set_sprite(&l->glow, effect16[s->color & 15] + SPRITE_SPAWN_BIG);
        l->glow.flags |= VM_ADDITIVE | VM_VISIBLE;
        l->x = s->x;
        l->y = s->y;
        l->color = s->color;
        l->used = 1;
        l->angle = s->angle1;
        if (aimed)
            l->angle += player_angle_to(s->x, s->y);
        l->flags = (u16)s->flags;
        l->timer = 0;
        l->start = s->ex_f[0];
        l->end = s->ex_f[1];
        l->max_length = s->ex_f[2];
        l->max_width = s->ex_f[3];
        l->speed = s->speed1;
        l->start_time = s->ex_i[0];
        l->duration = s->ex_i[1];
        l->despawn_time = s->ex_i[2];
        l->hitbox_start = s->ex_i[3];
        l->hitbox_end_delay = s->ex_i[4];
        l->state = l->start_time == 0 ? LASER_ACTIVE : LASER_START_DELAY;
        return i;
    }
    return -1;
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

/* the lasers' half of BulletManager_OnUpdate */
static void lasers_update(void)
{
    Laser *l = lasers;
    int i, graze;
    s32 cx, cy, w, h, size, len;

    for (i = 0; i < MAX_ENEMY_LASERS; i++, l++) {
        if (!l->used)
            continue;
        l->end += l->speed;
        if (l->end - l->start > l->max_length)
            l->start = l->end - l->max_length;
        if (l->start < 0)
            l->start = 0;
        len = l->end - l->start;
        h = l->max_width / 2;           /* the hit box, in the laser's own frame */
        w = len;
        cx = l->x + l->start + len / 2;
        cy = l->y;
        if (l->vm.sprite) {
            l->vm.sx = fxdiv(l->max_width, FX(l->vm.sprite->pw));
            l->vm.sy = fxdiv(len, FX(l->vm.sprite->ph));
        }
        l->vm.rot[2] = (s32)fx_ba(FX_HALF_PI - l->angle);
        graze = l->timer % LASER_GRAZE_RATE == 0;
        switch (l->state) {
        case LASER_START_DELAY:
            if (l->flags & 1) {
                size = l->start_time ? 255 * l->timer / l->start_time : 255;
                l->vm.color = (u32)(size > 255 ? 255 : size) << 24;   /* the PC's black, as its bug */
            } else {
                size = l->start_time - (l->start_time < 30 ? l->start_time : 30) < l->timer
                       ? l->max_width * l->timer / l->start_time : 78643;  /* 1.2 */
                l->vm.sx = size / 16;
                w = size / 2;           /* the PC's slip: the length shrinks, not the width */
            }
            if (l->timer >= l->hitbox_start)
                player_laser_hit(cx, cy, w, h, l->x, l->y, l->angle, graze);
            if (l->timer < l->start_time)
                break;
            l->timer = 0;
            l->state++;
            /* fall through */
        case LASER_ACTIVE:
            player_laser_hit(cx, cy, w, h, l->x, l->y, l->angle, graze);
            if (l->timer < l->duration)
                break;
            l->timer = 0;
            l->state++;
            if (l->despawn_time == 0) {
                l->used = 0;
                continue;
            }
            /* fall through */
        case LASER_DESPAWNING:
            if (l->flags & 1) {
                size = l->start_time ? 255 * l->timer / l->start_time : 255;
                l->vm.color = (u32)(size > 255 ? 255 : size) << 24;
            } else if (l->despawn_time > 0) {
                size = l->max_width - l->max_width * l->timer / l->despawn_time;
                l->vm.sx = size / 16;
                w = size / 2;
            }
            if (l->timer < l->hitbox_end_delay)
                player_laser_hit(cx, cy, w, h, l->x, l->y, l->angle, graze);
            if (l->timer < l->despawn_time)
                break;
            l->used = 0;
            continue;
        }
        if (l->start >= FX(640))
            l->used = 0;
        l->timer++;
        anm_run(&l->vm);
    }
}

/* the quick test the fast way makes: within the player's graze box (or hitbox, once grazed)? */
static int near_player(Bullet *b)
{
    Player *p = &player;
    s32 w = b->grazed ? b->gw >> 1 : (b->gw + FX(40)) >> 1, h = b->grazed ? b->gh >> 1 : (b->gh + FX(40)) >> 1;

    return !(p->hit_x0 > b->x + w || p->hit_y0 > b->y + h || p->hit_x1 < b->x - w || p->hit_y1 < b->y - h);
}

#include "anmquick.h"     /* its own copy, beside the bullet update */

/* a fired bullet the long way: its extra behaviours, or a bomb about. 1: gone */
static int fired(Bullet *b)
{
    int r;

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
            return 1;
        } else if (++b->oob >= 256) {
            b->state = BULLET_INACTIVE;
            return 1;
        }
    } else
        b->oob = 0;
    if (!player.bomb.active && !near_player(b))
        ;                               /* no cancel regions, and clear of the graze box: nothing */
    else if (!b->grazed) {
        r = player_check_graze(b->x, b->y, b->gw, b->gh);
        if (r == 1) {
            b->grazed = 1;
            goto grazed;
        } else if (r == 2) {            /* a bomb's cancel region: a star for it */
            start_despawn(b);
            item_spawn(b->x, b->y, ITEM_STAR, ITEM_MAGNETED);
        }
    } else {
    grazed:
        r = player_check_collision(b->x, b->y, b->gw, b->gh);
        if (r)
            start_despawn(b);
        if (r == 2)
            item_spawn(b->x, b->y, ITEM_STAR, ITEM_MAGNETED);
    }
    anm_run(&b->vm);
    face(b);
    return 0;
}

int bullet_stats[6];        /* this frame's C path: spawning, ex moves, despawning; drawn by C, plain, flares */

void bullets_update(void)
{
    int slow = player.bomb.active;
    Bullet *b, *end = bullets + MAX_ENEMY_BULLETS;
    s32 x, y, hw, hh, hx0 = player.hit_x0, hy0 = player.hit_y0, hx1 = player.hit_x1, hy1 = player.hit_y1;
    AnmSprite *spr;
    static MoveCtx mc;

    bullet_count = 0;
    dtick++;
    dlast = -1;
    bullet_stats[0] = bullet_stats[1] = bullet_stats[2] = 0;
    mc.hx0 = hx0;
    mc.hy0 = hy0;
    mc.hx1 = hx1;
    mc.hy1 = hy1;
    mc.done = 0;
    for (b = bullets; b < end; b++) {
        if (use_asm && !slow) {                     /* the common ones by hand, up to the next other */
            b = bullets_move_s(b, end, &mc);
            if (b >= end)
                break;
        }
        if (b->state == BULLET_INACTIVE)
            continue;
        bullet_count++;
        bullet_stats[b->state == BULLET_FIRED ? 1 : b->state == BULLET_DESPAWNING ? 2 : 0]++;
        switch (b->state) {
        case BULLET_SPAWNING_FAST:
            b->x += b->vx / 2;
            b->y += b->vy / 2;
            if (anm_run_quick(&b->vm) || anm_run(&b->vm))
                break;
            goto spawned;
        case BULLET_SPAWNING_NORMAL:
            b->x += b->vx * 2 / 5;
            b->y += b->vy * 2 / 5;
            if (anm_run_quick(&b->vm) || anm_run(&b->vm))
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
            anm_set_script(&b->vm, scripts[b->type][0]);    /* as the template, cheaper than copying it */
            anm_set_sprite(&b->vm, b->main_sprite);
            face(b);
            /* fall through */
        case BULLET_FIRED:
            if (b->ex_flags & EX_MOVES || slow) {
                if (fired(b))
                    continue;
                break;
            }
            /* the common case, inline: moving, the play area, and the player's boxes as a quick test
               before the calls that do the rest */
            x = b->x + b->vx;
            y = b->y + b->vy;
            b->x = x;
            b->y = y;
            spr = b->vm.sprite;
            hw = spr ? (s32)spr->pw << 15 : FX(8);
            hh = spr ? (s32)spr->ph << 15 : FX(8);
            if (x + hw < 0 || x - hw > REGION_W || y + hh < 0 || y - hh > REGION_H) {
                if (b->oob == 0 || ++b->oob >= 256) {
                    b->state = BULLET_INACTIVE;
                    continue;
                }
            } else
                b->oob = 0;
            if (!b->grazed) {
                hw = (b->gw + FX(40)) >> 1;
                hh = (b->gh + FX(40)) >> 1;
                if (!(hx0 > x + hw || hy0 > y + hh || hx1 < x - hw || hy1 < y - hh) &&
                    player_check_graze(x, y, b->gw, b->gh) == 1) {
                    b->grazed = 1;
                    if (player_check_collision(x, y, b->gw, b->gh))
                        start_despawn(b);
                }
            } else {
                hw = b->gw >> 1;
                hh = b->gh >> 1;
                if (!(hx0 > x + hw || hy0 > y + hh || hx1 < x - hw || hy1 < y - hh) &&
                    player_check_collision(x, y, b->gw, b->gh))
                    start_despawn(b);
            }
            if (b->vm.ip)
                anm_run(&b->vm);
            break;
        case BULLET_DESPAWNING:
            b->x += b->vx / 2;
            b->y += b->vy / 2;
            if (!despawn_run(b)) {
                b->state = BULLET_INACTIVE;
                continue;
            }
            break;
        }
        b->timer++;
    }
    bullet_count += mc.done;
    lasers_update();
}


static void draw_one(Bullet *b)
{
    AnmVm *vm = b->state == BULLET_DESPAWNING ? despawn_vm(b) : &b->vm;


    vm->pos[0] = b->x + REGION_X;
    vm->pos[1] = b->y + REGION_Y;
    vm->color |= 0x00FFFFFF;
    if (b->state >= BULLET_SPAWNING_FAST && b->state <= BULLET_SPAWNING_SLOW || b->state == BULLET_DESPAWNING)
        vm->flags |= VM_FAST_ALPHA;             /* flares and fade-outs: one primitive each, not a dithered pair */
    if (vm->autorotate)
        vm->rot[2] = (s32)fx_ba(FX_HALF_PI - b->angle);
    anm_draw_cached(vm, &b->corners);
}

static Bullet *layers[4][MAX_ENEMY_BULLETS];
static int layer_n[4];

/* Spawn flares: a ring's bullets spawn together, so their flares lie on top of one another. N
   identical flares at alpha a cover 1 - (1 - a)^N, as one flare at that alpha does: each stack is
   drawn once (exact where they coincide; flares within 2 PSX pixels count as one place). Found by a
   hash of the place: a full table, or a clash, draws a flare on its own. */
#define FLARE_SLOTS     64
static struct {
    Bullet *b;
    s32 key, sx;
    s16 sprite, n;
} flares[FLARE_SLOTS];
static u8 flare_used[FLARE_SLOTS];
static int nflare;

static int add_flare(Bullet *b)
{
    s32 key = (b->x >> 18) << 10 ^ (b->y >> 18);    /* 4 PC pixels */
    int h = (int)((key ^ key >> 6) & (FLARE_SLOTS - 1));

    if (flare_used[h]) {
        if (flares[h].key == key && flares[h].sprite == b->vm.sprite_id && flares[h].sx == b->vm.sx &&
            (flares[h].b->vm.color >> 24) == (b->vm.color >> 24)) {
            flares[h].n++;
            return 1;
        }
        return 0;                                   /* a clash: drawn on its own */
    }
    flare_used[h] = 1;
    flares[h].b = b;
    flares[h].key = key;
    flares[h].sx = b->vm.sx;
    flares[h].sprite = b->vm.sprite_id;
    flares[h].n = 1;
    nflare++;
    return 1;
}

/* The common bullet, fired, opaque and white, written straight into the list: a batch of nodes made
   with prim_open, closed (prim_close) before anything else draws. */
static u32 *bp, *bfirst, *blast;

static void batch_open(int n)
{
    bfirst = bp = prim_open(n * 12 + 4);            /* a page node and a quad each, at most */
    blast = 0;
}

static void batch_close(void)
{
    if (bp)
        prim_close(bfirst, blast, bp);
    bp = 0;
}

/* a node of n words at bp, its tag linked to the word after it (prim_close ends the last) */
#define NODE(n)     (blast = bp, *bp = (u32)(n) << 24 | ((u32)(bp + (n) + 1) & 0x00FFFFFF), bp += (n) + 1, blast + 1)

static int draw_plain(Bullet *b)
{
    AnmVm *vm = &b->vm;
    AnmSprite *s = vm->sprite;
    AnmCorners *c;
    u32 *p, page;
    s32 x, y, rot;

    if (!s || vm->color < 0xFF000000 || (vm->flags & (VM_VISIBLE | VM_VISIBLE_OVR | VM_ADDITIVE |
        VM_COLOR_ADD | VM_ANCHOR_LEFT | VM_ANCHOR_TOP)) != (VM_VISIBLE | VM_VISIBLE_OVR))
        return 0;
    vm->flags &= ~VM_FAST_ALPHA;
    vm->color = 0xFFFFFFFF;
    x = b->x + REGION_X;
    y = b->y + REGION_Y;
    vm->pos[0] = x;
    vm->pos[1] = y;
    rot = vm->autorotate ? (s32)fx_ba(FX_HALF_PI - b->angle) : vm->rot[2];
    vm->rot[2] = rot;
    page = s->tpage;
    if (!rot && vm->sx == FX(1) && vm->sy == FX(1)) {
        if (page != anm_page) {
            p = NODE(1);
            p[0] = 0xE1000000 | page | 1 << 10;     /* as anm.c's set_page */
            anm_page = page;
        }
        p = NODE(4);
        p[0] = 0x66808080;                          /* textured rectangle, semi-transparent, modulated */
        p[1] = (u32)(RND(y - ((s32)s->ph << 15)) >> 1) << 16 | ((u32)(RND(x - ((s32)s->pw << 15)) >> 1) & 0xFFFF);
        p[2] = s->tex_rect;
        p[3] = s->size_rect;
        return 1;
    }
    c = &b->corners;
    if (c->rot != rot || c->spr != s || c->sx != vm->sx || c->sy != vm->sy)
        anm_corners(vm, c);
    x = RND(x) * 8 + 8;
    y = RND(y) * 8 + 8;
    p = NODE(9);
    p[0] = 0x2E808080;                              /* textured quad, semi-transparent, modulated */
    p[1] = (u32)((y + c->d[1]) >> 4) << 16 | ((u32)((x + c->d[0]) >> 4) & 0xFFFF);
    p[2] = s->tex_rect;
    p[3] = (u32)((y + c->d[3]) >> 4) << 16 | ((u32)((x + c->d[2]) >> 4) & 0xFFFF);
    p[4] = s->tex_q1;                               /* carries the texture page: normal blend */
    p[5] = (u32)((y + c->d[5]) >> 4) << 16 | ((u32)((x + c->d[4]) >> 4) & 0xFFFF);
    p[6] = s->tex_q2;
    p[7] = (u32)((y + c->d[7]) >> 4) << 16 | ((u32)((x + c->d[6]) >> 4) & 0xFFFF);
    p[8] = s->tex_q3;
    anm_page = page;
    return 1;
}

/* a despawning bullet, into the open batch: its fading, growing quad, additive with its colour scaled by
   alpha (as anm_draw_cached's VM_FAST_ALPHA), from its type's shared corners. 0 if it is not that kind */
/* A fading bullet as anm_draw_cached draws one with VM_FAST_ALPHA: an additive quad, its colour alpha / 2,
   from corners c of sprite s turned as the bullet; straight into the open batch. 0: not this case. */
static int draw_addq(Bullet *b, AnmVm *vm, AnmSprite *s, AnmCorners *c)
{
    u32 *p, a = vm->color >> 24, t1;
    s32 x, y, rot;

    if (!s || a == 255 || (vm->color & 0xFFFFFF) != 0xFFFFFF || (vm->flags & (VM_VISIBLE | VM_VISIBLE_OVR |
        VM_ADDITIVE | VM_COLOR_ADD | VM_ANCHOR_LEFT | VM_ANCHOR_TOP)) != (VM_VISIBLE | VM_VISIBLE_OVR))
        return 0;
    if (!a)
        return 1;
    rot = vm->autorotate ? (s32)fx_ba(FX_HALF_PI - b->angle) : vm->rot[2];
    if (c->spr != s && c->spr && c->spr->pw == s->pw && c->spr->ph == s->ph)
        c->spr = s;
    if (c->rot != rot || c->spr != s || c->sx != vm->sx || c->sy != vm->sy) {
        AnmSprite *ks = vm->sprite;             /* the shared vm lent this bullet's sprite and turn */
        s32 kr = vm->rot[2];

        vm->sprite = s;
        vm->rot[2] = rot;
        anm_corners(vm, c);
        vm->sprite = ks;
        vm->rot[2] = kr;
    }
    a = (a * 257) >> 9;                             /* x / 255 * 128 */
    t1 = s->tex_q1 | 1 << 21;                       /* blend mode 1: B + F */
    x = RND(b->x + REGION_X) * 8 + 8;
    y = RND(b->y + REGION_Y) * 8 + 8;
    p = NODE(9);
    p[0] = 0x2E000000 | a << 16 | a << 8 | a;       /* textured quad, semi-transparent, modulated */
    p[1] = (u32)((y + c->d[1]) >> 4) << 16 | ((u32)((x + c->d[0]) >> 4) & 0xFFFF);
    p[2] = s->tex_rect + (64 << 16);                /* the additive CLUT */
    p[3] = (u32)((y + c->d[3]) >> 4) << 16 | ((u32)((x + c->d[2]) >> 4) & 0xFFFF);
    p[4] = t1;
    p[5] = (u32)((y + c->d[5]) >> 4) << 16 | ((u32)((x + c->d[4]) >> 4) & 0xFFFF);
    p[6] = s->tex_q2;
    p[7] = (u32)((y + c->d[7]) >> 4) << 16 | ((u32)((x + c->d[6]) >> 4) & 0xFFFF);
    p[8] = s->tex_q3;
    anm_page = t1 >> 16;
    return 1;
}

static int draw_despawn(Bullet *b)
{
    if (b->dg >= 0)
        return draw_addq(b, &dgroups[b->dg].vm, anm_sprites[b->despawn_sprite], &dcorners[b->dg]);
    return draw_addq(b, &b->vm, b->vm.sprite, &b->corners);
}

/* a spawn flare on its own (draw_one's colour and flag, then draw_addq) */
static int draw_spawn(Bullet *b)
{
    b->vm.color |= 0x00FFFFFF;
    b->vm.flags |= VM_FAST_ALPHA;
    return draw_addq(b, &b->vm, b->vm.sprite, &b->corners);
}

static void draw_flares(void)
{
    int i, k;
    u32 a, rest, color;
    Bullet *b;

    for (i = 0; nflare && i < FLARE_SLOTS; i++) {
        if (!flare_used[i])
            continue;
        flare_used[i] = 0;
        nflare--;
        b = flares[i].b;
        color = b->vm.color;
        if (flares[i].n > 1) {
            a = color >> 24;
            rest = 255 - a;                         /* what shows through one flare, of 255 */
            for (k = 1; k < flares[i].n && rest; k++)
                rest = rest * (255 - a) / 255;
            b->vm.color = (255 - rest) << 24 | (color & 0xFFFFFF);
        }
        if (!bp || !draw_spawn(b)) {
            batch_close();
            draw_one(b);
            batch_open(nflare + 1);
        }
        b->vm.color = color | 0x00FFFFFF;           /* as draw_one leaves it */
    }
}

/* BulletManager_OnDraw: big bullets, then round small ones, then the other small ones, then pellets */
void bullets_draw(void)
{
    int i, npk, pass;
    static PackCtx pc;
    Bullet *b;

    lasers_draw();                              /* effect.c, beside the quad writer it calls */

    /* the four layers in one walk of the pool, then each layer in pool order */
    bullet_stats[3] = bullet_stats[4] = bullet_stats[5] = 0;
    for (pass = 0; pass < 4; pass++)
        layer_n[pass] = 0;
    for (i = 0, b = bullets; i < MAX_ENEMY_BULLETS; i++, b++) {
        if (b->state == BULLET_INACTIVE)
            continue;
        pass = b->height > 16 ? 0 : b->height == 16 ? (b->type == 1 || b->type == 3 ? 1 : 2) : b->height == 8 ? 3 : -1;
        if (pass >= 0)
            layers[pass][layer_n[pass]++] = b;
    }
    for (pass = 0; pass < 4; pass++) {
        nflare = 0;
        batch_open(layer_n[pass]);
        for (i = 0; i < layer_n[pass]; i++) {
            if (use_asm && bp) {                    /* the plain ones by hand, up to the next other */
                pc.p = bp;
                pc.last = blast;
                pc.page = anm_page;
                pc.rx = REGION_X + 0x8000;
                pc.ry = REGION_Y + 0x8000;
                npk = bullets_pack_s(&layers[pass][i], layer_n[pass] - i, &pc);
                bp = pc.p;
                blast = pc.last;
                anm_page = pc.page;
                i += npk;
                if (i >= layer_n[pass])
                    break;
            }
            b = layers[pass][i];
            if (b->state == BULLET_FIRED && bp && draw_plain(b)) {
                bullet_stats[4]++;
                continue;
            }
            if (b->state == BULLET_DESPAWNING && bp && draw_despawn(b)) {
                bullet_stats[4]++;
                continue;
            }
            if (b->state >= BULLET_SPAWNING_FAST && b->state <= BULLET_SPAWNING_SLOW) {
                if (add_flare(b)) {                 /* stacked, drawn once at the layer's end */
                    bullet_stats[5]++;
                    continue;
                }
                if (bp && draw_spawn(b)) {
                    bullet_stats[4]++;
                    continue;
                }
            }
            batch_close();
            bullet_stats[3]++;
            draw_one(b);
            batch_open(layer_n[pass] - i);
        }
        draw_flares();                              /* into the same batch, as far as it goes */
        batch_close();
    }
}

/* a bullet's colour changed by a boss's special move: its sprite now, or when its spawn effect ends */
void bullet_recolor(Bullet *b, int color)
{
    b->color = (s16)color;
    b->main_sprite = (s16)(templates[b->type][0].sprite_id + color);
    if (b->state == BULLET_FIRED)
        anm_set_sprite(&b->vm, b->main_sprite);
}
