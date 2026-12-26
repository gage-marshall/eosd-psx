/*
 * The four bombs: BombData.cpp from the decomp, in fixed point. Each frame a bomb's Calc places the
 * player's damage regions (which hurt enemies, in player_damage_to_enemy) and cancel regions (which
 * turn enemy bullets into star items, in the graze and collision checks), and keeps the player
 * invulnerable; its Draw darkens the playfield and draws the bomb's sprites.
 * Not yet: the bomb's name and portrait (the HUD).
 */
#include "sound.h"
#include "game.h"
#include "gm.h"
#include "player.h"
#include "fx.h"
#include "item.h"
#include "effect.h"
#include "banner.h"

#define REGION_X    region_x    /* the game region's place: gm.c, moved by the screen shake */
#define REGION_Y    region_y
#define REGION_W    FX(384)
#define REGION_H    FX(448)

/* AnmIdx.hpp */
#define SCRIPT_STARDUST_REVERIE (ANM_OFFSET_PLAYER + 5)     /* 3: blue, green, red */
#define SCRIPT_MASTER_SPARK     (ANM_OFFSET_PLAYER + 8)     /* 4 */
#define SCRIPT_FANTASY_SEAL     (ANM_OFFSET_PLAYER + 133)   /* 4 an orb */
#define SCRIPT_EVIL_SEAL        (ANM_OFFSET_PLAYER + 137)   /* 4: left, up, right, down */

#define COLOR_NEON_BLUE 0xFF4040FF

static void set_region(Region *r, s32 x, s32 y, s32 w, s32 h, s32 damage)
{
    r->x = x;
    r->y = y;
    r->w = w;
    r->h = h;
    r->damage = damage;
}

/* every bomb's first frame: the items come, the player stays safe for t frames */
static void start(Player *p, s32 duration, s32 t)
{
    items_magnet_all();
    p->bomb.duration = duration;
    p->state_timer = t;
    sound_play(SOUND_SPELLCARD);       /* ShowBombNamePortrait */
    banner_bomb(p->shot, p->shot == REIMU_A || p->shot == MARISA_B ? 0x4A1 : 0x4A3);
}

static int finished(Player *p)
{
    if (p->bomb.timer < p->bomb.duration)
        return 0;
    p->bomb.active = 0;
    banner_end_bomb();                  /* EndPlayerSpellcard */
    p->bomb_slow = 0;
    return 1;
}

static void reimu_a(Player *p)              /* Fantasy Seal */
{
    Bomb *b = &p->bomb;
    s32 px, py, dx, dy, len, a;
    int i, j;

    if (b->timer == 0) {
        start(p, 300, 360);
        for (i = 0; i < BOMB_PROJECTILES; i++)
            b->state[i] = 0;
        effect_spawn(PARTICLE_FLASH, p->x, p->y, 1, COLOR_NEON_BLUE);
        set_region(&p->cancel[8], p->x, p->y, FX(256), FX(256), 0);
    }
    if (b->timer >= 60 && b->timer < 180 && b->timer % 16 == 0) {
        i = (b->timer - 60) / 16;
        if (i != 0) {
            b->state[i] = 1;
            b->custom[i] = FX(4);
            b->x[i] = p->x;
            b->y[i] = p->y;
            a = fx_rand(FX_2PI) - FX_PI;
            fx_sincosmul(&b->vx[i], &b->vy[i], a, b->custom[i]);
            b->dealt[i] = 0;
            for (j = 0; j < 4; j++)
                anm_set_script(&b->vms[i * 4 + j], SCRIPT_FANTASY_SEAL + j);
            sound_play(SOUND_FANTASY_SEAL_START);
        }
    }
    p->state = PLAYER_INVULNERABLE;
    for (i = 0; i < BOMB_PROJECTILES; i++) {
        if (b->state[i] == 0)
            continue;
        if (b->state[i] == 1) {
            if (p->homing_x > -FX(100)) {
                px = p->homing_x;
                py = p->homing_y;
            } else {
                px = p->x;
                py = p->y;
            }
            dx = px - b->x[i];
            dy = py - b->y[i];
            len = fxdiv(fx_length(dx, dy), b->custom[i] / 8);
            if (len < FX(1))
                len = FX(1);
            dx = fxdiv(dx, len) + b->vx[i];
            dy = fxdiv(dy, len) + b->vy[i];
            len = fx_length(dx, dy);
            b->custom[i] = len < FX(10) ? len : FX(10);
            if (b->custom[i] < FX(1))
                b->custom[i] = FX(1);
            if (len) {
                b->vx[i] = fxdiv(fxmul(dx, b->custom[i]), len);
                b->vy[i] = fxdiv(fxmul(dy, b->custom[i]), len);
            }
            set_region(&p->damage[i], b->x[i], b->y[i], FX(48), FX(48), 8);
            set_region(&p->cancel[i], b->x[i], b->y[i], FX(48), FX(48), 0);
            if (b->dealt[i] >= 100 || b->timer >= b->duration - 30) {
                effect_spawn(PARTICLE_SPARK_GREEN, b->x[i], b->y[i], 8, 0xFFFFFFFF);
                effect_spawn(PARTICLE_FLASH, b->x[i], b->y[i], 1, COLOR_NEON_BLUE);
                b->state[i] = 2;
                for (j = 0; j < 4; j++)
                    b->vms[i * 4 + j].interrupt = 1;
                p->damage[i].w = p->damage[i].h = FX(256);
                p->damage[i].damage = 200;
                p->cancel[i].w = p->cancel[i].h = FX(256);
                sound_play(SOUND_FANTASY_SEAL_ATTACK);
                game_shake(16, 8, 0);
            }
        } else if (++b->state[i] >= 30)
            b->state[i] = 0;
        b->x[i] += b->vx[i];
        b->y[i] += b->vy[i];
        for (j = 0; j < 4; j++)
            anm_run(&b->vms[i * 4 + j]);
    }
}

static void reimu_b(Player *p)              /* Evil-Sealing Circle */
{
    Bomb *b = &p->bomb;
    AnmVm *vm;
    int i;

    if (b->timer == 0) {
        start(p, 140, 200);
        for (i = 0; i < 4; i++)
            anm_set_script(&b->vms[i], SCRIPT_EVIL_SEAL + i);
        b->x[0] = b->x[2] = p->x;           /* the two columns through the player, */
        b->y[0] = b->y[2] = REGION_H / 2;
        b->x[1] = b->x[3] = REGION_W / 2;   /* and the two rows */
        b->y[1] = b->y[3] = p->y;
        sound_play(SOUND_CHARGE_2);
        game_shake(60, 2, 6);
    } else {
        if (b->timer == 60)
            game_shake(80, 20, 0);
        p->cancel[0].w = p->cancel[2].w = FX(62);
        p->cancel[0].h = p->cancel[2].h = REGION_H;
        p->cancel[1].w = p->cancel[3].w = REGION_W;
        p->cancel[1].h = p->cancel[3].h = FX(62);
        for (i = 0; i < 4; i++) {
            vm = &b->vms[i];
            anm_run(vm);
            if (b->timer & 1) {
                p->cancel[i].x = b->x[i] + vm->offset[0];
                p->cancel[i].y = b->y[i] + vm->offset[1];
                set_region(&p->damage[i], p->cancel[i].x, p->cancel[i].y, p->cancel[i].w, p->cancel[i].h, 8);
            }
        }
    }
    p->state = PLAYER_INVULNERABLE;
}

static void marisa_a(Player *p)             /* Stardust Reverie */
{
    Bomb *b = &p->bomb;
    int i;

    if (b->timer == 0) {
        start(p, 250, 300);
        for (i = 0; i < 8; i++) {
            anm_set_script(&b->vms[i], SCRIPT_STARDUST_REVERIE + i % 3);
            b->x[i] = p->x;
            b->y[i] = p->y;
            fx_sincosmul(&b->vx[i], &b->vy[i], i * FX_2PI / 8, FX(2));
        }
        sound_play(SOUND_CHARGE_2);
        game_shake(120, 4, 1);
    } else
        for (i = 0; i < 8; i++) {
            b->x[i] += b->vx[i];
            b->y[i] += b->vy[i];
            if (b->timer % 3) {
                set_region(&p->cancel[i], b->x[i], b->y[i], FX(128), FX(128), 0);
                set_region(&p->damage[i], b->x[i], b->y[i], FX(128), FX(128), 8);
            }
            anm_run(&b->vms[i]);
        }
    p->state = PLAYER_INVULNERABLE;
}

static void marisa_b(Player *p)             /* Master Spark */
{
    Bomb *b = &p->bomb;
    int i;

    if (b->timer == 0) {
        start(p, 300, 360);
        for (i = 0; i < 4; i++) {
            anm_set_script(&b->vms[i], SCRIPT_MASTER_SPARK + i);
            b->x[i] = p->x;
            b->y[i] = p->y;
        }
        sound_play(SOUND_MASTER_SPARK);
        p->bomb_slow = 1;
    } else {
        if (b->timer == 60)
            game_shake(60, 1, 7);
        else if (b->timer == 120)
            game_shake(200, 24, 0);
        if (b->timer % 4) {
            set_region(&p->cancel[0], REGION_W / 2, p->y / 2, REGION_W, p->y, 0);
            set_region(&p->damage[0], REGION_W / 2, p->y / 2, REGION_W, p->y, 12);
        }
        for (i = 0; i < 4; i++)
            anm_run(&b->vms[i]);
    }
    p->state = PLAYER_INVULNERABLE;
}

void bomb_update(Player *p)
{
    if (finished(p))
        return;
    switch (p->shot) {
    case REIMU_A: reimu_a(p); break;
    case REIMU_B: reimu_b(p); break;
    case MARISA_A: marisa_a(p); break;
    default: marisa_b(p); break;
    }
    p->bomb.timer++;
}

/* DarkenViewport: black at 176 of 255 over the playfield, ramped over the first and last 60 frames */
static void darken(Player *p)
{
    Bomb *b = &p->bomb;
    s32 level;

    if (b->timer < 60)
        level = b->timer * 176 / 60;
    else if (b->timer >= b->duration - 60)
        level = (b->duration - b->timer) * 176 / 60;
    else
        level = 176;
    if (level > 176)
        level = 176;
    if (level < 0)
        level = 0;
    anm_darken((int)level);
}

static void draw_at(AnmVm *vm, s32 x, s32 y, int rotated)
{
    vm->pos[0] = x + vm->offset[0] + REGION_X;
    vm->pos[1] = y + vm->offset[1] + REGION_Y;
    if (rotated)
        anm_draw_2d_rotated(vm);
    else
        anm_draw_2d(vm);
}

void bomb_draw(Player *p)
{
    Bomb *b = &p->bomb;
    AnmVm *vm;
    s32 x, y, a, cx, cy;
    int i, j;

    if (!b->active)
        return;
    darken(p);
    switch (p->shot) {
    case REIMU_A:
        for (i = 0; i < BOMB_PROJECTILES; i++)
            if (b->state[i])
                for (j = 0; j < 4; j++)
                    draw_at(&b->vms[i * 4 + j], b->x[i], b->y[i], 0);
        break;
    case REIMU_B:
        for (i = 0; i < 4; i++)
            draw_at(&b->vms[i], b->x[i], b->y[i], 1);
        break;
    case MARISA_A:                          /* each star three times: big, middling, small, trailing */
        for (i = 0; i < 8; i++) {
            vm = &b->vms[i];
            x = b->x[i] + REGION_X;
            y = b->y[i] + REGION_Y;
            vm->pos[0] = x;
            vm->pos[1] = y;
            vm->sx = vm->sy = 209715;       /* 3.2 */
            anm_draw_2d_rotated(vm);
            vm->pos[0] = x - b->vx[i] * 6 - FX(32);
            vm->pos[1] = y - b->vy[i] * 6 - FX(32);
            vm->sx = vm->sy = 144179;       /* 2.2 */
            anm_draw_2d_rotated(vm);
            vm->pos[0] = x - b->vx[i] * 10;
            vm->pos[1] = y - b->vy[i] * 10;
            vm->sx = vm->sy = FX(1);
            anm_draw_2d_rotated(vm);
        }
        break;
    default:                                /* the spark's four beams fan out from the player */
        for (i = 0; i < 4; i++) {
            vm = &b->vms[i];
            if (!vm->sprite)
                continue;
            a = FX_PI / 5 * i / 3 - FX_PI + 2 * FX_PI / 5;
            fx_sincosmul(&cx, &cy, a, fxmul((s32)vm->sprite->ph << 16, vm->sy) / 2);
            vm->pos[0] = p->x + cx + REGION_X;
            vm->pos[1] = p->y + cy + REGION_Y;
            vm->rot[2] = (s32)fx_ba(fx_reduce(FX_HALF_PI - a + FX_PI));
            anm_draw_2d_rotated(vm);
        }
        break;
    }
}
