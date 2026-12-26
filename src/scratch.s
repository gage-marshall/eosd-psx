/*
 * void on_stack(void (*fn)(void), u32 *top): call fn on another stack, ending at top (a multiple of 8).
 * For the scratchpad (1 KB at 0x1F800000, as fast as a register; main RAM has no data cache, so every
 * spill and frame of the C code costs less there). Interrupts never use the program's stack: the
 * monitor and the kernel switch to their own. The caller's sp and ra are kept in the stack's last 8
 * bytes; fn's stack starts below 16 bytes of argument room a callee may write above its sp.
 */
#include "regdef.h"
	.set	noreorder
	.text

	.globl	on_stack
	.ent	on_stack
on_stack:
	sw	sp, -8(a1)
	sw	ra, -4(a1)
	move	t0, a1
	jal	a0
	addiu	sp, t0, -32
	addiu	t0, sp, 32
	lw	ra, -4(t0)
	lw	sp, -8(t0)
	j	ra
	nop
	.end	on_stack
