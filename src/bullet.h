/*
 * Enemy bullets: the decomp's BulletManager in fixed point (lasers not yet).
 *
 * The PC gives each bullet five animation states (its spawn effects, itself, its despawn effect);
 * only one ever runs at a time, and each starts fresh from its template when its turn comes, so here
 * a bullet has one, and the next template is copied in at each change: the same frames, a fifth of
 * the memory.
 */
#ifndef BULLET_H
#define BULLET_H

#include "types.h"
#include "anm.h"

#define MAX_ENEMY_BULLETS   640
#define BULLET_TYPES        10

/* BulletEffectType */
#define EX_SPEEDUP              0x1
#define EX_SPAWN_EFFECT_SHORT   0x2
#define EX_SPAWN_EFFECT         0x4
#define EX_SPAWN_EFFECT_LONG    0x8
#define EX_ACCELERATION         0x10
#define EX_VELOCITY             0x20
#define EX_ANGLE_ADD            0x40
#define EX_ANGLE_PLAYER         0x80
#define EX_ANGLE_SET            0x100
#define EX_SPAWN_SOUND          0x200
#define EX_BOUNCE_TBLR          0x400
#define EX_BOUNCE_TLR           0x800
#define EX_ANGLE    (EX_ANGLE_ADD | EX_ANGLE_PLAYER | EX_ANGLE_SET)
#define EX_BOUNCE   (EX_BOUNCE_TBLR | EX_BOUNCE_TLR)
#define EX_MOVES    (EX_SPEEDUP | EX_ACCELERATION | EX_VELOCITY | EX_ANGLE | EX_BOUNCE)  /* after spawning */

#define BULLET_INACTIVE         0
#define BULLET_FIRED            1
#define BULLET_SPAWNING_FAST    2
#define BULLET_SPAWNING_NORMAL  3
#define BULLET_SPAWNING_SLOW    4
#define BULLET_DESPAWNING       5

typedef struct {                /* EnemyShooter */
    s16 sprite, color;
    s32 x, y;
    s32 angle1, angle2, speed1, speed2;     /* radians and pixels a frame, 16.16 */
    s32 ex_f[4];                /* exFloats; for a laser: start and end offset, max length, max width */
    s32 ex_i[5];                /* exInts; for a laser: start time, duration, despawn time, hitbox start
                                   and end delay */
    s16 count1, count2;
    u16 aim, pad;
    u32 flags;
    s32 sfx;
} Shooter;

typedef struct {
    AnmVm vm;                   /* whichever of its animations is running */
    AnmCorners corners;         /* its quad, while it keeps its turn */
    s32 x, y, vx, vy;
    s32 accx, accy;             /* EX_ACCELERATION */
    s32 speed, angle;
    s32 ex_vel, ex_speed, ex_angvel, ex_angle;
    s32 timer, ex_duration, ex_interval, ex_count, ex_count_max;
    s32 gw, gh;                 /* graze (hit) size */
    s16 main_sprite, despawn_sprite;
    u16 ex_flags, oob;
    s16 color;
    u8 state, type, height, grazed;
    s8 dg;                      /* despawning: its shared animation (bullet.c's groups), or -1 for its own vm */
} Bullet;

#define MAX_ENEMY_LASERS    64
#define LASER_START_DELAY   0
#define LASER_ACTIVE        1
#define LASER_DESPAWNING    2

typedef struct {
    AnmVm vm, glow;
    s32 x, y, angle;            /* where it starts and its direction (radians) */
    s32 start, end;             /* its two ends' distances from (x, y) */
    s32 max_length, max_width, speed;
    s32 start_time, hitbox_start, duration, despawn_time, hitbox_end_delay;
    s32 timer;
    u16 flags;
    s16 color;
    u8 state, used;
} Laser;

extern Laser lasers[MAX_ENEMY_LASERS];
void lasers_draw(void);                         /* effect.c */
extern Bullet bullets[MAX_ENEMY_BULLETS];
extern int bullet_count;

int bullets_init(void);         /* loads etama3 and etama4, sets up the templates: 0, or -1 */
void bullets_spawn_pattern(Shooter *s);
/* SpawnLaserPattern, from a shooter whose ex_f are the start and end offsets, max length and width,
   and ex_i the start time, duration, despawn time, hitbox start and end delay: its index, or -1 */
int laser_spawn(Shooter *s, int aimed);
void bullets_despawn(int items);            /* DespawnBullets: with items, every one a star */
int bullets_despawn_for_score(int max, int items);  /* DespawnBulletsForScore: adds and returns the bonus */
void bullets_update(void);
void bullet_recolor(Bullet *b, int color);  /* SetSprite(baseSpriteId + color), as the bosses' moves do */
void bullets_draw(void);

#endif
