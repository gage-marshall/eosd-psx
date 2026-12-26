/*
 * The player: Player.cpp from the decomp, in fixed point. Function by function the same order of
 * work as the PC, so the shot patterns and the feel match: HandlePlayerInputs, the state machine of
 * Player_OnUpdate, SpawnBullets and FireSingleBullet, UpdatePlayerBullets, the draws.
 */
#include <stdio.h>
#include "sound.h"
#include "player.h"
#include "msg.h"
#include "input.h"
#include "bullet.h"
#include "fx.h"
#include "gm.h"
#include "item.h"
#include "effect.h"
#include "enemy.h"

#define REGION_X    region_x    /* the game region's place: gm.c, moved by the screen shake */
#define REGION_Y    region_y
#define REGION_W    FX(384)
#define REGION_H    FX(448)
#define MOVE_X0     FX(8)       /* playerMovementArea: 8 and 16 in from the region's edges */
#define MOVE_X1     FX(376)
#define MOVE_Y0     FX(16)
#define MOVE_Y1     FX(432)

Player player;
int player_power;
int player_lives = 2, player_bombs = 3, player_deaths, player_graze, player_invincible, player_out_of_lives;

/* g_CharData, with the diagonal speeds as Player_AddedCallback works them out (linear / sqrt 2) */
static s32 char_speed[4][4] = {
    {FX(4), FX(2), 185364, 92682},
    {FX(4), FX(2), 185364, 92682},
    {FX(5), 163840, 231705, 115852},
    {FX(5), 163840, 231705, 115852},
};
static ShtLevel *char_shot[4] = {shot_ReimuA, shot_ReimuB, shot_MarisaA, shot_MarisaB};

static u32 isqrt(u32 v)
{
    u32 r = 0, b = 1UL << 30;

    while (b > v)
        b >>= 2;
    while (b) {
        if (v >= r + b) {
            v -= r + b;
            r = (r >> 1) + b;
        } else
            r >>= 1;
        b >>= 2;
    }
    return r;
}

/* the velocity's length set to speed, its heading kept (speeds up to about 16 pixels a frame) */
static void set_speed(PlayerBullet *b, s32 speed)
{
    s32 x = b->vx >> 8, y = b->vy >> 8, len, f;

    len = (s32)isqrt((u32)(x * x + y * y));     /* 8 fraction bits */
    if (!len)
        return;
    f = speed * 256 / len;                      /* the ratio, 16.16 */
    b->vx = (b->vx >> 4) * (f >> 4) >> 8;
    b->vy = (b->vy >> 4) * (f >> 4) >> 8;
}

/* a homing shot turns toward the target: the PC's vector sum, then its speed clamped to 1..10 */
static void home(Player *p, PlayerBullet *b)
{
    s32 dx = p->homing_x - b->x, dy = p->homing_y - b->y, len;

    len = fxdiv(fx_length(dx, dy), b->speed / 4);
    if (len < FX(1))
        len = FX(1);
    dx = fxdiv(dx, len) + b->vx;
    dy = fxdiv(dy, len) + b->vy;
    len = fx_length(dx, dy);
    b->speed = len < FX(10) ? len : FX(10);
    if (b->speed < FX(1))
        b->speed = FX(1);
    if (len) {
        b->vx = fxdiv(fxmul(dx, b->speed), len);
        b->vy = fxdiv(fxmul(dy, b->speed), len);
    }
}

int player_init(int shot)
{
    int i;
    Player *p = &player;

    if (anm_load(shot < MARISA_A ? "player00" : "player01", ANM_OFFSET_PLAYER))
        return -1;
    anm_set_script(&p->vm, SCRIPT_PLAYER_IDLE);
    p->x = REGION_W / 2;
    p->y = REGION_H - FX(64);
    p->shot = (s8)shot;
    p->speed = char_speed[shot][0];
    p->speed_focus = char_speed[shot][1];
    p->speed_diag = char_speed[shot][2];
    p->speed_diag_focus = char_speed[shot][3];
    p->levels = char_shot[shot];
    p->prev_vx = 0;
    p->state = PLAYER_SPAWNING;
    p->state_timer = 120;
    p->option_state = OPTION_HIDDEN;
    p->focus_timer = 0;
    anm_set_script(&p->option_vm[0], SCRIPT_OPTION_LEFT);
    anm_set_script(&p->option_vm[1], SCRIPT_OPTION_RIGHT);
    for (i = 0; i < MAX_PLAYER_BULLETS; i++)
        p->bullets[i].state = 0;
    p->shot_timer = -1;
    for (i = 0; i < MAX_PLAYER_LASERS; i++)
        p->laser_timer[i] = 0;
    p->respawn_timer = 8;
    p->grace = 0;
    p->homing_x = p->homing_y = FX(-999);
    p->bomb.active = 0;
    p->bomb_slow = 0;
    p->particle_timer = 0;
    for (i = 0; i < PLAYER_REGIONS; i++)
        p->damage[i].w = p->cancel[i].w = 0;
    return 0;
}

/* FireSingleBullet: >= 0 a bullet was fired (1 if it was the level's last entry); -1 not this entry,
   try the next on the same bullet; -2 none left */
static int fire(Player *p, PlayerBullet *b, int idx, int timer)
{
    ShtLevel *lv = p->levels;
    ShtEntry *e;

    while (player_power >= lv->next_power)
        lv++;
    e = &lv->entries[idx];
    if (e->kind == PB_LASER) {              /* a laser fires when its last has run its time */
        if (p->laser_timer[e->delay])
            goto none;
        p->laser_timer[e->delay] = e->fire_rate;
        b->laser = (s8)e->delay;
        b->ox = e->ox;
    } else if (timer % e->fire_rate != e->delay)
        goto none;
    anm_set_script(&b->vm, e->script);
    if (e->spawn == 0) {
        b->x = p->x;
        b->y = p->y;
    } else {
        b->x = p->option_x[e->spawn - 1];
        b->y = p->option_y[e->spawn - 1];
    }
    b->x += e->ox;
    b->y += e->oy;
    b->sx = e->sx;
    b->sy = e->sy;
    b->angle = e->angle;
    b->speed = e->speed;
    b->vx = e->vx;
    b->vy = e->vy;
    b->lifetime = 0;
    b->kind = e->kind;
    b->damage = (s16)e->damage;
    b->spawn = (s8)e->spawn;
    if (e->sfx >= 0)
        sound_play(e->sfx);
    return idx >= lv->n - 1;
none:
    return idx >= lv->n - 1 ? -2 : -1;
}

/* SpawnBullets: each free bullet takes the next entry that fires this frame */
static void spawn_bullets(Player *p, int timer)
{
    int idx = 0, i, r;
    PlayerBullet *b = p->bullets;

    for (i = 0; i < MAX_PLAYER_BULLETS; i++, b++) {
        if (b->state)
            continue;
    again:
        r = fire(p, b, idx, timer);
        if (r >= 0) {
            b->vm.pos[0] = b->x;
            b->vm.pos[1] = b->y;
            b->state = 1;
        }
        if (r == -2 || r > 0)
            return;
        idx++;
        if (r == -1)
            goto again;
    }
}

#include "anmquick.h"     /* its own copy, beside the loop that calls it */

static void update_bullets(Player *p)
{
    int i;
    PlayerBullet *b = p->bullets;
    s32 hw, hh;

    for (i = 0; i < MAX_PLAYER_LASERS; i++)
        if (p->laser_timer[i])
            p->laser_timer[i]--;
    for (i = 0; i < MAX_PLAYER_BULLETS; i++, b++) {
        if (!b->state)
            continue;
        if (b->kind == PB_HOMING && b->state == 1) {
            if (p->homing_x > FX(-100) && b->lifetime < 40 && b->lifetime > 0)
                home(p, b);
            else if (b->speed < FX(10)) {
                b->speed += 21845;          /* 1 / 3 */
                set_speed(b, b->speed);
            }
        } else if (b->kind == PB_ACCELERATE && b->state == 1)
            b->vy -= 19661;                 /* 0.3 */
        else if (b->kind == PB_LASER) {     /* from its option to the top of the field */
            if (p->laser_timer[(int)b->laser] == 70 || p->laser_timer[(int)b->laser] == 1)
                b->vm.interrupt = 1;        /* fade out */
            b->x = p->option_x[b->spawn - 1] + b->ox;
            b->y = p->option_y[b->spawn - 1] / 2;
            b->vm.sy = b->y / 7;            /* the sprite is 14 tall */
            b->sy = b->y * 2;
        }
        b->vm.pos[0] = b->x += b->vx;
        b->vm.pos[1] = b->y += b->vy;
        if (b->kind != PB_LASER && b->vm.sprite) {
            hw = FX(b->vm.sprite->pw) / 2;
            hh = FX(b->vm.sprite->ph) / 2;
            if (b->x + hw < 0 || b->x - hw > REGION_W || b->y + hh < 0 || b->y - hh > REGION_H)
                b->state = 0;
        }
        if (!anm_run_quick(&b->vm) && !anm_run(&b->vm))
            b->state = 0;
        b->lifetime++;
    }
}

/* HandlePlayerInputs */
static void handle_inputs(Player *p)
{
    s32 vx = 0, vy = 0, ox = 0, oy = 0, t;
    int up = input_held & BTN_UP, down = input_held & BTN_DOWN;
    int left = input_held & BTN_LEFT, right = input_held & BTN_RIGHT;
    s32 lin, diag;

    p->focused = (input_held & BTN_FOCUS) != 0;
    lin = p->focused ? p->speed_focus : p->speed;
    diag = p->focused ? p->speed_diag_focus : p->speed_diag;
    /* the PC's direction choice: up wins over down; with up or down, right wins over left */
    if (up || down) {
        vy = up ? -lin : lin;
        if (right)
            vx = diag, vy = up ? -diag : diag;
        else if (left)
            vx = -diag, vy = up ? -diag : diag;
    } else if (right)
        vx = lin;
    else if (left)
        vx = -lin;

    if (vx < 0 && p->prev_vx >= 0)
        anm_set_script(&p->vm, SCRIPT_PLAYER_LEFT);
    else if (vx == 0 && p->prev_vx < 0)
        anm_set_script(&p->vm, SCRIPT_PLAYER_STOP_LEFT);
    if (vx > 0 && p->prev_vx <= 0)
        anm_set_script(&p->vm, SCRIPT_PLAYER_RIGHT);
    else if (vx == 0 && p->prev_vx > 0)
        anm_set_script(&p->vm, SCRIPT_PLAYER_STOP_RIGHT);
    p->prev_vx = vx;

    if (p->bomb_slow) {                     /* Master Spark: 0.3 */
        vx = fxmul(vx, 19661);
        vy = fxmul(vy, 19661);
    }
    p->x += vx;
    p->y += vy;
    if (p->x < MOVE_X0)
        p->x = MOVE_X0;
    else if (p->x > MOVE_X1)
        p->x = MOVE_X1;
    if (p->y < MOVE_Y0)
        p->y = MOVE_Y0;
    else if (p->y > MOVE_Y1)
        p->y = MOVE_Y1;
    p->hit_x0 = p->x - 81920;               /* 1.25 */
    p->hit_y0 = p->y - 81920;
    p->hit_x1 = p->x + 81920;
    p->hit_y1 = p->y + 81920;
    p->grab_x0 = p->x - FX(12);
    p->grab_y0 = p->y - FX(12);
    p->grab_x1 = p->x + FX(12);
    p->grab_y1 = p->y + FX(12);

    /* the options: 24 out to each side, drawing in to 8 and up 32 over FOCUS_DELAY frames of focus */
    if (player_power < LEVEL_1)
        p->option_state = OPTION_HIDDEN;
    else if (p->option_state == OPTION_HIDDEN)
        p->option_state = OPTION_UNFOCUSED;
    switch (p->option_state) {
    case OPTION_HIDDEN:
        p->focus_timer = 0;
        break;
    case OPTION_UNFOCUSED:
        ox = FX(24);
        p->focus_timer = 0;
        if (!p->focused)
            break;
        p->option_state = OPTION_FOCUSING;
        /* fall through */
    case OPTION_FOCUSING:
    focusing:
        t = ++p->focus_timer;
        oy = -FX(4) * t;                    /* (1 - t / 8) * 32 - 32 */
        ox = FX(24) - FX(t * t) / 4;        /* 24 - 16 (t / 8)^2 */
        if (t >= FOCUS_DELAY)
            p->option_state = OPTION_FOCUSED;
        if (p->focused)
            break;
        p->option_state = OPTION_UNFOCUSING;
        p->focus_timer = FOCUS_DELAY - p->focus_timer;
        goto unfocusing;
    case OPTION_FOCUSED:
        ox = FX(8);
        oy = -FX(32);
        p->focus_timer = 0;
        if (p->focused)
            break;
        p->option_state = OPTION_UNFOCUSING;
        /* fall through */
    case OPTION_UNFOCUSING:
    unfocusing:
        t = ++p->focus_timer;
        oy = FX(4) * t - FX(32);            /* 32 t / 8 - 32 */
        ox = FX(8) + FX(t * t) / 4;         /* 24 - 16 (1 - (t / 8)^2) */
        if (t >= FOCUS_DELAY)
            p->option_state = OPTION_UNFOCUSED;
        if (!p->focused)
            break;
        p->option_state = OPTION_FOCUSING;
        p->focus_timer = FOCUS_DELAY - p->focus_timer;
        goto focusing;
    }
    p->option_x[0] = p->x - ox;
    p->option_x[1] = p->x + ox;
    p->option_y[0] = p->option_y[1] = p->y + oy;

    if ((input_held & BTN_SHOOT) && !msg_active() && p->shot_timer < 0)
        p->shot_timer = 0;
}

void player_update(void)
{
    Player *p = &player;
    s32 f;
    int i;

    for (i = 0; i < PLAYER_REGIONS; i++)
        p->damage[i].w = p->cancel[i].w = 0;
    if (p->bomb.active)
        bomb_update(p);
    else if (!msg_active() && p->respawn_timer != 0 && player_bombs > 0 && (input_pressed & BTN_BOMB)) {
        /* a bomb; in the frames just after a hit (respawn_timer) it saves the life */
        player_bombs--;
        bombs_used++;
        p->bomb.active = 1;
        p->bomb.timer = 0;
        p->bomb.duration = 999;
        bomb_update(p);
        enemy_bomb_used();
        subrank_down(200);
    }
    if (p->state == PLAYER_DEAD) {
        if (p->respawn_timer) {
            /* the death-bomb window is these frames; then the loss (and power items, later) */
            if (--p->respawn_timer == 0) {
                full_power_index = 0;
                if (player_lives > 0) {
                    item_spawn(p->x, p->y, ITEM_POWER_BIG, ITEM_FROM_DEATH);
                    for (i = 0; i < 5; i++)
                        item_spawn(p->x, p->y, ITEM_POWER_SMALL, ITEM_FROM_DEATH);
                    player_power = player_power <= POWER_PER_LEVEL ? 0 : player_power - POWER_PER_LEVEL;
                } else {
                    for (i = 0; i < 5; i++)
                        item_spawn(p->x, p->y, ITEM_FULL_POWER, ITEM_FROM_DEATH);
                    player_power = 0;
                }
                subrank_down(1600);
            }
        } else {
            f = FX(p->state_timer) / 30;
            p->vm.sy = 3 * f + FX(1);
            p->vm.sx = FX(1) - f;
            p->vm.color = (u32)(255 - p->state_timer * 255 / 30) << 24 | 0xFFFFFF;
            p->vm.flags |= VM_ADDITIVE;
            p->prev_vx = 0;
            if (p->state_timer >= 30) {
                p->state = PLAYER_SPAWNING;
                p->x = REGION_W / 2;
                p->y = REGION_H - FX(64);
                p->state_timer = 0;
                p->vm.sx = p->vm.sy = FX(3);
                anm_set_script(&p->vm, SCRIPT_PLAYER_IDLE);
                if (player_lives <= 0)
                    player_out_of_lives = 1;    /* the continue menu: lives and bombs come from it */
                else {
                    player_lives--;
                    player_bombs = 3;
                    goto spawning;
                }
            }
        }
    } else if (p->state == PLAYER_SPAWNING) {
    spawning:
        p->grace = 90;
        f = FX(1) - FX(p->state_timer) / 30;        /* 1 - t / 30 */
        p->vm.sy = 2 * f + FX(1);
        p->vm.sx = FX(1) - f;
        p->vm.flags |= VM_ADDITIVE;
        p->vm.color = (u32)(p->state_timer * 255 / 30) << 24 | 0xFFFFFF;
        p->respawn_timer = 0;
        if (p->state_timer >= 30) {
            p->state = PLAYER_INVULNERABLE;
            p->vm.sx = p->vm.sy = FX(1);
            p->vm.color = 0xFFFFFFFF;
            p->vm.flags &= ~VM_ADDITIVE;
            p->state_timer = 240;
            p->respawn_timer = 6;
        }
    }
    if (p->grace) {
        p->grace--;
        bullets_despawn(1);
    }
    if (p->state == PLAYER_INVULNERABLE) {
        p->state_timer--;
        if (p->state_timer <= 0) {
            p->state = PLAYER_ALIVE;
            p->state_timer = 0;
            p->vm.flags &= ~VM_COLOR_ADD;
            p->vm.color = 0xFFFFFFFF;
        } else if (p->state_timer % 8 < 2) {
            p->vm.flags |= VM_COLOR_ADD;
            p->vm.color = 0xFF404040;
        } else {
            p->vm.flags &= ~VM_COLOR_ADD;
            p->vm.color = 0xFFFFFFFF;
        }
    } else
        p->state_timer++;
    if (p->state != PLAYER_DEAD && p->state != PLAYER_SPAWNING)
        handle_inputs(p);
    anm_run(&p->vm);
    update_bullets(p);
    if (p->option_state != OPTION_HIDDEN) {
        anm_run(&p->option_vm[0]);
        anm_run(&p->option_vm[1]);
    }
    p->homing_x = p->homing_y = FX(-999);
    /* UpdateFireBulletsTimer */
    if (p->shot_timer >= 0) {
        spawn_bullets(p, p->shot_timer);
        p->shot_timer++;
        if (p->shot_timer >= SHOT_TIMER_MAX || p->state == PLAYER_DEAD || p->state == PLAYER_SPAWNING)
            p->shot_timer = -1;
    }
}

void player_draw(void)
{
    Player *p = &player;
    PlayerBullet *b = p->bullets;
    int i;

    for (i = 0; i < MAX_PLAYER_BULLETS; i++, b++) {
        if (b->state != 1)
            continue;
        if (b->vm.autorotate)
            b->vm.rot[2] = (s32)(0x40000000u - (b->angle + 0x80000000u));
        b->vm.pos[0] = b->x + REGION_X;     /* the next update puts them back */
        b->vm.pos[1] = b->y + REGION_Y;
        b->vm.flags |= VM_SNAP_HALF;        /* no stipple: a flat 50% (37.5% and 62.5% on PC) */
        anm_draw_2d_rotated(&b->vm);
    }
    bomb_draw(p);
    p->vm.pos[0] = p->x + REGION_X;
    p->vm.pos[1] = p->y + REGION_Y;
    anm_draw_2d(&p->vm);
    if (p->option_state != OPTION_HIDDEN && (p->state == PLAYER_ALIVE || p->state == PLAYER_INVULNERABLE))
        for (i = 0; i < 2; i++) {
            p->option_vm[i].pos[0] = p->option_x[i] + REGION_X;
            p->option_vm[i].pos[1] = p->option_y[i] + REGION_Y;
            anm_draw_2d_rotated(&p->option_vm[i]);
        }
}

s32 player_angle_to(s32 x, s32 y)
{
    s32 dx = player.x - x, dy = player.y - y;

    if (!dx && !dy)
        return FX_HALF_PI;
    return fx_atan2(dy, dx);
}

static int overlap(s32 x, s32 y, s32 w, s32 h, s32 x0, s32 y0, s32 x1, s32 y1)
{
    w /= 2;
    h /= 2;
    return !(x0 > x + w || y0 > y + h || x1 < x - w || y1 < y - h);
}

void player_die(Player *p)
{
    enemy_spell_failed();
    effect_spawn(PARTICLE_FLASH, p->x, p->y, 1, 0xFF4040FF);     /* COLOR_NEON_BLUE */
    effect_spawn(PARTICLE_SPARK_GREEN, p->x, p->y, 16, 0xFFFFFFFF);
    p->state = PLAYER_DEAD;
    p->state_timer = 0;
    sound_play(SOUND_PICHUN);
    player_deaths++;
    p->laser_timer[0] = p->laser_timer[1] = 2;
}

/* the bullet's box (x, y) w x h touches a bomb's cancel region */
static int in_cancel(Player *p, s32 x, s32 y, s32 w, s32 h)
{
    Region *r = p->cancel;
    int i;

    for (i = 0; i < PLAYER_REGIONS; i++, r++)
        if (r->w && overlap(x, y, w, h, r->x - r->w / 2, r->y - r->h / 2, r->x + r->w / 2, r->y + r->h / 2))
            return 1;
    return 0;
}

/* ScoreGraze: since 1.02b a bomb's grazes score but are not counted */
static void score_graze(Player *p, s32 x, s32 y)
{
    if (!p->bomb.active && player_graze < 9999)
        player_graze++;
    effect_spawn(PARTICLE_SPARK_SMALL, x, y, 1, 0xFFFFFFFF);
    add_score(500);
    subrank_up(6);
    sound_play(SOUND_GRAZE);
}

int player_check_graze(s32 x, s32 y, s32 w, s32 h)
{
    Player *p = &player;

    if (in_cancel(p, x, y, w + FX(40), h + FX(40)))
        return 2;
    if (p->state == PLAYER_DEAD || p->state == PLAYER_SPAWNING)
        return 0;
    if (!overlap(x, y, w + FX(40), h + FX(40), p->hit_x0, p->hit_y0, p->hit_x1, p->hit_y1))
        return 0;
    score_graze(p, (p->x + x) / 2, (p->y + y) / 2);
    return 1;                           /* the sound comes with sounds */
}

int player_check_collision(s32 x, s32 y, s32 w, s32 h)
{
    Player *p = &player;

    if (in_cancel(p, x, y, w, h))
        return 2;
    if (!overlap(x, y, w, h, p->hit_x0, p->hit_y0, p->hit_x1, p->hit_y1))
        return 0;
    if (player_invincible)
        return 0;                       /* the shot passes through */
    if (p->state == PLAYER_ALIVE)
        player_die(p);
    return 1;
}

s32 player_damage_to_enemy(s32 x, s32 y, s32 w, s32 h, int *by_bomb)
{
    Player *p = &player;
    PlayerBullet *b = p->bullets;
    Region *r = p->damage;
    s32 damage = 0, ex0 = x - w / 2, ey0 = y - h / 2, ex1 = x + w / 2, ey1 = y + h / 2;
    int i;

    for (i = 0; i < MAX_PLAYER_BULLETS; i++, b++) {
        if (!b->state || (b->state != 1 && b->kind != PB_ACCELERATE))
            continue;
        if (!overlap(b->x, b->y, b->sx, b->sy, ex0, ey0, ex1, ey1))
            continue;
        if (!p->bomb.active)
            damage += b->damage;
        else                            /* shots do a third during a bomb */
            damage += b->damage / 3 ? b->damage / 3 : 1;
        if (b->kind == PB_ACCELERATE) {
            b->damage /= 4;
            if (!b->damage)
                b->damage = 1;
            /* Marisa's missiles grow as they burst: by their script, tiny to large */
            switch (b->vm.script_id) {
            case ANM_OFFSET_PLAYER + 65: b->sx = b->sy = FX(32); break;
            case ANM_OFFSET_PLAYER + 66: b->sx = b->sy = FX(42); break;
            case ANM_OFFSET_PLAYER + 67:
            case ANM_OFFSET_PLAYER + 68: b->sx = b->sy = FX(48); break;
            }
        }
        if (b->kind == PB_ACCELERATE && b->lifetime % 6 == 0)
            effect_spawn(PARTICLE_SPARK_RED, b->x, b->y, 1, 0xFFFFFFFF);
        if (b->kind == PB_LASER) {
            if (++p->particle_timer % 8 == 0)
                effect_spawn(PARTICLE_SPARK_RED, b->x, y, 1, 0xFFFFFFFF);
        } else {
            if (b->state == 1) {
                anm_set_script(&b->vm, b->vm.script_id + 32);   /* its hit animation */
                effect_spawn(PARTICLE_SPARK_RED, b->x, b->y, 1, 0xFFFFFFFF);
            }
            b->state = 2;
            b->vx /= 8;
            b->vy /= 8;
        }
    }
    for (i = 0; i < PLAYER_REGIONS; i++, r++) {
        if (r->w <= 0)
            continue;
        if (!overlap(r->x, r->y, r->w, r->h, ex0, ey0, ex1, ey1))
            continue;
        damage += r->damage;
        if (i < BOMB_PROJECTILES)
            p->bomb.dealt[i] += r->damage;
        if (++p->particle_timer % 4 == 0)
            effect_spawn(PARTICLE_BOMB_FLASH, x, y, 1, 0xFFFFFFFF);
        if (p->bomb.active)
            *by_bomb = 1;
    }
    return damage;
}

int player_laser_hit(s32 cx, s32 cy, s32 w, s32 h, s32 lx, s32 ly, s32 angle, int can_graze)
{
    Player *p = &player;
    s32 c, sn, rx, ry, px, py, hb = 81920;      /* the hitbox's half size, 1.25 */
    s32 x0 = cx - w / 2, y0 = cy - h / 2, x1 = cx + w / 2, y1 = cy + h / 2;

    fx_sincosmul(&c, &sn, angle, FX(1));
    rx = p->x - lx;
    ry = p->y - ly;
    px = fxmul(c, rx) + fxmul(sn, ry) + lx;     /* RotatePoint */
    py = fxmul(c, ry) - fxmul(sn, rx) + ly;
    if (!(px - hb > x1 || px + hb < x0 || py - hb > y1 || py + hb < y0)) {
        if (p->state != PLAYER_ALIVE || player_invincible)
            return 0;
        player_die(p);
        return 1;
    }
    if (!can_graze)
        return 0;
    if (px - hb > x1 + FX(48) || px + hb < x0 - FX(48) || py - hb > y1 + FX(48) || py + hb < y0 - FX(48))
        return 0;
    if (p->state == PLAYER_DEAD || p->state == PLAYER_SPAWNING)
        return 0;
    score_graze(p, p->x, p->y);
    return 2;
}
