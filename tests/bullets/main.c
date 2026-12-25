/*
 * bullets: what 640 enemy bullets cost, in the shape of the game's common case (BulletManager_OnUpdate's
 * fired state with no ex flags, and DrawBullet): move, bounds, graze or hit box against the player, then
 * draw: round bullets as sprites, rice bullets rotated to their heading as quads.
 *
 * The same algorithm twice, bullets_c.c and bullets_s.s: frames 0-299 run the C, then both run on one
 * copy of the field and must agree to the byte (bullets) and the word (packets), then frames 300-599
 * run the assembly. An emitter keeps the field full with rings. Prints the timings, then stops at a
 * break for a screenshot. Needs gen/anm/etama3.spt served by the host.
 */
#include "types.h"
#include "anm.h"
#include "bullets.h"

#define FRAMES      600
#define SWITCH      300

Bullet bullets[MAX_BULLETS];
Player player;
static Bullet copy[2][MAX_BULLETS];
static u32 packets[2][MAX_BULLETS * 10];

static void spawn_ring(int n, s32 speed, u32 angle0, int sprite, int rotate)
{
    int i;
    Bullet *b = bullets;
    u32 a;

    for (i = 0; i < n; i++) {
        while (b < bullets + MAX_BULLETS && b->state)
            b++;
        if (b == bullets + MAX_BULLETS)
            return;
        a = angle0 + (u32)i * (0xFFFFFFFFu / (u32)n);
        b->state = 1;
        b->x = FX(192);
        b->y = FX(140);
        b->angle = (s32)a;
        b->vx = (s32)(((speed >> 6) * icos14(a)) >> 8);       /* speed * cos, 16.16 */
        b->vy = (s32)(((speed >> 6) * isin14(a)) >> 8);
        b->spr = anm_sprites[sprite];
        b->hw = FX(b->spr->pw / 2);
        b->hh = FX(b->spr->ph / 2);
        b->g = FX(2);
        b->flags = (u8)(rotate ? BF_ROTATE : 0);
        b->timer = 0;
        if (rotate)
            bullet_corners(b);
    }
}

static void draw(Bullet *b, int n, int asm_)
{
    u32 *p, *q, *last;

    p = prim(1);
    p[0] = 0xE1000000 | anm_sprites[0x200 + 62]->tpage | 1 << 10;
    p = prim_open(MAX_BULLETS * 10);
    if (!p)
        return;
    q = asm_ ? bullets_pack_s(b, b + n, p, &last) : bullets_pack_c(b, b + n, p, &last);
    prim_close(p, last, q);
}

static int check(void)                  /* both versions on one copy of the field: 0 if they agree */
{
    Player pa, pb;
    u32 *e0, *e1, *t0, *t1, w0, w1;
    int la, lb, i, bad = 0, next = 0;
    u8 *x, *y;

    for (i = 0; i < MAX_BULLETS; i++)
        copy[0][i] = copy[1][i] = bullets[i];
    pa = pb = player;
    la = bullets_update_c(copy[0], MAX_BULLETS, &pa);
    lb = bullets_update_s(copy[1], MAX_BULLETS, &pb);
    x = (u8 *)copy[0];
    y = (u8 *)copy[1];
    for (i = 0; i < (int)sizeof copy[0]; i++)
        if (x[i] != y[i])
            bad++;
    if (la != lb || pa.graze != pb.graze || pa.hits != pb.hits || bad) {
        printf("bullets: update differs: alive %d vs %d, %d bytes\n", la, lb, bad);
        return 1;
    }
    e0 = bullets_pack_c(copy[0], copy[0] + MAX_BULLETS, packets[0], &t0);
    e1 = bullets_pack_s(copy[0], copy[0] + MAX_BULLETS, packets[1], &t1);
    if (e0 - packets[0] != e1 - packets[1] || t0 - packets[0] != t1 - packets[1]) {
        printf("bullets: packets differ in length: %d vs %d words\n", (int)(e0 - packets[0]),
               (int)(e1 - packets[1]));
        return 1;
    }
    for (i = 0; i < e0 - packets[0]; i++) {
        w0 = packets[0][i];
        w1 = packets[1][i];
        if (i == next) {                /* a tag: same size, each linked to its own next node */
            next = i + 1 + (int)(w0 >> 24);
            w0 -= (u32)(packets[0] + next) & 0xFFFFFF;
            w1 -= (u32)(packets[1] + next) & 0xFFFFFF;
        }
        if (w0 != w1) {
            printf("bullets: packet word %d differs: %x vs %x\n", i, (int)packets[0][i], (int)packets[1][i]);
            return 1;
        }
    }
    printf("bullets: C and assembly agree: %d bullets, %d packet words, graze %d\n", la,
           (int)(e0 - packets[0]), (int)pa.graze);
    return 0;
}

int main(void)
{
    int f, live = 0, k, m;
    u32 t0, t1, t2, sum[2][3], n[2], worst[2], cpu;
    u32 rot = 0;

    gpu_init();
    anm_init();
    if (anm_load("etama3", 0x200))
        return 1;
    player.x = FX(192);                 /* in the stream, so grazes and hits happen */
    player.y = FX(330);
    player.hw = player.hh = FX(2);
    for (m = 0; m < 2; m++) {
        sum[m][0] = sum[m][1] = sum[m][2] = n[m] = worst[m] = 0;
    }
    for (f = 0; f < FRAMES; f++) {
        m = f >= SWITCH;
        if (f == SWITCH && check())
            return 1;
        if (f % 3 == 0) {               /* rings of 32: rice (rotated) and balls in turn */
            k = (f / 3) & 1;
            spawn_ring(32, FX(1) + FX(f % 7) / 3, rot, 0x200 + (k ? 46 : 62) + (f / 6) % 8, k);
            rot += 0x03000000;
        }
        frame_begin(RGB(16, 12, 40));
        anm_frame_begin();
        t0 = HBLANKS();
        live = m ? bullets_update_s(bullets, MAX_BULLETS, &player) : bullets_update_c(bullets, MAX_BULLETS, &player);
        t1 = HBLANKS();
        draw(bullets, MAX_BULLETS, m);
        t2 = HBLANKS();
        frame_end();
        if (f % SWITCH >= 120) {        /* once the field is full */
            sum[m][0] += (t1 - t0) & 0xFFFF;
            sum[m][1] += (t2 - t1) & 0xFFFF;
            sum[m][2] += frame_gpu_lines;
            cpu = (t2 - t0) & 0xFFFF;
            if (cpu > worst[m])
                worst[m] = cpu;
            n[m]++;
        }
    }
    for (m = 0; m < 2; m++)
        printf("bullets: %s, %d frames of about %d bullets: update %d.%02d lines, draw %d.%02d, gpu %d (263 a frame); worst cpu %d\n",
               m ? "assembly" : "C", (int)n[m], live,
               (int)(sum[m][0] / n[m]), (int)(sum[m][0] * 100 / n[m] % 100),
               (int)(sum[m][1] / n[m]), (int)(sum[m][1] * 100 / n[m] % 100),
               (int)(sum[m][2] / n[m]), (int)worst[m]);
    printf("bullets: graze %d, hits %d\n", (int)player.graze, (int)player.hits);
    return 0;
}
