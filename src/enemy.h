/*
 * Enemies and their scripts: the decomp's EclManager (RunEcl) and EnemyManager (the timeline, the
 * enemies' update and draw), on scripts that tools/ecl.py has put into fixed point.
 */
#ifndef ENEMY_H
#define ENEMY_H

#include "types.h"
#include "anm.h"
#include "bullet.h"

#define MAX_ENEMIES     128         /* the PC has 256; the high-water mark is printed */
#define ENEMY_SLOTS     8
#define ECL_STACK       7

typedef struct {
    u8 *ip;
    s32 time;
    s32 i[4], f[4], c[4];           /* I0-I3, F0-F3 (16.16), IC0-IC3 */
    s32 cmp;
    s16 sub;
    s8 func;                        /* EX_INS_REPEAT's special move, run every frame, or -1 */
} EclContext;

typedef struct {
    AnmVm vm, vms[ENEMY_SLOTS];
    EclContext ctx, stack[ECL_STACK + 1];
    s32 depth, death_sub, interrupts[8], pending_interrupt;
    s32 pos[3], hit[3], axis[3];
    s32 angle, angvel, speed, accel;
    s32 shoot_off[3], interp_off[3], interp_start[3];
    s32 interp_time, interp_dur;
    s32 rank_speed_lo, rank_speed_hi;
    s16 rank_n1_lo, rank_n1_hi, rank_n2_lo, rank_n2_hi;
    s32 life, max_life, score, phase_timer;
    u32 color;
    Shooter shot;
    s32 shoot_interval, shoot_timer;
    s32 laser_store;
    s8 lasers[32];                  /* indices into the laser pool, or -1 */
    s32 limit[4];                   /* left, top, right, bottom */
    s32 life_cb_threshold, life_cb_sub, timer_cb_threshold, timer_cb_sub;
    s16 pose_default, pose_from_left, pose_from_right, pose_left, pose_right;
    u8 pose_current, death_mode, move_mode, interp_mode;
    u8 occupied, interactable, contact, been_in_bounds, boss, damageable, shooting_disabled, mirrored;
    u8 has_limits, rotate_anm, disable_stack, invisible, timeout_spell, hit_delay, boss_id;
    s8 item_drop;
    s8 death_particle, death_spark;
    struct Effect *orbit[12];       /* the boss's orbiting lights (MAX_ENEMY_ORBIT_EFFECTS) */
    s32 orbit_count, orbit_radius;
    s32 bat_angle, bat_timer, transform_timer;      /* Remilia's wings and bats (exins.c) */
} Enemy;

extern Enemy enemies[MAX_ENEMIES];
extern int enemy_count, enemy_high_water;

int enemies_init(int stage);        /* loads stgNenm(2) and ecldataN: 0, or -1 */
void enemies_update(void);
void enemies_draw(void);
void enemy_spell_failed(void);  /* the player died during a spell card */
void enemy_bomb_used(void);     /* a bomb: no capture, and the card's damage rule changes */

int enemy_boss_present(void);

/* 64 KB the menus borrow for their text while no stage runs (the stage's script file the rest of the time):
   the RAM holds little more than the game */
extern u32 ecl_buf[];
#define menu_buf        ecl_buf
#define MENU_BUF_SIZE   (64 * 1024)

#endif
