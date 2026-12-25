/* s32 fxmul(s32 a, s32 b): a * b in 16.16, through the 64-bit product (C here has no 64-bit type) */
#include "regdef.h"
	.set	noreorder
	.text

	.globl	fxmul
	.ent	fxmul
fxmul:
	mult	a0, a1
	mflo	t0
	mfhi	t1
	srl	t0, t0, 16
	sll	t1, t1, 16
	j	ra
	or	v0, t0, t1
	.end	fxmul
