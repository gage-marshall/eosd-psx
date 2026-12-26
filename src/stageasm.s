/*
 * The background's packet loop by hand (stage.c's emit, for objects whose quads are all white): for each
 * quad of one placed object, after the GTE has projected its corners, a gouraud textured quad node with
 * the fog's grey at each corner. Delay slots are filled by hand (noreorder); a load is not used by the
 * next instruction.
 */
#include "regdef.h"
	.set	noreorder
	.text

#define NEAR_Z		100

/*
 * u32 *stage_emit_s(EmitCtx *c, u32 *bp)
 * c: sxy, sz, uv (4 words a quad; the first's bit 31 set when drawn), rgb (the command's top byte),
 *    count, fogtab (by sz >> 5), lo_x, hi_x, lo_y, hi_y, then out: last tag written (0 if none), drawn;
 *    then far: a quad with every corner beyond it is the fog's colour, as is the field under it;
 *    then fogadd and fogadd_half (by sz >> 5, 0 for no fog pass): the fog's colour times its share,
 *    for opaque quads and half-transparent ones.
 * Each node is 13 words: tag (12 << 24 | the next node's address), then the quad. With a fog pass, each
 * is followed by a 10-word node: tag, blend mode 1 (added), then an untextured gouraud quad of the fog's
 * share at each corner. Returns the word after the last node.
 */
	.globl	stage_emit_s
	.ent	stage_emit_s
stage_emit_s:
	addiu	sp, sp, -48
	sw	s0, 0(sp)
	sw	s1, 4(sp)
	sw	s2, 8(sp)
	sw	s3, 12(sp)
	sw	s4, 16(sp)
	sw	s5, 20(sp)
	sw	s6, 24(sp)
	sw	s7, 28(sp)
	sw	fp, 32(sp)
	sw	a0, 36(sp)
	sw	ra, 40(sp)
	lw	ra, 48(a0)		/* far */
	lw	t0, 0(a0)		/* sxy */
	lw	t1, 4(a0)		/* sz */
	lw	t2, 8(a0)		/* uv */
	lw	t3, 12(a0)		/* rgb */
	lw	t4, 16(a0)		/* count */
	lw	t5, 20(a0)		/* fogtab */
	lw	a2, 24(a0)		/* lo_x */
	lw	a3, 28(a0)		/* hi_x */
	lw	t6, 32(a0)		/* lo_y */
	lw	t7, 36(a0)		/* hi_y */
	lw	fp, 40(a0)		/* last tag */
	blez	t4, done
	lw	v0, 44(a0)		/* drawn; a0 is free from here */

quad:
	lw	a0, 0(t2)		/* drawn at all? */
	lw	s0, 0(t1)		/* depths */
	bgez	a0, next
	lw	s1, 4(t1)
	lw	s2, 8(t1)
	lw	s3, 12(t1)
	sltiu	t8, s0, NEAR_Z		/* any corner behind the near plane: not drawn */
	sltiu	t9, s1, NEAR_Z
	or	t8, t8, t9
	sltiu	t9, s2, NEAR_Z
	or	t8, t8, t9
	sltiu	t9, s3, NEAR_Z
	or	t8, t8, t9
	bnez	t8, next
	sltu	t8, ra, s0		/* every corner beyond the far plane: not drawn */
	sltu	t9, ra, s1
	and	t8, t8, t9
	sltu	t9, ra, s2
	and	t8, t8, t9
	sltu	t9, ra, s3
	and	t8, t8, t9
	bnez	t8, next
	lw	s4, 0(t0)		/* screen positions, y << 16 | x */
	lw	s5, 4(t0)
	lw	s6, 8(t0)
	lw	s7, 12(t0)
	/* every corner below the field, or every one above it */
	sra	t8, s4, 16
	slt	t9, t7, t8		/* hi_y < y */
	sra	t8, s5, 16
	slt	v1, t7, t8
	and	t9, t9, v1
	sra	t8, s6, 16
	slt	v1, t7, t8
	and	t9, t9, v1
	sra	t8, s7, 16
	slt	v1, t7, t8
	and	t9, t9, v1
	bnez	t9, next
	sra	t8, s4, 16
	slt	t9, t8, t6		/* y < lo_y */
	sra	t8, s5, 16
	slt	v1, t8, t6
	and	t9, t9, v1
	sra	t8, s6, 16
	slt	v1, t8, t6
	and	t9, t9, v1
	sra	t8, s7, 16
	slt	v1, t8, t6
	and	t9, t9, v1
	bnez	t9, next
	/* every corner right of the field, or every one left of it */
	sll	t8, s4, 16
	sra	t8, t8, 16
	slt	t9, a3, t8		/* hi_x < x */
	sll	t8, s5, 16
	sra	t8, t8, 16
	slt	v1, a3, t8
	and	t9, t9, v1
	sll	t8, s6, 16
	sra	t8, t8, 16
	slt	v1, a3, t8
	and	t9, t9, v1
	sll	t8, s7, 16
	sra	t8, t8, 16
	slt	v1, a3, t8
	and	t9, t9, v1
	bnez	t9, next
	sll	t8, s4, 16
	sra	t8, t8, 16
	slt	t9, t8, a2		/* x < lo_x */
	sll	t8, s5, 16
	sra	t8, t8, 16
	slt	v1, t8, a2
	and	t9, t9, v1
	sll	t8, s6, 16
	sra	t8, t8, 16
	slt	v1, t8, a2
	and	t9, t9, v1
	sll	t8, s7, 16
	sra	t8, t8, 16
	slt	v1, t8, a2
	and	t9, t9, v1
	bnez	t9, next
	nop

	/* the node: tag, then colour | command, xy, uv for each corner */
	addiu	t8, a1, 52
	sll	t8, t8, 8
	srl	t8, t8, 8
	lui	t9, 0x0C00
	or	t8, t8, t9
	sw	t8, 0(a1)
	move	fp, a1
	srl	s0, s0, 5		/* fog by depth */
	sll	s0, s0, 2
	addu	s0, s0, t5
	lw	s0, 0(s0)
	srl	s1, s1, 5
	sll	s1, s1, 2
	addu	s1, s1, t5
	lw	s1, 0(s1)
	srl	s2, s2, 5
	sll	s2, s2, 2
	addu	s2, s2, t5
	lw	s2, 0(s2)
	srl	s3, s3, 5
	sll	s3, s3, 2
	addu	s3, s3, t5
	lw	s3, 0(s3)
	lw	t9, 0(t3)		/* the command */
	sw	s4, 8(a1)
	lui	t8, 0xFF00
	and	t9, t9, t8
	or	s0, s0, t9
	sw	s0, 4(a1)
	sll	a0, a0, 1		/* the drawn bit off */
	srl	a0, a0, 1
	sw	a0, 12(a1)
	lw	t8, 4(t2)
	sw	s1, 16(a1)
	sw	s5, 20(a1)
	sw	t8, 24(a1)
	lw	t8, 8(t2)
	sw	s2, 28(a1)
	sw	s6, 32(a1)
	sw	t8, 36(a1)
	lw	t8, 12(t2)
	sw	s3, 40(a1)
	sw	s7, 44(a1)
	sw	t8, 48(a1)
	addiu	a1, a1, 52
	addiu	v0, v0, 1

	/* the fog pass: the fog's share at each corner, added */
	lw	a0, 36(sp)		/* the context */
	lui	t8, 0x3E00
	beq	t9, t8, 1f		/* half-transparent: half the fog */
	lw	a0, 52(a0)		/* fogadd */
	b	2f
	nop
1:	lw	a0, 36(sp)
	nop
	lw	a0, 56(a0)		/* fogadd_half */
2:	beqz	a0, next
	lw	s0, 0(t1)		/* depths again */
	lw	s1, 4(t1)
	lw	s2, 8(t1)
	lw	s3, 12(t1)
	srl	s0, s0, 5
	sll	s0, s0, 2
	addu	s0, s0, a0
	lw	s0, 0(s0)
	srl	s1, s1, 5
	sll	s1, s1, 2
	addu	s1, s1, a0
	lw	s1, 0(s1)
	srl	s2, s2, 5
	sll	s2, s2, 2
	addu	s2, s2, a0
	lw	s2, 0(s2)
	srl	s3, s3, 5
	sll	s3, s3, 2
	addu	s3, s3, a0
	lw	s3, 0(s3)
	addiu	t8, a1, 40		/* tag: 9 words, then the next node */
	sll	t8, t8, 8
	srl	t8, t8, 8
	lui	t9, 0x0900
	or	t8, t8, t9
	sw	t8, 0(a1)
	move	fp, a1
	lui	t8, 0xE100		/* blend mode 1 (added), dither, draw to the display area */
	ori	t8, t8, 0x0620
	sw	t8, 4(a1)
	lui	t8, 0x3A00		/* gouraud quad, semi-transparent */
	or	s0, s0, t8
	sw	s0, 8(a1)
	sw	s4, 12(a1)
	sw	s1, 16(a1)
	sw	s5, 20(a1)
	sw	s2, 24(a1)
	sw	s6, 28(a1)
	sw	s3, 32(a1)
	sw	s7, 36(a1)
	addiu	a1, a1, 40

next:
	addiu	t4, t4, -1
	addiu	t0, t0, 16
	addiu	t1, t1, 16
	addiu	t2, t2, 16
	bgtz	t4, quad
	addiu	t3, t3, 4

done:
	lw	a0, 36(sp)
	nop
	sw	fp, 40(a0)
	sw	v0, 44(a0)
	move	v0, a1
	lw	s0, 0(sp)
	lw	s1, 4(sp)
	lw	s2, 8(sp)
	lw	s3, 12(sp)
	lw	s4, 16(sp)
	lw	s5, 20(sp)
	lw	s6, 24(sp)
	lw	s7, 28(sp)
	lw	fp, 32(sp)
	lw	ra, 40(sp)
	nop
	j	ra
	addiu	sp, sp, 48
	.end	stage_emit_s
