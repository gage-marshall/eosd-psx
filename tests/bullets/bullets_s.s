/*
 * The bullet common case by hand: the same algorithm as bullets_c.c, word for word the same results
 * (main.c checks). Offsets are those of Bullet (56 bytes), Player and AnmSprite in the headers.
 * Delay slots are filled by hand (noreorder); a load is not used by the next instruction.
 */
#include "regdef.h"
	.set	noreorder
	.text

/* int bullets_update_s(Bullet *b, int n, Player *pl) */
	.globl	bullets_update_s
	.ent	bullets_update_s
bullets_update_s:
	lw	t8, 0(a2)		/* player centre x, y; half size */
	lw	t9, 4(a2)
	lw	a3, 8(a2)
	lw	v1, 12(a2)
	move	v0, zero		/* bullets alive */
	lui	t7, 384			/* right and bottom of the field, 16.16 */
	blez	a1, u_done
	lui	t6, 448
u_loop:
	lbu	t0, 54(a0)		/* state */
	lw	t1, 0(a0)		/* x */
	beqz	t0, u_next
	lw	t2, 4(a0)		/* y */
	lw	t3, 8(a0)		/* vx */
	lw	t4, 12(a0)		/* vy */
	lw	t5, 24(a0)		/* half width */
	addu	t1, t1, t3
	lw	t3, 28(a0)		/* half height */
	addu	t2, t2, t4
	sw	t1, 0(a0)
	sw	t2, 4(a0)
	addu	t0, t1, t5		/* off the left */
	bltz	t0, u_kill
	subu	t0, t1, t5
	slt	t0, t7, t0		/* off the right */
	bnez	t0, u_kill
	addu	t0, t2, t3
	bltz	t0, u_kill		/* off the top */
	subu	t0, t2, t3
	slt	t0, t6, t0		/* off the bottom */
	bnez	t0, u_kill
	subu	t1, t1, t8		/* dx, dy from the player, made absolute */
	sra	t0, t1, 31
	xor	t1, t1, t0
	subu	t1, t1, t0
	subu	t2, t2, t9
	sra	t0, t2, 31
	xor	t2, t2, t0
	subu	t2, t2, t0
	lw	t5, 32(a0)		/* half hit size */
	lbu	t4, 55(a0)		/* flags */
	addu	t3, t5, a3		/* reach in x */
	andi	t0, t4, 1		/* grazed already: straight to the hit test */
	bnez	t0, u_hit
	addu	t5, t5, v1		/* reach in y */
	lui	t0, 20			/* graze: 20 pixels more reach */
	addu	t0, t0, t3
	slt	t0, t0, t1
	bnez	t0, u_alive
	lui	t0, 20
	addu	t0, t0, t5
	slt	t0, t0, t2
	bnez	t0, u_alive
	ori	t4, t4, 1
	sb	t4, 55(a0)		/* grazed */
	lw	t0, 16(a2)
	nop
	addiu	t0, t0, 1
	sw	t0, 16(a2)
u_hit:
	slt	t0, t3, t1
	bnez	t0, u_alive
	slt	t0, t5, t2
	bnez	t0, u_alive
	nop
	sb	zero, 54(a0)		/* hit: the bullet goes */
	lw	t0, 20(a2)
	nop
	addiu	t0, t0, 1
	b	u_next
	sw	t0, 20(a2)
u_kill:
	b	u_next
	sb	zero, 54(a0)
u_alive:
	lhu	t0, 52(a0)		/* timer */
	addiu	v0, v0, 1
	addiu	t0, t0, 1
	sh	t0, 52(a0)
u_next:
	addiu	a1, a1, -1
	bnez	a1, u_loop
	addiu	a0, a0, 56
u_done:
	j	ra
	nop
	.end	bullets_update_s

/* u32 *bullets_pack_s(Bullet *b, Bullet *end, u32 *p, u32 **last): each bullet its own list node */
	.globl	bullets_pack_s
	.ent	bullets_pack_s
bullets_pack_s:
	move	v1, zero		/* the last tag written */
	lui	t8, 0x6680		/* textured rectangle, semi-transparent, neutral colour */
	ori	t8, t8, 0x8080
	lui	t7, 0x2E80		/* textured quad, the same */
	ori	t7, t7, 0x8080
	lui	t6, 33			/* + 32 (the field), + 1 (rounding), in 16.16 */
	lui	t5, 17			/* + 16, + 1 */
p_loop:
	sltu	t0, a0, a1
	beqz	t0, p_done
	nop
	lbu	t0, 54(a0)		/* state */
	lw	t1, 0(a0)		/* x */
	beqz	t0, p_next
	lw	t2, 4(a0)		/* y */
	lw	t3, 20(a0)		/* sprite */
	addu	t1, t1, t6
	sra	t1, t1, 17
	addu	t2, t2, t5
	sra	t2, t2, 17
	sll	t2, t2, 16
	lbu	t4, 55(a0)		/* flags */
	addu	t1, t1, t2		/* centre, as an XY word */
	andi	t4, t4, 2
	bnez	t4, p_quad
	move	v1, a2			/* this node's tag */
	lw	t0, 40(t3)		/* rectangle: offset, texture word, size */
	lw	t2, 20(t3)
	lw	t4, 24(t3)
	addu	t0, t0, t1
	sw	t8, 4(a2)
	sw	t0, 8(a2)
	sw	t2, 12(a2)
	sw	t4, 16(a2)
	addiu	a2, a2, 20
	sll	t0, a2, 8		/* tag: 4 words, linked to the next node */
	srl	t0, t0, 8
	lui	t2, 0x0400
	or	t0, t0, t2
	b	p_next
	sw	t0, 0(v1)
p_quad:
	lw	t0, 36(a0)		/* corner offsets */
	lw	t2, 40(a0)
	lw	t4, 44(a0)
	addu	t0, t0, t1
	sw	t7, 4(a2)
	sw	t0, 8(a2)
	lw	t0, 48(a0)
	addu	t2, t2, t1
	addu	t4, t4, t1
	addu	t0, t0, t1
	sw	t2, 16(a2)
	sw	t4, 24(a2)
	sw	t0, 32(a2)
	lw	t0, 20(t3)		/* texture words */
	lw	t2, 28(t3)
	lw	t4, 32(t3)
	sw	t0, 12(a2)
	lw	t0, 36(t3)
	sw	t2, 20(a2)
	sw	t4, 28(a2)
	sw	t0, 36(a2)
	addiu	a2, a2, 40
	sll	t0, a2, 8		/* tag: 9 words, linked to the next node */
	srl	t0, t0, 8
	lui	t2, 0x0900
	or	t0, t0, t2
	sw	t0, 0(v1)
p_next:
	b	p_loop
	addiu	a0, a0, 56
p_done:
	sw	v1, 0(a3)
	j	ra
	move	v0, a2
	.end	bullets_pack_s
