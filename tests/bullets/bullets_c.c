/* The common case in C, the same algorithm as bullets_s.s: see main.c. */
#include "bullets.h"

#define XMAX    FX(384)
#define YMAX    FX(448)
#define GRAZE   FX(20)

void bullet_corners(Bullet *b)
{
    AnmSprite *s = b->spr;
    s32 a = 0x40000000 - b->angle, sn = isin14(a), cs = icos14(a), hwc, hws, hhc, hhs;
    int i;
    s32 dx[4], dy[4];

    hwc = (s->pw * 4 * cs) >> 14;           /* 16ths of a PSX pixel */
    hws = (s->pw * 4 * sn) >> 14;
    hhc = (s->ph * 4 * cs) >> 14;
    hhs = (s->ph * 4 * sn) >> 14;
    dx[0] = -hwc - hhs; dy[0] = -hhc + hws;
    dx[1] = hwc - hhs;  dy[1] = -hhc - hws;
    dx[2] = -hwc + hhs; dy[2] = hhc + hws;
    dx[3] = hwc + hhs;  dy[3] = hhc - hws;
    for (i = 0; i < 4; i++)
        b->off[i] = ((dy[i] + 8) >> 4) * 65536 + ((dx[i] + 8) >> 4);
}

static s32 iabs(s32 v)
{
    return v < 0 ? -v : v;
}

int bullets_update_c(Bullet *b, int n, Player *pl)
{
    int live = 0;
    s32 x, y, dx, dy;

    for (; n--; b++) {
        if (!b->state)
            continue;
        x = b->x += b->vx;
        y = b->y += b->vy;
        if (x + b->hw < 0 || x - b->hw > XMAX || y + b->hh < 0 || y - b->hh > YMAX) {
            b->state = 0;
            continue;
        }
        dx = iabs(x - pl->x);
        dy = iabs(y - pl->y);
        if (!(b->flags & BF_GRAZED)) {
            if (dx > b->g + GRAZE + pl->hw || dy > b->g + GRAZE + pl->hh)
                goto alive;
            b->flags |= BF_GRAZED;
            pl->graze++;
        }
        if (dx <= b->g + pl->hw && dy <= b->g + pl->hh) {
            b->state = 0;
            pl->hits++;
            continue;
        }
    alive:
        b->timer++;
        live++;
    }
    return live;
}

#define LINK(n, next)   ((u32)(n) << 24 | ((u32)(next) & 0x00FFFFFF))

u32 *bullets_pack_c(Bullet *b, Bullet *end, u32 *p, u32 **last)
{
    AnmSprite *s;
    u32 *t = 0;
    s32 c;

    for (; b < end; b++) {
        if (!b->state)
            continue;
        s = b->spr;
        c = ((b->y + FX(17)) >> 17) * 65536 + ((b->x + FX(33)) >> 17);    /* centre, rounded */
        t = p;
        if (!(b->flags & BF_ROTATE)) {
            p[0] = LINK(4, p + 5);
            p[1] = 0x66808080;
            p[2] = (u32)(c + s->off_rect);
            p[3] = s->tex_rect;
            p[4] = s->size_rect;
            p += 5;
        } else {
            p[0] = LINK(9, p + 10);
            p[1] = 0x2E808080;
            p[2] = (u32)(c + b->off[0]);
            p[3] = s->tex_rect;
            p[4] = (u32)(c + b->off[1]);
            p[5] = s->tex_q1;
            p[6] = (u32)(c + b->off[2]);
            p[7] = s->tex_q2;
            p[8] = (u32)(c + b->off[3]);
            p[9] = s->tex_q3;
            p += 10;
        }
    }
    *last = t;
    return p;
}
