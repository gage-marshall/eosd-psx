/*
 * The common bullet by hand: moving it (bullets_move_s) and writing its draw command (bullets_pack_s).
 * Each does what the C in bullet.c does for the same bullet, and stops at the first bullet it cannot
 * finish, untouched, for the C to take in full. Offsets are those of Bullet, AnmVm and AnmSprite;
 * bullet.c checks them at start (bullets_asm_check). Delay slots are filled by hand (noreorder); a
 * load is not used by the next instruction.
 */
#include "regdef.h"
	.set	noreorder
	.text

#define B_SIZE		292
#define B_X		200
#define B_Y		204
#define B_VX		208
#define B_VY		212
#define B_TIMER		248
#define B_GW		268
#define B_GH		272
#define B_EXFLAGS	280
#define B_OOB		282
#define B_STATE		286
#define B_GRAZED	289
#define B_CROT		168		/* corners: rot, sx, sy, sprite, d[8] */
#define B_CSX		172
#define B_CSY		176
#define B_CSPR		180
#define B_CD		184
#define VM_ROT2		8
#define VM_SX		24
#define VM_SY		28
#define VM_COLOR	56
#define VM_IP		120
#define VM_SPRITE	124
#define VM_FLAGS	148
#define S_PW		4
#define S_PH		6
#define S_TPAGE		14
#define S_TEXRECT	20
#define S_SIZERECT	24
#define S_Q1		28
#define S_Q2		32
#define S_Q3		36
#define EX_MOVES	0xDF1

/*
 * Bullet *bullets_move_s(Bullet *b, Bullet *end, MoveCtx *m)
 * m: the player's hitbox x0, y0, x1, y1, then a count of bullets finished here (added to).
 * A fired bullet with no moving extras and no animation running, staying in the play area and clear
 * of the player's graze box (or hitbox, once grazed): moved, and its timer counted. Free slots are
 * passed over. Returns the first other bullet, or end.
 */
	.globl	bullets_move_s
	.ent	bullets_move_s
bullets_move_s:
	lw	t8, 0(a2)		/* hitbox */
	lw	t9, 4(a2)
	lw	a3, 8(a2)
	lw	v1, 12(a2)
	lw	v0, 16(a2)		/* finished here */
m_loop:
	sltu	t0, a0, a1
	beqz	t0, m_out
	nop
	lbu	t0, B_STATE(a0)
	li	t1, 1
	beqz	t0, m_next		/* free */
	nop
	bne	t0, t1, m_out		/* not fired */
	nop
	lhu	t0, B_EXFLAGS(a0)
	lw	t1, VM_IP(a0)
	andi	t0, t0, EX_MOVES
	or	t0, t0, t1
	bnez	t0, m_out		/* moving extras, or an animation running */
	lw	t2, VM_SPRITE(a0)
	nop
	beqz	t2, m_out
	nop
	lw	t3, B_X(a0)
	lw	t4, B_VX(a0)
	lw	t5, B_Y(a0)
	lw	t6, B_VY(a0)
	lh	t7, S_PW(t2)
	addu	t3, t3, t4		/* x, y moved: kept in registers until the bullet passes */
	lh	t4, S_PH(t2)
	addu	t5, t5, t6
	sll	t7, t7, 15		/* half the sprite's size, 16.16 */
	sll	t4, t4, 15
	addu	t0, t3, t7		/* off the left */
	bltz	t0, m_out
	subu	t0, t3, t7
	lui	t1, 384			/* off the right */
	slt	t0, t1, t0
	bnez	t0, m_out
	addu	t0, t5, t4		/* off the top */
	bltz	t0, m_out
	subu	t0, t5, t4
	lui	t1, 448			/* off the bottom */
	slt	t0, t1, t0
	bnez	t0, m_out
	nop
	lbu	t0, B_GRAZED(a0)
	lw	t1, B_GW(a0)
	lw	t2, B_GH(a0)
	bnez	t0, m_box		/* grazed already: the hitbox */
	lui	t0, 40
	addu	t1, t1, t0		/* the graze box: 40 more */
	addu	t2, t2, t0
m_box:
	sra	t1, t1, 1
	sra	t2, t2, 1
	addu	t0, t3, t1
	slt	t0, t0, t8		/* x + w < x0 */
	bnez	t0, m_clear
	addu	t0, t5, t2
	slt	t0, t0, t9		/* y + h < y0 */
	bnez	t0, m_clear
	subu	t0, t3, t1
	slt	t0, a3, t0		/* x1 < x - w */
	bnez	t0, m_clear
	subu	t0, t5, t2
	slt	t0, v1, t0		/* y1 < y - h */
	beqz	t0, m_out		/* near the player: the C's */
	nop
m_clear:
	lw	t0, B_TIMER(a0)
	sw	t3, B_X(a0)
	sw	t5, B_Y(a0)
	sh	zero, B_OOB(a0)
	addiu	t0, t0, 1
	sw	t0, B_TIMER(a0)
	addiu	v0, v0, 1
m_next:
	b	m_loop
	addiu	a0, a0, B_SIZE
m_out:
	sw	v0, 16(a2)
	j	ra
	move	v0, a0
	.end	bullets_move_s

/*
 * int bullets_pack_s(Bullet **list, int n, PackCtx *c)
 * c: p, the next free word (room enough for the lot); last, the last tag written; page, the list's
 * texture page bits; rx, ry, the game region's place (16.16) plus half a pixel, for rounding. A fired bullet, opaque, normal blend, centred, with a sprite: unturned and
 * unscaled, a rectangle (a page node first if its page is not the list's); otherwise a quad from its
 * kept corners, if they are its turn, scale and sprite's. Each its own node, tagged to the next word.
 * Returns how many it wrote, stopping at the first it cannot.
 */
	.globl	bullets_pack_s
	.ent	bullets_pack_s
bullets_pack_s:
	lw	t8, 0(a2)		/* p */
	lw	t9, 4(a2)		/* last */
	lw	a3, 8(a2)		/* page */
	move	v0, zero
p_loop:
	beq	v0, a1, p_out
	nop
	lw	v1, 0(a0)		/* the bullet */
	li	t1, 1
	lbu	t0, B_STATE(v1)
	lw	t2, VM_SPRITE(v1)
	bne	t0, t1, p_out		/* not fired */
	lw	t3, VM_COLOR(v1)
	beqz	t2, p_out
	lui	t0, 0xFF00
	sltu	t0, t3, t0
	bnez	t0, p_out		/* not opaque */
	lhu	t0, VM_FLAGS(v1)
	li	t1, 3
	andi	t0, t0, 0x30F		/* visible twice; not additive, colour-added or anchored */
	bne	t0, t1, p_out
	lw	t4, VM_ROT2(v1)
	lw	t5, VM_SX(v1)
	lw	t6, VM_SY(v1)
	lw	t3, B_X(v1)
	bnez	t4, p_quad
	lui	t0, 1
	bne	t5, t0, p_quad
	nop
	bne	t6, t0, p_quad
	nop
	/* a rectangle */
	lhu	t0, S_TPAGE(t2)
	lw	t5, B_Y(v1)
	beq	t0, a3, p_rect
	move	a3, t0
	addiu	t1, t8, 8		/* a page node: 1 word */
	sll	t1, t1, 8
	srl	t1, t1, 8
	lui	t6, 0x0100
	or	t1, t1, t6
	sw	t1, 0(t8)
	lui	t6, 0xE100
	ori	t6, t6, 0x0400		/* drawing to the display area allowed */
	or	t6, t6, a3
	sw	t6, 4(t8)
	move	t9, t8
	addiu	t8, t8, 8
p_rect:
	lh	t6, S_PW(t2)
	lh	t7, S_PH(t2)
	lw	t0, 12(a2)		/* + the region, + the rounding half (c->rx, c->ry) */
	nop
	addu	t3, t3, t0
	lw	t0, 16(a2)
	nop
	addu	t5, t5, t0
	sll	t6, t6, 15
	sll	t7, t7, 15
	subu	t3, t3, t6
	subu	t5, t5, t7
	sra	t3, t3, 17		/* to the nearest PC pixel, halved */
	sra	t5, t5, 17
	andi	t3, t3, 0xFFFF
	sll	t5, t5, 16
	or	t3, t3, t5
	addiu	t1, t8, 20		/* the node: 4 words */
	sll	t1, t1, 8
	srl	t1, t1, 8
	lui	t6, 0x0400
	or	t1, t1, t6
	lw	t6, S_TEXRECT(t2)
	lw	t7, S_SIZERECT(t2)
	sw	t1, 0(t8)
	lui	t1, 0x6680		/* textured rectangle, semi-transparent, modulated */
	ori	t1, t1, 0x8080
	sw	t1, 4(t8)
	sw	t3, 8(t8)
	sw	t6, 12(t8)
	sw	t7, 16(t8)
	move	t9, t8
	addiu	t8, t8, 20
	addiu	v0, v0, 1
	b	p_loop
	addiu	a0, a0, 4
p_quad:
	lw	t0, B_CROT(v1)		/* the kept corners: still this turn, scale and sprite? */
	lw	t1, B_CSX(v1)
	bne	t0, t4, p_out
	lw	t0, B_CSY(v1)
	bne	t1, t5, p_out
	lw	t1, B_CSPR(v1)
	bne	t0, t6, p_out
	nop
	bne	t1, t2, p_out
	lw	t5, B_Y(v1)
	lw	t0, 12(a2)		/* centre: the nearest PC pixel, in 16ths of a PSX one, + 8 */
	nop
	addu	t3, t3, t0
	lw	t0, 16(a2)
	nop
	addu	t5, t5, t0
	sra	t3, t3, 16
	sra	t5, t5, 16
	sll	t3, t3, 3
	sll	t5, t5, 3
	addiu	t3, t3, 8
	addiu	t5, t5, 8
	addiu	t1, t8, 40		/* the node: 9 words */
	sll	t1, t1, 8
	srl	t1, t1, 8
	lui	t0, 0x0900
	or	t1, t1, t0
	sw	t1, 0(t8)
	lui	t1, 0x2E80		/* textured quad, semi-transparent, modulated */
	ori	t1, t1, 0x8080
	sw	t1, 4(t8)
	lh	t0, B_CD+0(v1)		/* corner 0 */
	lh	t1, B_CD+2(v1)
	addu	t0, t3, t0
	addu	t1, t5, t1
	sra	t0, t0, 4
	sra	t1, t1, 4
	andi	t0, t0, 0xFFFF
	sll	t1, t1, 16
	or	t0, t0, t1
	sw	t0, 8(t8)
	lh	t0, B_CD+4(v1)		/* corner 1 */
	lh	t1, B_CD+6(v1)
	addu	t0, t3, t0
	addu	t1, t5, t1
	sra	t0, t0, 4
	sra	t1, t1, 4
	andi	t0, t0, 0xFFFF
	sll	t1, t1, 16
	or	t0, t0, t1
	sw	t0, 16(t8)
	lh	t0, B_CD+8(v1)		/* corner 2 */
	lh	t1, B_CD+10(v1)
	addu	t0, t3, t0
	addu	t1, t5, t1
	sra	t0, t0, 4
	sra	t1, t1, 4
	andi	t0, t0, 0xFFFF
	sll	t1, t1, 16
	or	t0, t0, t1
	sw	t0, 24(t8)
	lh	t0, B_CD+12(v1)		/* corner 3 */
	lh	t1, B_CD+14(v1)
	addu	t0, t3, t0
	addu	t1, t5, t1
	sra	t0, t0, 4
	sra	t1, t1, 4
	andi	t0, t0, 0xFFFF
	sll	t1, t1, 16
	or	t0, t0, t1
	sw	t0, 32(t8)
	lw	t0, S_TEXRECT(t2)	/* the texture words; the second carries the page */
	lw	t1, S_Q1(t2)
	lw	t4, S_Q2(t2)
	lw	t6, S_Q3(t2)
	sw	t0, 12(t8)
	sw	t1, 20(t8)
	sw	t4, 28(t8)
	sw	t6, 36(t8)
	lhu	a3, S_TPAGE(t2)
	move	t9, t8
	addiu	t8, t8, 40
	addiu	v0, v0, 1
	b	p_loop
	addiu	a0, a0, 4
p_out:
	sw	t8, 0(a2)
	sw	t9, 4(a2)
	j	ra
	sw	a3, 8(a2)
	.end	bullets_pack_s
