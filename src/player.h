/*
 * The player: a port of the decomp's Player.cpp (movement, focus, options, shots, the spawn and
 * invulnerability states). Positions are 16.16 PC pixels in the game region (384x448), as the PC.
 * Bombs are in bomb.c.
 */
#ifndef PLAYER_H
#define PLAYER_H

#include "types.h"
#include "anm.h"

/* AnmIdx.hpp */
#define ANM_OFFSET_PLAYER       0x400
#define SCRIPT_PLAYER_IDLE      0x400
#define SCRIPT_PLAYER_LEFT      0x401
#define SCRIPT_PLAYER_STOP_LEFT 0x402
#define SCRIPT_PLAYER_RIGHT     0x403
#define SCRIPT_PLAYER_STOP_RIGHT 0x404
#define SCRIPT_OPTION_LEFT      0x480
#define SCRIPT_OPTION_RIGHT     0x481

#define REIMU_A     0
#define REIMU_B     1
#define MARISA_A    2
#define MARISA_B    3

#define PB_DEFAULT      0
#define PB_HOMING       1
#define PB_ACCELERATE   2
#define PB_LASER        3

#define PLAYER_ALIVE        0
#define PLAYER_SPAWNING     1
#define PLAYER_DEAD         2
#define PLAYER_INVULNERABLE 3

#define OPTION_HIDDEN       0
#define OPTION_UNFOCUSED    1
#define OPTION_FOCUSING     2
#define OPTION_FOCUSED      3
#define OPTION_UNFOCUSING   4

#define MAX_PLAYER_BULLETS  80
#define MAX_PLAYER_LASERS   2
#define FOCUS_DELAY         8
#define SHOT_TIMER_MAX      30
#define POWER_PER_LEVEL     16
#define LEVEL_1             8

typedef struct {                /* ShtEntry */
    s16 fire_rate, delay;       /* for a laser: its timer value and its index */
    s32 ox, oy;                 /* spawn offset */
    s32 sx, sy;                 /* hit size */
    u32 angle;
    s32 speed;
    s32 vx, vy;                 /* cos and sin of angle, times speed */
    u16 damage;
    u8 spawn;                   /* 0 the player, 1 + n option n */
    u8 kind;                    /* PB_ */
    s16 script, sfx;
} ShtEntry;

typedef struct {
    s32 n, next_power;
    ShtEntry *entries;
} ShtLevel;

extern ShtLevel shot_ReimuA[], shot_ReimuB[], shot_MarisaA[], shot_MarisaB[];

typedef struct {
    AnmVm vm;
    s32 x, y;                   /* position */
    s32 sx, sy;                 /* hit size */
    s32 vx, vy;
    s32 speed;
    u32 angle;
    s32 lifetime;
    s16 damage;
    u8 state;                   /* 0 free, 1 fired, 2 collided */
    u8 kind;
    s8 laser, spawn;
    s32 ox;                     /* a laser's offset from its option */
} PlayerBullet;

#define BOMB_PROJECTILES    8
#define BOMB_VMS            32      /* 4 a projectile */
#define PLAYER_REGIONS      9       /* the PC has 32 damage and 16 cancel regions; its bombs use 9 */

typedef struct {                /* PlayerBombInfo */
    s32 active, timer, duration;
    s32 state[BOMB_PROJECTILES], custom[BOMB_PROJECTILES], dealt[BOMB_PROJECTILES];
    s32 x[BOMB_PROJECTILES], y[BOMB_PROJECTILES], vx[BOMB_PROJECTILES], vy[BOMB_PROJECTILES];
    AnmVm vms[BOMB_VMS];
} Bomb;

typedef struct {                /* a damage or bullet-cancel region: centre and size; w 0 when unused */
    s32 x, y, w, h, damage;
} Region;

typedef struct {
    AnmVm vm, option_vm[2];
    s32 x, y;
    s32 hit_x0, hit_y0, hit_x1, hit_y1;     /* hitbox: position -/+ 1.25 */
    s32 grab_x0, grab_y0, grab_x1, grab_y1; /* item grab box: -/+ 12 */
    s32 option_x[2], option_y[2];
    s32 speed, speed_focus, speed_diag, speed_diag_focus;
    s32 prev_vx;
    s32 state_timer, shot_timer, focus_timer;
    s32 laser_timer[MAX_PLAYER_LASERS];
    s32 respawn_timer, grace;
    s8 state, option_state, focused, shot;
    ShtLevel *levels;
    s32 homing_x, homing_y;     /* the enemy homing shots chase this frame, or homing_x < -100 */
    Bomb bomb;
    Region damage[PLAYER_REGIONS], cancel[PLAYER_REGIONS];
    s32 particle_timer;
    u8 bomb_slow;               /* Marisa B's bomb: 0.3 of the speed */
    PlayerBullet bullets[MAX_PLAYER_BULLETS];
} Player;

extern Player player;
extern int player_power;        /* GameManager.currentPower, 0..128 */
extern int player_lives, player_bombs, player_deaths, player_graze, player_out_of_lives;
extern int player_invincible;   /* the pause-menu code: hits do nothing */

int player_init(int shot);      /* REIMU_A..MARISA_B; loads player00 or player01: 0, or -1 */
void player_update(void);
void player_draw(void);

/* for enemies and their bullets; positions and sizes 16.16, angles radians 16.16 */
s32 player_angle_to(s32 x, s32 y);                      /* AngleToPlayer */
int player_check_graze(s32 x, s32 y, s32 w, s32 h);     /* CheckGraze: 1 grazed, 2 cancelled by a bomb */
/* CheckCollision: 1 hit (and dies if alive), 2 in a bomb's cancel region */
int player_check_collision(s32 x, s32 y, s32 w, s32 h);
/* CalcDamageToEnemy; *by_bomb set when a bomb's region hit it */
s32 player_damage_to_enemy(s32 x, s32 y, s32 w, s32 h, int *by_bomb);

/* bomb.c */
void bomb_update(Player *p);    /* the bomb's Calc, while it runs */
void bomb_draw(Player *p);
void player_die(Player *p);     /* Die */
/* CalcLaserHitbox: a box (cx, cy) w x h in the laser's own frame, which turns by angle about (lx, ly) */
int player_laser_hit(s32 cx, s32 cy, s32 w, s32 h, s32 lx, s32 ly, s32 angle, int can_graze);

#endif
