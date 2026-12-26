/*
 * Enemies and their scripts: EclManager::RunEcl and EnemyManager (the timeline, update, draw), on the
 * fixed-point scripts tools/ecl.py writes. In the scripts, a float word is 16.16 or VAR | n for
 * variable n; an integer word is a number or the PC's id (-10000 - n) of variable n.
 */
#include "fs.h"
#include "sound.h"
#include "enemy.h"
#include "msg.h"
#include "note.h"
#include "game.h"
#include "fx.h"
#include "player.h"
#include "rng.h"
#include "host.h"
#include "eclops.h"
#include "gm.h"
#include "item.h"
#include "hud.h"
#include "banner.h"
#include "stage.h"
#include "effect.h"
#include "save.h"
#include "exins.h"

#define REGION_X    region_x    /* the game region's place: gm.c, moved by the screen shake */
#define REGION_Y    region_y
#define REGION_W    FX(384)
#define REGION_H    FX(448)
#define OFFSET_ENEMY 0x100
#define VAR         0x80000000UL
#define NO_SCRIPT   (-1)
#define ECL_MAX     (64 * 1024)

u32 ecl_buf[ECL_MAX / 4];          /* also the menus' text (menu_buf): they never run with a stage */
static u8 *ecl = (u8 *)ecl_buf;  /* the stage's script file */
static u8 **subs;
static int sub_count;
static u8 *timeline, *tl_ip;
static s32 tl_time;
static int cur_stage;
static Enemy *bosses[8];
static int boss_present, spell_ticks, spell_capturing, spell_bomb_tick, random_spawn_index, random_table_index;
static int spell_id, spell_seconds, last_seconds;
static s32 spell_capture_score;

/* g_OrbitEffectsColorWithTextureBlending: the orbiting lights' colours, by the script's number */
static u32 orbit_colors[28] = {
    0xff000000, 0xff303030, 0xff606060, 0xff500000, 0xff900000, 0xffff2020, 0xff400040,
    0xff800080, 0xffff30ff, 0xff000050, 0xff000090, 0xff2020ff, 0xff203060, 0xff304090,
    0xff3080ff, 0xff005000, 0xff009000, 0xff20ff20, 0xff206000, 0xff409010, 0xff80ff20,
    0xff505000, 0xff909000, 0xffffff20, 0xff603000, 0xff904010, 0xfff08020, 0xffffffff,
};

static void reset_orbits(Enemy *e)     /* ResetOrbitEffects: they fade out */
{
    int i;

    for (i = 0; i < e->orbit_count; i++)
        if (e->orbit[i])
            effect_fade(e->orbit[i]);
    e->orbit_count = 0;
}

/* g_SpellcardScore (1.00 on): a card's capture score, by its number */
static s32 spell_score(int id)
{
    return id < 7 ? 200000 : id < 14 ? 250000 : id < 32 ? 300000 : id < 40 ? 400000 : id < 46 ? 500000 :
           id < 51 ? 600000 : 700000;
}

/* g_RandomItems: what every third enemy without an item of its own drops */
static u8 random_items[32] = {
    ITEM_POWER_SMALL, ITEM_POWER_SMALL, ITEM_POINT, ITEM_POWER_SMALL, ITEM_POINT, ITEM_POWER_SMALL,
    ITEM_POWER_SMALL, ITEM_POINT, ITEM_POINT, ITEM_POINT, ITEM_POWER_SMALL, ITEM_POWER_SMALL,
    ITEM_POWER_SMALL, ITEM_POINT, ITEM_POINT, ITEM_POWER_SMALL, ITEM_POINT, ITEM_POWER_SMALL, ITEM_POINT,
    ITEM_POWER_SMALL, ITEM_POINT, ITEM_POWER_SMALL, ITEM_POINT, ITEM_POWER_SMALL, ITEM_POINT,
    ITEM_POWER_SMALL, ITEM_POWER_SMALL, ITEM_POINT, ITEM_POINT, ITEM_POINT, ITEM_POWER_SMALL, ITEM_POWER_BIG,
};
static Enemy template;
static int warned[160];

Enemy enemies[MAX_ENEMIES];
int enemy_count, enemy_high_water;

#define I32(p, n)   (((s32 *)(p))[n])
#define S16(p, n)   (((s16 *)(p))[n])
#define ARGS(ip)    ((ip) + 12)

static void set_sub(EclContext *c, int sub)
{
    if (sub < 0 || sub >= sub_count)
        sub = 0;
    c->ip = subs[sub];
    c->time = 0;
    c->sub = (s16)sub;
}

static void reset_rank(Enemy *e)
{
    e->rank_speed_lo = -FX(1) / 2;
    e->rank_speed_hi = FX(1) / 2;
    e->rank_n1_lo = e->rank_n1_hi = e->rank_n2_lo = e->rank_n2_hi = 0;
}

static int rank_lerp_i(int lo, int hi)
{
    return rank * (hi - lo) / 32 + lo;
}

static s32 rank_lerp_f(s32 lo, s32 hi)
{
    return rank * (hi - lo) / 32 + lo;
}

/* ---- variables: EclGetVar's table, by number (-10000 - id) ---- */

#define T_NONE  0
#define T_INT   1
#define T_FLOAT 2
#define T_RO_I  3               /* read-only integer */
#define T_RO_F  4               /* read-only float */

static u8 var_type[26] = {
    T_NONE, T_INT, T_INT, T_INT, T_INT, T_FLOAT, T_FLOAT, T_FLOAT, T_FLOAT, T_INT, T_INT, T_INT, T_INT,
    T_RO_I, T_RO_I, T_FLOAT, T_FLOAT, T_FLOAT, T_RO_F, T_RO_F, T_RO_F, T_RO_F, T_INT, T_RO_F, T_INT, T_INT
};

static s32 ro_value;

static s32 *var_ptr(Enemy *e, int n)
{
    switch (n) {
    case 1: case 2: case 3: case 4: return &e->ctx.i[n - 1];
    case 5: case 6: case 7: case 8: return &e->ctx.f[n - 5];
    case 9: case 10: case 11: case 12: return &e->ctx.c[n - 9];
    case 13: ro_value = difficulty; return &ro_value;
    case 14: ro_value = rank; return &ro_value;
    case 15: case 16: case 17: return &e->pos[n - 15];
    case 18: ro_value = player.x; return &ro_value;
    case 19: ro_value = player.y; return &ro_value;
    case 20: ro_value = 0; return &ro_value;
    case 21: ro_value = player_angle_to(e->pos[0], e->pos[1]); return &ro_value;
    case 22: return &e->phase_timer;
    case 23: ro_value = fx_length(player.x - e->pos[0], player.y - e->pos[1]); return &ro_value;
    case 24: return &e->life;
    case 25: ro_value = player.shot; return &ro_value;
    }
    return 0;
}

static int id_var(s32 raw)              /* the variable an integer word names, or 0 */
{
    return raw <= -10001 && raw >= -10025 ? (int)(-10000 - raw) : 0;
}

static int f_var(s32 w)                 /* the variable a float word names, or 0 */
{
    u32 n = (u32)w - VAR;

    return n >= 1 && n <= 25 ? (int)n : 0;
}

static int is_float(int n)
{
    return var_type[n] == T_FLOAT || var_type[n] == T_RO_F;
}

/* an integer word: a number, or the variable's value (a float variable's bits, as the PC reads them) */
static s32 get_i(Enemy *e, s32 raw)
{
    int n = id_var(raw);
    s32 v;

    if (!n)
        return raw;
    v = *var_ptr(e, n);
    return is_float(n) ? fx_float_bits(v) : v;
}

/* a float word: 16.16, or the variable's value (an integer variable as a float is all but 0) */
static s32 get_f(Enemy *e, s32 w)
{
    int n = f_var(w);

    if (!n)
        return w;
    return is_float(n) ? *var_ptr(e, n) : 0;
}

/* the destination of a SET_ or MATH_: its number, and 1 float, 0 integer, -1 not writable */
static int dest(s32 raw, int *n)
{
    *n = id_var(raw);
    if (!*n)
        return -1;
    if (var_type[*n] == T_INT)
        return 0;
    if (var_type[*n] == T_FLOAT)
        return 1;
    return -1;
}

static s32 fmod_fx(s32 a, s32 b)
{
    s32 q;

    if (!b)
        return 0;
    q = fxdiv(a, b);
    q = q >= 0 ? q & ~0xFFFF : -((-q) & ~0xFFFF);     /* truncated */
    return a - fxmul(q, b);
}

static void math(Enemy *e, int op, u8 *a)
{
    int n, t = dest(I32(a, 0), &n);
    s32 l, r, *out;

    if (t < 0)
        return;
    out = var_ptr(e, n);
    if (t == 0) {
        l = get_i(e, I32(a, 1));
        r = get_i(e, I32(a, 2));
        switch (op) {
        case 0: *out = l + r; break;
        case 1: *out = l - r; break;
        case 2: *out = l * r; break;
        case 3: *out = r ? l / r : 0; break;
        case 4: *out = r ? l % r : 0; break;
        }
    } else {
        l = get_f(e, I32(a, 1));
        r = get_f(e, I32(a, 2));
        switch (op) {
        case 0: *out = l + r; break;
        case 1: *out = l - r; break;
        case 2: *out = fxmul(l, r); break;
        case 3: *out = fxdiv(l, r); break;
        case 4: *out = fmod_fx(l, r); break;
        }
    }
}

static void clamp_pos(Enemy *e)
{
    if (!e->has_limits)
        return;
    if (e->pos[0] < e->limit[0])
        e->pos[0] = e->limit[0];
    else if (e->pos[0] > e->limit[2])
        e->pos[0] = e->limit[2];
    if (e->pos[1] < e->limit[1])
        e->pos[1] = e->limit[1];
    else if (e->pos[1] > e->limit[3])
        e->pos[1] = e->limit[3];
}

static void start_interp(Enemy *e, int dur, int mode)
{
    e->interp_start[0] = e->pos[0];
    e->interp_start[1] = e->pos[1];
    e->interp_start[2] = e->pos[2];
    e->interp_dur = e->interp_time = dur;
    e->move_mode = 2;
    e->interp_mode = (u8)mode;
}

/* EclMoveDirTime and EclMoveTime: off = (cos, sin)(angle) * speed * t / 2 */
static void move_dir(Enemy *e, s32 angle, s32 speed, int t)
{
    fx_sincosmul(&e->interp_off[0], &e->interp_off[1], angle, speed * t / 2);
    e->interp_off[2] = 0;
}

static void kill_all(void)
{
    int i;
    Enemy *c = enemies;

    for (i = 0; i < MAX_ENEMIES; i++, c++) {
        if (!c->occupied || c->boss)
            continue;
        c->life = 0;
        if (!c->interactable && c->death_sub >= 0) {
            set_sub(&c->ctx, c->death_sub);
            c->death_sub = -1;
        }
    }
}

static Enemy *spawn(int sub, s32 *pos, int life, int item, s32 score);

static void shoot(Enemy *e)
{
    e->shot.x = e->pos[0] + e->shoot_off[0];
    e->shot.y = e->pos[1] + e->shoot_off[1];
    bullets_spawn_pattern(&e->shot);
}

static void bullet_op(Enemy *e, int op, u8 *a)
{
    Shooter *s = &e->shot;
    s32 c1, c2;

    s->sprite = S16(a, 0);
    s->aim = (u16)(op - OP_BULLET_FAN_AIMED);
    c1 = get_i(e, I32(a, 1)) + rank_lerp_i(e->rank_n1_lo, e->rank_n1_hi);
    s->count1 = (s16)(c1 <= 0 ? 1 : c1);
    c2 = get_i(e, I32(a, 2)) + rank_lerp_i(e->rank_n2_lo, e->rank_n2_hi);
    s->count2 = (s16)(c2 <= 0 ? 1 : c2);
    s->x = e->pos[0] + e->shoot_off[0];
    s->y = e->pos[1] + e->shoot_off[1];
    s->angle1 = fx_reduce(get_f(e, I32(a, 5)));
    s->speed1 = get_f(e, I32(a, 3));
    if (s->speed1) {
        s->speed1 += rank_lerp_f(e->rank_speed_lo, e->rank_speed_hi);
        if (s->speed1 < 19661)              /* 0.3 */
            s->speed1 = 19661;
    }
    s->angle2 = get_f(e, I32(a, 6));
    s->speed2 = get_f(e, I32(a, 4)) + rank_lerp_f(e->rank_speed_lo, e->rank_speed_hi) / 2;
    if (s->speed2 < 19661)
        s->speed2 = 19661;
    s->flags = (u32)I32(a, 7);
    s->color = (s16)get_i(e, (s32)S16(a, 1));
    if (s->sprite < 0 || s->sprite >= BULLET_TYPES)
        return;
    if (!e->shooting_disabled)
        bullets_spawn_pattern(s);
}

static void unhandled(int op)
{
    if (op >= 0 && op < 160 && !warned[op]) {
        warned[op] = 1;
        note("ecl: opcode %d not yet\n", op, 0, 0);
    }
}

/* RunEcl: -1 when the enemy deletes itself */
/* The bodies of the instructions with big locals, out of run_ecl: its frame is on every deep path (a boss's
   special move spawning bullets from inside it), and the compiler keeps every case's locals in it. */
static void laser_op(Enemy *e, u8 *a, int aimed)
{
    Shooter ls;
    int n;

    ls.x = e->pos[0] + e->shoot_off[0];
    ls.y = e->pos[1] + e->shoot_off[1];
    ls.sprite = S16(a, 0);
    ls.color = S16(a, 1);
    ls.angle1 = get_f(e, I32(a, 1));
    ls.speed1 = get_f(e, I32(a, 2));
    ls.ex_f[0] = get_f(e, I32(a, 3));
    ls.ex_f[1] = get_f(e, I32(a, 4));
    ls.ex_f[2] = get_f(e, I32(a, 5));
    ls.ex_f[3] = I32(a, 6);
    for (n = 0; n < 5; n++)
        ls.ex_i[n] = I32(a, 7 + n);
    ls.flags = (u32)I32(a, 12);
    e->lasers[e->laser_store & 31] = (s8)laser_spawn(&ls, aimed);
}

static void create_op(Enemy *e, u8 *a)
{
    s32 p[3];
    int n;

    for (n = 0; n < 3; n++)
        p[n] = get_f(e, I32(a, 1 + n));
    spawn(I32(a, 0), p, S16(a, 8), S16(a, 9), I32(a, 5));
}

static int run_ecl(Enemy *e)
{
    u8 *ip, *a;
    int op, n, t;
    s32 v, ang;

restart:
    ip = e->ctx.ip;
    if (e->pending_interrupt >= 0)
        goto run_interrupt;
    while (e->ctx.time == I32(ip, 0)) {
        if (!(ip[9] & (1 << difficulty)))
            goto next;
        a = ARGS(ip);
        op = S16(ip, 2);
        switch (op) {
        case OP_NOP:
            break;
        case OP_ENEMY_DELETE:
            return -1;
        case OP_LOOP:
            n = id_var(I32(a, 2));
            if (n) {
                v = *var_ptr(e, n) - 1;
                if (var_type[n] == T_INT)
                    *var_ptr(e, n) = v;
            } else
                v = I32(a, 2) - 1;
            if (v <= 0)
                break;
            /* fall through */
        case OP_JUMP:
        jump:
            e->ctx.time = I32(a, 0);
            ip += I32(a, 1);
            continue;
        case OP_SET_INT:
        case OP_SET_FLOAT:
            t = dest(I32(a, 0), &n);
            if (t == 0)
                *var_ptr(e, n) = get_i(e, I32(a, 1));
            else if (t == 1)
                *var_ptr(e, n) = get_f(e, I32(a, 1));
            break;
        case OP_MATH_REDUCE_ANGLE:
            if (dest(I32(a, 0), &n) == 1)
                *var_ptr(e, n) = fx_reduce(*var_ptr(e, n));
            break;
        case OP_SET_INT_RAND:
        case OP_SET_INT_RAND_MIN:
            v = (s32)rng_u32_range((u32)get_i(e, I32(a, 1)));
            if (op == OP_SET_INT_RAND_MIN)
                v += get_i(e, I32(a, 2));
            t = dest(I32(a, 0), &n);
            if (t == 0)
                *var_ptr(e, n) = v;
            break;
        case OP_SET_FLOAT_RAND:
        case OP_SET_FLOAT_RAND_MIN:
            v = fx_rand(get_f(e, I32(a, 1)));
            if (op == OP_SET_FLOAT_RAND_MIN)
                v += get_f(e, I32(a, 2));
            if (dest(I32(a, 0), &n) == 1)
                *var_ptr(e, n) = v;
            break;
        case OP_SET_VAR_SELF_X:
        case OP_SET_VAR_SELF_Y:
        case OP_SET_VAR_SELF_Z:
            v = e->pos[op - OP_SET_VAR_SELF_X];
            t = dest(I32(a, 0), &n);
            if (t == 1)
                *var_ptr(e, n) = v;
            else if (t == 0)
                *var_ptr(e, n) = fx_float_bits(v);
            break;
        case OP_MATH_INT_ADD: case OP_MATH_FLOAT_ADD: math(e, 0, a); break;
        case OP_MATH_INT_SUB: case OP_MATH_FLOAT_SUB: math(e, 1, a); break;
        case OP_MATH_INT_MUL: case OP_MATH_FLOAT_MUL: math(e, 2, a); break;
        case OP_MATH_INT_DIV: case OP_MATH_FLOAT_DIV: math(e, 3, a); break;
        case OP_MATH_INT_MOD: case OP_MATH_FLOAT_MOD: math(e, 4, a); break;
        case OP_MATH_INC:
        case OP_MATH_DEC:
            n = id_var(I32(a, 0));
            if (n && var_type[n] == T_INT)
                *var_ptr(e, n) += op == OP_MATH_INC ? 1 : -1;
            break;
        case OP_MATH_LINE_ANGLE:                 /* MATH_LINE_ANGLE: from (a1, a2) to (a3, a4) */
            if (dest(I32(a, 0), &n) == 1)
                *var_ptr(e, n) = fx_atan2(get_f(e, I32(a, 4)) - get_f(e, I32(a, 2)),
                                          get_f(e, I32(a, 3)) - get_f(e, I32(a, 1)));
            break;
        case OP_CMP_INT:
            {
                s32 l = get_i(e, I32(a, 0)), r = get_i(e, I32(a, 1));
                e->ctx.cmp = l == r ? 0 : l < r ? -1 : 1;
            }
            break;
        case OP_CMP_FLOAT:
            {
                s32 l = get_f(e, I32(a, 0)), r = get_f(e, I32(a, 1));
                e->ctx.cmp = l == r ? 0 : l < r ? -1 : 1;
            }
            break;
        case OP_JUMP_LSS: if (e->ctx.cmp < 0) goto jump; break;
        case OP_JUMP_LEQ: if (e->ctx.cmp <= 0) goto jump; break;
        case OP_JUMP_EQU: if (e->ctx.cmp == 0) goto jump; break;
        case OP_JUMP_GRE: if (e->ctx.cmp > 0) goto jump; break;
        case OP_JUMP_GEQ: if (e->ctx.cmp >= 0) goto jump; break;
        case OP_JUMP_NEQ: if (e->ctx.cmp != 0) goto jump; break;
        case OP_CALL:
        call:
            e->ctx.ip = ip + S16(ip, 3);
            if (!e->disable_stack)
                e->stack[e->depth] = e->ctx;
            set_sub(&e->ctx, I32(a, 0));
            if (!e->disable_stack && e->depth < ECL_STACK)
                e->depth++;
            e->ctx.i[0] = I32(a, 1);
            e->ctx.f[0] = I32(a, 2);
            goto restart;
        case OP_RET:
            if (e->depth > 0)
                e->depth--;
            e->ctx = e->stack[e->depth];
            goto restart;
        case OP_CALL_LSS: if (get_i(e, I32(a, 3)) < I32(a, 4)) goto call; break;
        case OP_CALL_LEQ: if (get_i(e, I32(a, 3)) <= I32(a, 4)) goto call; break;
        case OP_CALL_EQU: if (get_i(e, I32(a, 3)) == I32(a, 4)) goto call; break;
        case OP_CALL_GRE: if (get_i(e, I32(a, 3)) > I32(a, 4)) goto call; break;
        case OP_CALL_GEQ: if (get_i(e, I32(a, 3)) >= I32(a, 4)) goto call; break;
        case OP_CALL_NEQ: if (get_i(e, I32(a, 3)) != I32(a, 4)) goto call; break;
        case OP_MOVE_POSITION:
            e->pos[0] = get_f(e, I32(a, 0));
            e->pos[1] = get_f(e, I32(a, 1));
            e->pos[2] = get_f(e, I32(a, 2));
            clamp_pos(e);
            break;
        case OP_MOVE_AXIS_SPEED:
            e->axis[0] = get_f(e, I32(a, 0));
            e->axis[1] = get_f(e, I32(a, 1));
            e->axis[2] = get_f(e, I32(a, 2));
            e->move_mode = 0;
            break;
        case OP_MOVE_VELOCITY:
            e->angle = get_f(e, I32(a, 0));
            e->speed = get_f(e, I32(a, 1));
            e->move_mode = 1;
            break;
        case OP_MOVE_ANGULAR_VELOCITY:
            e->angvel = get_f(e, I32(a, 0));
            e->move_mode = 1;
            break;
        case OP_MOVE_TOWARDS_PLAYER:
            e->angle = player_angle_to(e->pos[0], e->pos[1]) + I32(a, 0);
            e->speed = get_f(e, I32(a, 1));
            e->move_mode = 1;
            break;
        case OP_MOVE_SPEED:
            e->speed = get_f(e, I32(a, 0));
            e->move_mode = 1;
            break;
        case OP_MOVE_ACCELERATION:
            e->accel = get_f(e, I32(a, 0));
            e->move_mode = 1;
            break;
        case OP_BULLET_FAN_AIMED: case OP_BULLET_FAN: case OP_BULLET_CIRCLE_AIMED: case OP_BULLET_CIRCLE:
        case OP_BULLET_OFFSET_CIRCLE_AIMED: case OP_BULLET_OFFSET_CIRCLE: case OP_BULLET_RANDOM_ANGLE:
        case OP_BULLET_RANDOM_SPEED: case OP_BULLET_RANDOM:
            bullet_op(e, op, a);
            break;
        case OP_BULLET_EFFECTS:
            for (n = 0; n < 4; n++) {
                e->shot.ex_i[n] = get_i(e, I32(a, n));
                e->shot.ex_f[n] = get_f(e, I32(a, 4 + n));
            }
            break;
        case OP_ANM_DEATH_EFFECTS:
            e->death_particle = (s8)a[0];
            e->death_spark = (s8)a[1];
            break;
        case OP_SHOOT_INTERVAL:
        case OP_SHOOT_INTERVAL_DELAYED:
            v = I32(a, 0);
            e->shoot_interval = v + rank_lerp_i(v / 5, -v / 5);
            if (op == OP_SHOOT_INTERVAL)
                e->shoot_timer = 0;
            else if (e->shoot_interval)
                e->shoot_timer = (s32)rng_u32_range((u32)e->shoot_interval);
            break;
        case OP_SHOOT_DISABLE: e->shooting_disabled = 1; break;
        case OP_SHOOT_ENABLE: e->shooting_disabled = 0; break;
        case OP_SHOOT_NOW: shoot(e); break;
        case OP_SHOOT_OFFSET:
            e->shoot_off[0] = get_f(e, I32(a, 0));
            e->shoot_off[1] = get_f(e, I32(a, 1));
            e->shoot_off[2] = get_f(e, I32(a, 2));
            break;
        case OP_LASER_INDEX:
            e->laser_store = get_i(e, I32(a, 0));
            break;
        case OP_LASER_CREATE:
        case OP_LASER_CREATE_AIMED:
            laser_op(e, a, op == OP_LASER_CREATE_AIMED);
            break;
        case OP_LASER_ROTATE:
        case OP_LASER_ROTATE_FROM_PLAYER:
        case OP_LASER_TEST:
        case OP_LASER_CANCEL:
            {
                int k = e->lasers[I32(a, 0) & 31];
                Laser *l = k >= 0 ? &lasers[k] : 0;

                if (op == OP_LASER_TEST)
                    e->ctx.cmp = l && l->used ? 0 : 1;
                else if (op == OP_LASER_CANCEL) {
                    if (l && l->used && l->state < LASER_DESPAWNING) {
                        l->state = LASER_DESPAWNING;
                        l->timer = 0;
                    }
                } else if (l && op == OP_LASER_ROTATE)
                    l->angle += get_f(e, I32(a, 1));
                else if (l)
                    l->angle = player_angle_to(l->x, l->y) + get_f(e, I32(a, 1));
            }
            break;
        case OP_LASER_OFFSET:
            {
                int k = e->lasers[I32(a, 0) & 31];

                if (k >= 0) {
                    lasers[k].x = e->pos[0] + I32(a, 1);
                    lasers[k].y = e->pos[1] + I32(a, 2);
                }
            }
            break;
        case OP_LASER_CLEAR_ALL:
            for (n = 0; n < 32; n++)
                e->lasers[n] = -1;
            break;
        case OP_BOSS_SET:
            if (I32(a, 0) >= 0) {
                bosses[I32(a, 0) & 7] = e;
                boss_present = 1;
                e->boss = 1;
                e->boss_id = (u8)I32(a, 0);
            } else {
                boss_present = 0;
                bosses[e->boss_id & 7] = 0;
                e->boss = 0;
            }
            break;
        case OP_MOVE_VELOCITY_INTERP_DECELERATE: case OP_MOVE_VELOCITY_INTERP_DECELERATE_FAST: case OP_MOVE_VELOCITY_INTERP_ACCELERATE: case OP_MOVE_VELOCITY_INTERP_ACCELERATE_FAST:
            move_dir(e, get_f(e, I32(a, 1)), I32(a, 2), I32(a, 0));
            start_interp(e, I32(a, 0), 1 + op - OP_MOVE_VELOCITY_INTERP_DECELERATE);
            break;
        case OP_MOVE_POSITION_INTERP_LINEAR: case OP_MOVE_POSITION_INTERP_DECELERATE: case OP_MOVE_POSITION_INTERP_DECELERATE_FAST: case OP_MOVE_POSITION_INTERP_ACCELERATE: case OP_MOVE_POSITION_INTERP_ACCELERATE_FAST:
            for (n = 0; n < 3; n++)
                e->interp_off[n] = get_f(e, I32(a, 1 + n)) - e->pos[n];
            start_interp(e, I32(a, 0), op - OP_MOVE_POSITION_INTERP_LINEAR);
            e->axis[0] = e->axis[1] = e->axis[2] = 0;
            break;
        case OP_MOVE_AS_INTERP_DECELERATE: case OP_MOVE_AS_INTERP_DECELERATE_FAST: case OP_MOVE_AS_INTERP_ACCELERATE: case OP_MOVE_AS_INTERP_ACCELERATE_FAST:
            move_dir(e, e->angle, e->speed, I32(a, 0));
            start_interp(e, I32(a, 0), 1 + op - OP_MOVE_AS_INTERP_DECELERATE);
            break;
        case OP_MOVE_BOUNDS_SET:
            for (n = 0; n < 4; n++)
                e->limit[n] = I32(a, n);
            e->has_limits = 1;
            break;
        case OP_MOVE_BOUNDS_DISABLE:
            e->has_limits = 0;
            break;
        case OP_MOVE_RAND:
        case OP_MOVE_RAND_IN_BOUNDS:
            e->angle = fx_rand(I32(a, 1) - I32(a, 0)) + I32(a, 0);
            if (op == OP_MOVE_RAND)
                break;
            ang = e->angle;
            if (e->pos[0] < e->limit[0] + FX(96)) {
                if (ang > FX_HALF_PI)
                    ang = FX_PI - ang;
                else if (ang < -FX_HALF_PI)
                    ang = -FX_PI - ang;
            }
            if (e->pos[0] > e->limit[2] - FX(96)) {
                if (ang < FX_HALF_PI && ang >= 0)
                    ang = FX_PI - ang;
                else if (ang > -FX_HALF_PI && ang <= 0)
                    ang = -FX_PI - ang;
            }
            if (e->pos[1] < e->limit[1] + FX(48) && ang < 0)
                ang = -ang;
            if (e->pos[1] > e->limit[3] - FX(48) && ang > 0)
                ang = -ang;
            e->angle = ang;
            break;
        case OP_BULLET_CANCEL:
            bullets_despawn(0);
            break;
        case OP_BULLET_SOUND:
            if (I32(a, 0) >= 0) {
                e->shot.sfx = I32(a, 0);
                e->shot.flags |= EX_SPAWN_SOUND;
            } else
                e->shot.flags &= ~EX_SPAWN_SOUND;
            break;
        case OP_SPELLCARD_START:
            banner_spell(S16(a, 0), S16(a, 1));
            spell_ticks = 1;
            spell_capturing = 1;
            spell_id = S16(a, 1);
            spell_capture_score = spell_score(spell_id);
            if (spell_id >= 0 && spell_id < SAVE_SPELLS && save.attempts[spell_id] < 9999)
                save.attempts[spell_id]++;  /* Catk: MAX_SPELL_ATTEMPTS */
            game_spell_bg(1);
            sound_play(SOUND_SPELLCARD);   /* ShowSpellcard's */
            bullets_despawn(0);
            reset_rank(e);
            break;
        case OP_SPELLCARD_END:
            if (spell_ticks) {
                banner_end_spell();
                if (spell_ticks == 1) {
                    bullets_despawn_for_score(12800, 1);
                    if (spell_capturing) {  /* captured: the score and a tenth more for each second left */
                        n = spell_capture_score + spell_capture_score * spell_seconds / 10;
                        add_score(n);
                        hud_spell_bonus(n);
                        spells_captured++;
                        if (spell_id >= 0 && spell_id < SAVE_SPELLS)
                            save.captures[spell_id]++;
                    }
                }
                spell_ticks = 0;
            }
            game_spell_bg(0);
            break;
        case OP_ENEMY_CREATE:
            create_op(e, a);
            break;
        case OP_ENEMY_KILL_ALL:
            kill_all();
            break;
        case OP_ANM_SET_MAIN:
            anm_set_script(&e->vm, I32(a, 0) + OFFSET_ENEMY);
            break;
        case OP_ANM_SET_POSES:
            e->pose_default = S16(a, 0);
            e->pose_from_left = S16(a, 1);
            e->pose_from_right = S16(a, 2);
            e->pose_left = S16(a, 3);
            e->pose_right = S16(a, 4);
            e->pose_current = 0xFF;
            break;
        case OP_ANM_SET_SLOT:
            if ((u32)I32(a, 0) < ENEMY_SLOTS)
                anm_set_script(&e->vms[I32(a, 0)], I32(a, 1) + OFFSET_ENEMY);
            break;
        case OP_ORBIT_EFFECT:
            if (e->orbit_count < 12 && (u32)I32(a, 0) < 28) {
                e->orbit[e->orbit_count] = effect_orbit(e->pos[0], e->pos[1], orbit_colors[I32(a, 0)], &I32(a, 1));
                e->orbit_radius = I32(a, 4);
                e->orbit_count++;
            }
            break;
        case OP_EFFECT_SOUND:
            sound_play(I32(a, 0));
            break;
        case OP_STD_UNPAUSE:            /* the stage background's camera goes on */
            stage_unpause = 1;
            break;
        case OP_DEBUG_WATCH:
            break;
        case OP_BOSS_SET_LIFE_COUNT:
            hud_boss_lives = I32(a, 0);
            gameplay_ticks += 1800;     /* as the PC: 30 seconds more of completion, for no clear reason */
            break;
        case OP_EFFECT_PARTICLE:
            effect_spawn(I32(a, 0), e->pos[0], e->pos[1], I32(a, 1), (u32)I32(a, 2));
            break;
        case OP_DROP_ITEM_ID:
            item_spawn(e->pos[0], e->pos[1], I32(a, 0), ITEM_FALLING);
            break;
        case OP_DROP_ITEMS:             /* within 144 pixels: the first a big power item */
            for (n = 0; n < I32(a, 0); n++) {
                s32 x = e->pos[0] + fx_rand(FX(144)) - FX(72);
                s32 y = e->pos[1] + fx_rand(FX(144)) - FX(72);

                item_spawn(x, y, player_power < MAX_POWER ? (n == 0 ? ITEM_POWER_BIG : ITEM_POWER_SMALL)
                                                          : ITEM_POINT, ITEM_FALLING);
            }
            break;
        case OP_ENEMY_SET_HITBOX:
            e->hit[0] = I32(a, 0);
            e->hit[1] = I32(a, 1);
            e->hit[2] = I32(a, 2);
            break;
        case OP_ENEMY_FLAG_COLLISION: e->contact = (u8)I32(a, 0); break;
        case OP_ENEMY_FLAG_CAN_TAKE_DAMAGE: e->damageable = (u8)I32(a, 0); break;
        case OP_ENEMY_FLAGS_DEATH: e->death_mode = (u8)I32(a, 0); break;
        case OP_DEATH_CALLBACK_SUB: e->death_sub = I32(a, 0); break;
        case OP_ENEMY_INTERRUPT_SET: e->interrupts[I32(a, 1) & 7] = I32(a, 0); break;
        case OP_ENEMY_INTERRUPT:
            e->pending_interrupt = I32(a, 0);
            goto run_interrupt;
        case OP_ENEMY_LIFE_SET: e->life = e->max_life = I32(a, 0); break;
        case OP_PHASE_TIMER_SET: e->phase_timer = I32(a, 0); break;
        case OP_LIFE_CALLBACK_THRESHOLD: e->life_cb_threshold = I32(a, 0); break;
        case OP_LIFE_CALLBACK_SUB: e->life_cb_sub = I32(a, 0); break;
        case OP_TIMER_CALLBACK_THRESHOLD:
            e->timer_cb_threshold = I32(a, 0);
            e->phase_timer = 0;
            break;
        case OP_TIMER_CALLBACK_SUB: e->timer_cb_sub = I32(a, 0); break;
        case OP_ENEMY_FLAG_INTERACTABLE: e->interactable = (u8)I32(a, 0); break;
        case OP_ANM_FLAG_ROTATION: e->rotate_anm = (u8)I32(a, 0); break;
        case OP_ECL_TIME_ADD: e->ctx.time += get_i(e, I32(a, 0)); break;
        case OP_ANM_INTERRUPT_MAIN: e->vm.interrupt = (s16)I32(a, 0); break;
        case OP_ANM_INTERRUPT_SLOT:
            if ((u32)I32(a, 0) < ENEMY_SLOTS)
                e->vms[I32(a, 0)].interrupt = (s16)I32(a, 1);
            break;
        case OP_ENEMY_FLAG_DISABLE_CALLSTACK: e->disable_stack = (u8)I32(a, 0); break;
        case OP_BULLET_RANK_INFLUENCE:
            e->rank_speed_lo = I32(a, 0);
            e->rank_speed_hi = I32(a, 1);
            e->rank_n1_lo = (s16)I32(a, 2);
            e->rank_n1_hi = (s16)I32(a, 3);
            e->rank_n2_lo = (s16)I32(a, 4);
            e->rank_n2_hi = (s16)I32(a, 5);
            break;
        case OP_ENEMY_FLAG_INVISIBLE: e->invisible = (u8)I32(a, 0); break;
        case OP_PHASE_ADVANCE:
            e->timer_cb_sub = e->death_sub;
            e->phase_timer = 0;
            break;
        case OP_SPELLCARD_FLAG_TIMEOUT: e->timeout_spell = (u8)I32(a, 0); break;
        case OP_EX_INS_CALL:            /* the bosses' special moves (exins.c) */
            exins_call(e, I32(a, 0), I32(a, 1));
            break;
        case OP_EX_INS_REPEAT:
            e->ctx.func = (s8)(I32(a, 0) >= 0 && I32(a, 0) < EXINS_COUNT ? I32(a, 0) : -1);
            break;
        default:
            unhandled(op);
            break;
        }
    next:
        ip += S16(ip, 3);
    }
    goto moved;

run_interrupt:
    e->ctx.ip = S16(ip, 3) > 0 ? ip + S16(ip, 3) : ip;
    if (!e->disable_stack)
        e->stack[e->depth] = e->ctx;
    set_sub(&e->ctx, e->interrupts[e->pending_interrupt & 7]);
    if (e->depth < ECL_STACK)
        e->depth++;
    e->pending_interrupt = -1;
    goto restart;

moved:
    if (e->move_mode == 1) {
        e->angle = fx_reduce_add(e->angle, e->angvel);
        e->speed += e->accel;
        fx_sincosmul(&e->axis[0], &e->axis[1], e->angle, e->speed);
        e->axis[2] = 0;
    } else if (e->move_mode == 2) {
        s32 f;

        e->interp_time--;
        f = e->interp_dur ? FX(e->interp_time) / e->interp_dur : 0;
        if (f >= FX(1))
            f = FX(1);
        switch (e->interp_mode) {
        case 0: f = FX(1) - f; break;
        case 1: f = FX(1) - fxmul(f, f); break;
        case 2: f = fxmul(f, f); f = FX(1) - fxmul(f, f); break;
        case 3: f = FX(1) - f; f = fxmul(f, f); break;
        case 4: f = FX(1) - f; f = fxmul(f, f); f = fxmul(f, f); break;
        }
        for (n = 0; n < 3; n++)
            e->axis[n] = fxmul(f, e->interp_off[n]) + e->interp_start[n] - e->pos[n];
        e->angle = fx_atan2(e->axis[1], e->axis[0]);
        if (e->interp_time <= 0) {
            e->move_mode = 0;
            for (n = 0; n < 3; n++) {
                e->pos[n] = e->interp_start[n] + e->interp_off[n];
                e->axis[n] = 0;
            }
        }
    }
    if (e->life > 0) {
        if (e->shoot_interval > 0 && ++e->shoot_timer >= e->shoot_interval) {
            shoot(e);
            e->shoot_timer = 0;
        }
        if (e->pose_left >= 0) {
            int pose = e->axis[0] < 0 ? 1 : e->axis[0] > 0 ? 2 : 0;

            if (e->pose_current != pose) {
                if (pose == 0)
                    anm_set_script(&e->vm, OFFSET_ENEMY + (e->pose_current == 0xFF ? e->pose_default
                                   : e->pose_current == 1 ? e->pose_from_left : e->pose_from_right));
                else
                    anm_set_script(&e->vm, OFFSET_ENEMY + (pose == 1 ? e->pose_left : e->pose_right));
                e->pose_current = (u8)pose;
            }
        }
        if (e->ctx.func >= 0)
            exins_call(e, e->ctx.func, 0);
    }
    e->ctx.ip = ip;
    e->ctx.time++;
    return 0;
}

/* ---- the manager ---- */

static void make_template(void)
{
    int i;
    Enemy *t = &template;

    for (i = 0; i < (int)sizeof(Enemy); i++)
        ((u8 *)t)[i] = 0;
    for (i = 0; i < ENEMY_SLOTS; i++)
        t->vms[i].script_id = NO_SCRIPT;
    t->vm.script_id = NO_SCRIPT;
    t->occupied = 1;
    t->interactable = 1;
    t->contact = 1;
    t->hit[0] = t->hit[1] = t->hit[2] = FX(12);
    t->life = 1;
    t->score = 100;
    t->pose_left = t->pose_right = t->pose_default = NO_SCRIPT;
    t->damageable = 1;
    t->death_mode = 0;                  /* EnemyDeath_DespawnNoCallback */
    t->death_sub = -1;
    t->pending_interrupt = -1;
    t->ctx.func = -1;
    t->life_cb_threshold = -1;
    t->timer_cb_threshold = -1;
    t->rank_speed_lo = -FX(1) / 2;
    t->rank_speed_hi = FX(1) / 2;
    t->color = 0xFFFFFFFF;
    for (i = 0; i < 32; i++)
        t->lasers[i] = -1;
}

static Enemy *spawn(int sub, s32 *pos, int life, int item, s32 score)
{
    Enemy *e = enemies;
    int i;

    for (i = 0; i < MAX_ENEMIES; i++, e++) {
        if (e->occupied)
            continue;
        *e = template;
        if (life >= 0)
            e->life = life;
        e->pos[0] = pos[0];
        e->pos[1] = pos[1];
        e->pos[2] = pos[2];
        set_sub(&e->ctx, sub);
        if (run_ecl(e) < 0) {           /* deleted on its first frame */
            e->occupied = 0;
            return 0;
        }
        e->color = e->vm.color;
        e->item_drop = (s8)item;
        if (life >= 0)
            e->life = life;
        if (score >= 0)
            e->score = score;
        e->max_life = e->life;
        return e;
    }
    return 0;
}

static void run_timeline(void)
{
    s16 *t;
    s32 pos[3];
    int op, i, item, life;
    s32 score;
    Enemy *e;

    /* the rank creeps up as the stage goes on, faster with fewer lives in hand */
    i = (10 - player_lives) * 240;
    if (!msg_active() && tl_time > 0 && i > 0 && tl_time % i == 0)
        subrank_up(100);
    while ((t = (s16 *)tl_ip)[0] >= 0) {
        if (tl_time == t[0]) {
            op = t[2];
            if (op <= TL_DUMMY_CREATE_MIRROR_RANDOM) {
                if (!boss_present) {
                    for (i = 0; i < 3; i++)
                        pos[i] = I32(tl_ip + 8, i);
                    if (op & 1) {           /* DUMMY_: no life, a random item, no score */
                        life = -1;
                        item = -1;
                        score = -1;
                    } else {
                        life = (s16)S16(tl_ip + 8, 6);
                        item = (s16)S16(tl_ip + 8, 7);
                        score = I32(tl_ip + 8, 4);
                    }
                    if (op >= TL_ENEMY_CREATE_RANDOM) {
                        if (pos[0] <= FX(-990))
                            pos[0] = fx_rand(FX(368));      /* playerMovementAreaSize */
                        if (pos[1] <= FX(-990))
                            pos[1] = fx_rand(FX(416));
                        if (pos[2] <= FX(-990))
                            pos[2] = fx_rand(FX(800));
                    }
                    e = spawn(t[1], pos, life, item, score);
                    if (e && (op == TL_ENEMY_CREATE_MIRROR || op == TL_DUMMY_CREATE_MIRROR
                              || op == TL_ENEMY_CREATE_MIRROR_RANDOM || op == TL_DUMMY_CREATE_MIRROR_RANDOM))
                        e->mirrored = 1;
                }
            } else if (op == TL_BOSS_INTERRUPT) {
                if (bosses[I32(tl_ip + 8, 0) & 7])
                    bosses[I32(tl_ip + 8, 0) & 7]->pending_interrupt = I32(tl_ip + 8, 1);
            } else if (op == TL_PLAYER_POWER) {
                player_power = t[1];
            } else if (op == TL_BOSS_WAIT) {
                e = bosses[t[1] & 7];
                if (e && e->occupied) {
                    tl_time--;
                    return;
                }
            } else if (op == TL_MSG_READ) {
                if (difficulty == EASY && cur_stage == 5 && t[1] == 1)
                    msg_read(player.shot / 2 * 10 + 3);
                else
                    msg_read(player.shot / 2 * 10 + t[1]);
            } else if (op == TL_MSG_WAIT) {
                if (msg_wait()) {
                    tl_time--;
                    return;
                }
            }
        } else if (tl_time < t[0])
            break;
        tl_ip += t[3];
    }
}

static int in_bounds(Enemy *e)
{
    s32 hw = FX(e->vm.sprite ? e->vm.sprite->pw : 0) / 2, hh = FX(e->vm.sprite ? e->vm.sprite->ph : 0) / 2;

    return !(e->pos[0] + hw < 0 || e->pos[0] - hw > REGION_W || e->pos[1] + hh < 0 || e->pos[1] - hh > REGION_H);
}

static void despawn(Enemy *e)
{
    if (e->death_mode == 0)
        e->occupied = 0;
    else
        e->interactable = 0;
    if (e->boss)
        boss_present = 0;
    if (e->orbit_count)
        reset_orbits(e);
}

static void life_callback(Enemy *e)
{
    if (e->life < e->life_cb_threshold) {
        e->life = e->life_cb_threshold;
        set_sub(&e->ctx, e->life_cb_sub);
        e->life_cb_threshold = -1;
        e->timer_cb_sub = e->death_sub;
        reset_rank(e);
        e->depth = 0;
        kill_all();
    }
}

int enemy_boss_present(void)           /* Gui::IsBossPresent */
{
    return boss_present;
}

static void timer_callback(Enemy *e)
{
    if (e->boss) {
        spell_seconds = hud_spell_seconds = (e->timer_cb_threshold - e->phase_timer) / 60;
        if (spell_seconds < 10 && spell_seconds != last_seconds)        /* the Gui's warning */
            sound_play(SOUND_TIMER_WARNING);
        last_seconds = spell_seconds;
    }
    if (e->phase_timer >= e->timer_cb_threshold) {
        if (e->life_cb_threshold > 0) {
            e->life = e->life_cb_threshold;
            e->life_cb_threshold = -1;
        }
        set_sub(&e->ctx, e->timer_cb_sub);
        e->timer_cb_threshold = -1;
        e->timer_cb_sub = e->death_sub;
        e->phase_timer = 0;
        if (!e->timeout_spell) {
            spell_capturing = 0;
            if (spell_ticks)
                spell_ticks++;
            bullets_despawn(1);
        }
        kill_all();
        reset_rank(e);
        e->depth = 0;
    }
}

static void copy(char *d, char *s)
{
    while ((*d++ = *s++) != 0)
        ;
}

void enemy_spell_failed(void)          /* the player died: no capture */
{
    spell_capturing = 0;
}

void enemy_bomb_used(void)
{
    spell_capturing = 0;
    spell_bomb_tick = spell_ticks;
}

int enemies_init(int stage)
{
    char name[24];
    int n, i;
    s32 *hdr;

    for (i = 0; i < MAX_ENEMIES; i++)
        enemies[i].occupied = 0;
    for (i = 0; i < 8; i++)
        bosses[i] = 0;
    boss_present = spell_ticks = spell_capturing = spell_bomb_tick = random_spawn_index = random_table_index = 0;
    spell_id = spell_seconds = 0;
    enemy_high_water = 0;
    cur_stage = stage;
    make_template();
    copy(name, "stg0enm");
    name[3] = (char)('0' + stage);
    if (anm_load(name, OFFSET_ENEMY))
        return -1;
    copy(name, "stg0enm2");
    name[3] = (char)('0' + stage);
    if (stage != 3 && stage != 4)
        anm_load(name, OFFSET_ENEMY);   /* stgNenm2, where the stage has one: its ids follow on */
    copy(name, "ecl/ecldata0.ecs");
    name[11] = (char)('0' + stage);
    n = fs_load(name, ecl, ECL_MAX);
    if (n < 16) {
        printf("enemy: can't load %s (%d)\n", name, n);
        return -1;
    }
    hdr = (s32 *)ecl;
    sub_count = S16(ecl, 0);
    subs = (u8 **)(ecl + 16);
    for (i = 0; i < sub_count; i++)         /* offsets to pointers, in place */
        subs[i] = ecl + hdr[4 + i];
    timeline = tl_ip = ecl + hdr[1];
    tl_time = 0;
    return 0;
}

void enemies_update(void)
{
    Enemy *e = enemies;
    int i, j, before;
    s32 damage, hw, hh;
    int by_bomb;

    run_timeline();
    enemy_count = 0;
    for (i = 0; i < MAX_ENEMIES; i++, e++) {
        if (!e->occupied)
            continue;
        enemy_count++;
        e->pos[0] += e->mirrored ? -e->axis[0] : e->axis[0];    /* Move */
        e->pos[1] += e->axis[1];
        e->pos[2] += e->axis[2];
        clamp_pos(e);
        if (!e->been_in_bounds && in_bounds(e))
            e->been_in_bounds = 1;
        if (e->been_in_bounds && !in_bounds(e)) {
            e->occupied = 0;
            despawn(e);
            continue;
        }
        if (e->life_cb_threshold >= 0)
            life_callback(e);
        if (e->timer_cb_threshold >= 0)
            timer_callback(e);
        if (run_ecl(e) < 0) {
            e->occupied = 0;
            despawn(e);
            continue;
        }
        clamp_pos(e);
        e->vm.color = e->color;
        anm_run(&e->vm);
        e->color = e->vm.color;
        for (j = 0; j < ENEMY_SLOTS; j++)
            if (e->vms[j].script_id >= 0 && !anm_run(&e->vms[j]))
                e->vms[j].script_id = NO_SCRIPT;
        if (e->been_in_bounds && !e->invisible) {
            before = e->life;
            by_bomb = 0;
            if (e->contact && e->interactable) {
                hw = fxdiv(e->hit[0], FX(3) / 2);
                hh = fxdiv(e->hit[1], FX(3) / 2);
                if (player_check_collision(e->pos[0], e->pos[1], hw, hh) == 1 && e->interactable && !e->boss)
                    e->life -= 10;
            }
            if (e->interactable) {
                damage = player_damage_to_enemy(e->pos[0], e->pos[1], e->hit[0], e->hit[1], &by_bomb);
                if (damage > 70)
                    damage = 70;
                game_score += damage / 5 * 10;
                if (spell_ticks) {              /* spell cards resist: shots a seventh, */
                    if (!by_bomb)
                        damage = damage > 7 ? damage / 7 : damage ? 1 : 0;
                    else if (spell_bomb_tick)   /* a bomb a third if it began after the card */
                        damage = damage > 3 ? damage / 3 : damage ? 1 : 0;
                }
                if (e->damageable)
                    e->life -= damage;
                if (player.homing_y < e->pos[1]) {
                    player.homing_x = e->pos[0];
                    player.homing_y = e->pos[1];
                }
            }
            if (e->life <= 0 && e->interactable) {
                e->life_cb_threshold = -1;
                e->timer_cb_threshold = -1;
                switch (e->death_mode) {
                case 3:                         /* EnemyDeath_SetHpTo1 */
                    e->life = 1;
                    e->damageable = 0;
                    e->death_mode = 0;
                    boss_present = 0;
                    effect_spawn(e->death_particle, e->pos[0], e->pos[1], 3, 0xFFFFFFFF);
                    break;
                case 1:                         /* DisableInteraction */
                    game_score += e->score;
                    e->interactable = 0;
                    goto boss;
                case 0:                         /* DespawnNoCallback */
                    game_score += e->score;
                    e->occupied = 0;
                boss:
                    if (e->boss) {
                        boss_present = 0;
                        reset_orbits(e);
                    }
                    /* fall through */
                case 2:                         /* DropItemsOnly */
                    if (e->item_drop >= 0) {
                        effect_spawn(e->death_spark + PARTICLE_SPARK, e->pos[0], e->pos[1], 3, 0xFFFFFFFF);
                        item_spawn(e->pos[0], e->pos[1], e->item_drop, by_bomb);
                    } else if (e->item_drop == ITEM_RANDOM) {
                        if (random_spawn_index % 3 == 0) {
                            effect_spawn(e->death_spark + PARTICLE_SPARK, e->pos[0], e->pos[1], 6, 0xFFFFFFFF);
                            item_spawn(e->pos[0], e->pos[1], random_items[random_table_index], by_bomb);
                            if (++random_table_index >= 32)
                                random_table_index = 0;
                        }
                        random_spawn_index++;
                    }
                    if (e->boss && !spell_ticks)
                        bullets_despawn_for_score(12800, 0);
                    e->life = 0;
                    break;
                }
                sound_play(i % 2 + SOUND_ENEMY_DIE);
                effect_spawn(e->death_particle, e->pos[0], e->pos[1], 1, 0xFFFFFFFF);
                effect_spawn(e->death_spark + PARTICLE_SPARK, e->pos[0], e->pos[1], 4, 0xFFFFFFFF);
                if (e->death_sub >= 0) {
                    reset_rank(e);
                    e->depth = 0;
                    set_sub(&e->ctx, e->death_sub);
                    e->death_sub = -1;
                }
            }
            if (e->boss && !msg_active())       /* SetBossHealthBar */
                hud_boss_bar = e->max_life > 0 && e->life > 0 ? (((e->life << 8) / e->max_life) << 8) : 0;
            if (e->hit_delay) {
                e->hit_delay--;
                e->vm.flags &= ~VM_COLOR_ADD;
            } else if (before > e->life) {
                sound_play(SOUND_ENEMY_HIT);
                e->vm.flags |= VM_COLOR_ADD;
                e->hit_delay = 4;
            } else
                e->vm.flags &= ~VM_COLOR_ADD;
        }
        for (j = 0; j < e->orbit_count; j++)    /* UpdateOrbitEffects */
            if (e->orbit[j])
                effect_orbit_follow(e->orbit[j], e->pos[0], e->pos[1], e->orbit_radius);
        if (!gm_time_stopped)
            e->phase_timer++;
    }
    if (enemy_count > enemy_high_water) {
        enemy_high_water = enemy_count;
        if (enemy_high_water > MAX_ENEMIES * 3 / 4)
            note("enemy: %d at once\n", enemy_high_water, 0, 0);
    }
    if (spell_ticks)
        spell_ticks++;
    tl_time++;
}

static void draw_vm(Enemy *e, AnmVm *vm, int follow)
{
    if (follow)
        vm->rot[2] = (s32)fx_ba(e->angle);
    vm->pos[0] = e->pos[0] + vm->offset[0] + REGION_X;
    vm->pos[1] = e->pos[1] + vm->offset[1] + REGION_Y;
    anm_draw_2d_rotated(vm);
}

void enemies_draw(void)
{
    Enemy *e = enemies;
    int i, j;

    for (i = 0; i < MAX_ENEMIES; i++, e++) {
        if (!e->occupied || e->invisible)
            continue;
        for (j = 0; j < ENEMY_SLOTS / 2; j++)
            if (e->vms[j].script_id >= 0)
                draw_vm(e, &e->vms[j], e->vms[j].autorotate);
        draw_vm(e, &e->vm, e->rotate_anm);
        for (; j < ENEMY_SLOTS; j++)
            if (e->vms[j].script_id >= 0)
                draw_vm(e, &e->vms[j], e->vms[j].autorotate);
    }
}
