/* Items: ItemManager.cpp in fixed point. */
#include "sound.h"
#include "item.h"
#include "anm.h"
#include "fx.h"
#include "gm.h"
#include "player.h"
#include "bullet.h"
#include "hud.h"

#define REGION_X    region_x    /* the game region's place: gm.c, moved by the screen shake */
#define REGION_Y    region_y
#define REGION_H    FX(448)
#define SCRIPT_ITEMS        0x215   /* ANM_SCRIPT_ITEMS_START: etama3's scripts after the bullets' */
#define SPRITE_ITEMS        0x200
#define SPRITE_INDICATORS   0x207
#define PIV_LINE            128
#define ITEM_SIZE           FX(16)

typedef struct {
    AnmVm vm;
    s32 x, y;
    s32 vx, vy;                 /* the start position too, for ITEM_FROM_DEATH (as the PC reuses it) */
    s32 tx, ty;                 /* where a death item flies to */
    s32 timer;
    s8 type, used, indicator_hidden, state;
} Item;

static Item items[MAX_ITEMS];
static int next_item;
int item_count;

static s32 power_score[31] = {
    10, 20, 30, 40, 50, 60, 70, 80, 90, 100, 200, 300, 400, 500, 600, 700, 800, 900,
    1000, 2000, 3000, 4000, 5000, 6000, 7000, 8000, 9000, 10000, 11000, 12000, 51200,
};
static s16 thresholds[11] = {8, 16, 32, 48, 64, 80, 96, 128, 999, 1, 0};

void items_init(void)
{
    int i;

    for (i = 0; i < MAX_ITEMS; i++)
        items[i].used = 0;
    next_item = 0;
    fx_dir8_init();
    item_count = 0;
}

static int pool_full;        /* a spawn found no free slot: the rest give up at once, until the next update */

void item_spawn(s32 x, s32 y, int type, int state)
{
    Item *it = &items[next_item];
    int i;

    if (type < 0 || type > ITEM_STAR || pool_full)
        return;
    for (i = 0; i < MAX_ITEMS; i++) {
        next_item++;
        if (it->used) {
            if (next_item >= MAX_ITEMS) {
                next_item = 0;
                it = &items[0];
            } else
                it++;
            continue;
        }
        if (next_item >= MAX_ITEMS)
            next_item = 0;
        it->used = 1;
        it->x = x;
        it->y = y;
        it->vx = 0;
        it->vy = -144179;               /* -2.2 */
        it->type = (s8)type;
        it->state = (s8)state;
        it->timer = 0;
        if (state == ITEM_FROM_DEATH) {
            it->tx = fx_rand(FX(288)) + FX(48);
            it->ty = fx_rand(FX(192)) - FX(64);
            it->vx = x;
            it->vy = y;
        }
        anm_set_script(&it->vm, SCRIPT_ITEMS + type);   /* cheaper than copying a ready one (uncached) */
        it->vm.color = 0xFFFFFFFF;
        it->indicator_hidden = 1;
        return;
    }
    pool_full = 1;
}

void items_magnet_all(void)
{
    int i;

    for (i = 0; i < MAX_ITEMS; i++)
        if (items[i].used)
            items[i].state = ITEM_MAGNETED;
}

static int power_level(void)
{
    int l = 0;

    while (player_power >= thresholds[l])
        l++;
    return l;
}

static void full_power(void)
{
    player_power = MAX_POWER;
    bullets_despawn(0);                 /* CancelAllBullets */
    hud_full_power();
}

static void power_up(Item *it, int amount, int reset_index)
{
    int before;
    s32 n;

    if (player_power >= MAX_POWER) {
        full_power_index += amount;
        if (full_power_index > 30)
            full_power_index = 30;
        n = power_score[full_power_index];
        add_score(n);
        hud_popup(it->x, it->y, n, n >= 12800 ? COLOR_POPUP_YELLOW : COLOR_POPUP_WHITE);
        return;
    }
    if (reset_index)
        full_power_index = 0;
    before = power_level();
    player_power += amount;
    if (player_power >= MAX_POWER)
        full_power();
    add_score(10);
    if (power_level() != before) {      /* a level gained */
        hud_popup(it->x, it->y, -1, COLOR_POPUP_BLUE);
        sound_play(SOUND_POWERUP);
    } else
        hud_popup(it->x, it->y, 10, COLOR_POPUP_WHITE);
}

static int grab(Item *it)               /* CalcItemBoxCollision */
{
    Player *p = &player;
    s32 h = ITEM_SIZE / 2;

    if (p->state != PLAYER_ALIVE && p->state != PLAYER_INVULNERABLE)
        return 0;
    return !(p->grab_x0 > it->x + h || p->grab_x1 < it->x - h || p->grab_y0 > it->y + h || p->grab_y1 < it->y - h);
}

static void collect(Item *it)
{
    s32 score;
    int y = (int)(it->y >> 16);

    switch (it->type) {
    case ITEM_POWER_SMALL:
        power_up(it, 1, 1);
        subrank_up(1);
        break;
    case ITEM_POINT:
        switch (difficulty) {
        case EASY:
        case NORMAL: score = y < PIV_LINE ? 100000 : 60000 - (y - PIV_LINE) * 100; break;
        case HARD: score = y < PIV_LINE ? 150000 : 100000 - (y - PIV_LINE) * 180; break;
        case LUNATIC: score = y < PIV_LINE ? 200000 : 150000 - (y - PIV_LINE) * 270; break;
        default: score = y < PIV_LINE ? 300000 : 200000 - (y - PIV_LINE) * 400; break;
        }
        add_score(score);
        hud_popup(it->x, it->y, score, y < PIV_LINE ? COLOR_POPUP_YELLOW : COLOR_POPUP_WHITE);
        point_items++;
        subrank_up(y < PIV_LINE ? 30 : 3);
        break;
    case ITEM_POWER_BIG:
        power_up(it, 8, 0);                 /* the PC leaves the full-power index alone here */
        break;
    case ITEM_BOMB:
        if (player_bombs < 8)
            player_bombs++;
        subrank_up(5);
        break;
    case ITEM_LIFE:
        if (player_lives < 8)
            player_lives++;
        subrank_up(200);
        sound_play(SOUND_EXTEND);
        break;
    case ITEM_FULL_POWER:
        if (player_power < MAX_POWER) {
            full_power();
            hud_popup(it->x, it->y, -1, COLOR_POPUP_BLUE);
            sound_play(SOUND_POWERUP);
        }
        player_power = MAX_POWER;
        add_score(1000);
        hud_popup(it->x, it->y, 1000, COLOR_POPUP_WHITE);
        break;
    case ITEM_STAR:
        score = player.bomb.active ? 100 : player_graze / 3 * 10 + 500;
        add_score(score);
        hud_popup(it->x, it->y, score, COLOR_POPUP_WHITE);
        break;
    }
}

/* (fx_dir8 lives here, beside items_update, its only caller: a loop and what it calls every pass must not
   share I-cache lines; tools/icache.py) */
/* 2^31 / sqrt(i 2^22) for i in 64..256: an inverse square root over [2^28, 2^30], interpolated */
static u32 rsq[193];

void fx_dir8_init(void)
{
    u32 i, n, r, b;

    for (i = 64; i <= 256; i++) {
        n = i << 22;                    /* sqrt of n, bit by bit */
        r = 0;
        for (b = 1u << 15; b; b >>= 1)
            if ((r + b) * (r + b) <= n)
                r += b;
        rsq[i - 64] = (u32)(0x80000000u / r);
    }
}

/* A speed-8 velocity along (dx, dy), as fx_sincosmul(fx_atan2(dy, dx), 8) without the angle: the vector
   scaled to 14 significant bits, its squared length brought to [2^28, 2^30) by an even shift, and the
   table's inverse square root. Within 0.002 pixels a frame of exact. */
void fx_dir8(s32 *vx, s32 *vy, s32 dx, s32 dy)
{
    s32 ex, ey, m, n = 0, sh = 11;
    u32 s, i, f, r;

    if (!dx && !dy) {
        *vx = 0;
        *vy = 8 << 16;
        return;
    }
    m = dx < 0 ? -dx : dx;
    if ((dy < 0 ? -dy : dy) > m)
        m = dy < 0 ? -dy : dy;
    while (m >= 1 << 14)
        m >>= 1, n++;
    while (m < 1 << 13)
        m <<= 1, n--;
    ex = n >= 0 ? dx >> n : dx << -n;
    ey = n >= 0 ? dy >> n : dy << -n;
    s = (u32)(ex * ex + ey * ey);       /* [2^26, 2^29) */
    if (s < 1u << 28)
        s <<= 2, sh = 10;
    i = (s >> 22) - 64;
    f = (s >> 14) & 255;
    r = (rsq[i] + (((s32)(rsq[i + 1] - rsq[i]) * (s32)f) >> 8)) >> 1;
    *vx = (ex * (s32)r) >> sh;
    *vy = (ey * (s32)r) >> sh;
}

void items_update(void)
{
    int acquired = 0;
    Item *it = items;
    int i;
    s32 f;

    pool_full = 0;

    item_count = 0;
    for (i = 0; i < MAX_ITEMS; i++, it++) {
        if (!it->used)
            continue;
        item_count++;
        if (it->state == ITEM_FROM_DEATH) {
            if (it->timer < 60) {
                f = FX(it->timer) / 60;
                it->x = fxmul(f, it->tx) + fxmul(it->vx, FX(1) - f);
                it->y = fxmul(f, it->ty) + fxmul(it->vy, FX(1) - f);
                goto check;
            } else if (it->timer == 60)
                it->vx = it->vy = 0;
        } else if (it->state == ITEM_MAGNETED || (player_power >= MAX_POWER && player.y < FX(PIV_LINE))) {
            fx_dir8(&it->vx, &it->vy, player.x - it->x, player.y - it->y);
            it->state = ITEM_MAGNETED;
        } else {
            it->vx = 0;
            if (it->vy < -144179)
                it->vy = -144179;
        }
        it->x += it->vx;
        it->y += it->vy;
        if (it->y >= REGION_H + ITEM_SIZE) {
            it->used = 0;
            subrank_down(3);
            continue;
        }
        if (it->vy < FX(3))
            it->vy += 1966;                 /* 0.03 */
        else
            it->vy = FX(3);
    check:
        if (grab(it)) {
            collect(it);
            it->used = 0;
            acquired = 1;
            continue;
        }
        it->timer++;
        anm_run(&it->vm);
    }
    if (acquired)
        sound_play(SOUND_ITEM_COLLECT);
}

void items_draw(void)
{
    Item *it = items;
    int i, alpha;

    for (i = 0; i < MAX_ITEMS; i++, it++) {
        if (!it->used)
            continue;
        it->vm.pos[0] = REGION_X + it->x;
        it->vm.pos[1] = REGION_Y + it->y;
        if (it->y < -ITEM_SIZE / 2) {
            /* above the top: an arrow at the edge, fading as the item climbs */
            it->vm.pos[1] = ITEM_SIZE / 2 + REGION_Y;
            if (it->indicator_hidden) {
                anm_set_sprite(&it->vm, SPRITE_INDICATORS + it->type);
                it->indicator_hidden = 0;
            }
            alpha = 255 - (int)((((ITEM_SIZE / 2 - it->y) >> 16) * 255) / 128);
            if (alpha < 0x40)
                alpha = 0x40;
            it->vm.color = (it->vm.color & 0xFFFFFF) | (u32)alpha << 24;
        } else if (!it->indicator_hidden) {
            anm_set_sprite(&it->vm, SPRITE_ITEMS + it->type);
            it->indicator_hidden = 1;
            it->vm.color = 0xFFFFFFFF;
        }
        anm_draw_fast(&it->vm);
    }
}
