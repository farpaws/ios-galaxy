// Stage 2 test image for the Galaxy A7 (2018): Image header, entry, EL1 exception vectors.
// Position independent: linked at 0, runs wherever the bootloader loaded it (it was
// 0x80150000 on the real phone). The vector table is 0x800 aligned at link time, which
// holds at run time as long as the load address is 0x800 aligned (checked in C).
#ifndef STACK_TOP
#define STACK_TOP 0xC1000000
#endif
	.section .text.head, "ax"
	.globl	_start
_start:
	b	1f
	.long	0
	.quad	0x80000
	.quad	_end
	.quad	0x0a
	.quad	0, 0, 0
	.ascii	"ARM\x64"
	.long	0
1:	msr	daifset, #0xf
	msr	spsel, #1		// exceptions use SP_EL1 and so does the C code
	ldr	x4, =STACK_TOP
	mov	sp, x4
	bl	s2_main			// x0-x3: bootloader values, untouched
2:	wfe
	b	2b
	.ltorg

	.macro	ventry idx
	.balign	0x80
	stp	x0, x1, [sp, #-16]!
	mov	x0, #\idx
	b	exc_common
	.endm

	.section .text.vectors, "ax"
	.balign	0x800
	.globl	vectors
vectors:
	ventry 0
	ventry 1
	ventry 2
	ventry 3
	ventry 4
	ventry 5		// current EL, SP_ELx, IRQ is entry 5 (offset 0x280)
	ventry 6
	ventry 7
	ventry 8
	ventry 9
	ventry 10
	ventry 11
	ventry 12
	ventry 13
	ventry 14
	ventry 15

exc_common:
	sub	sp, sp, #0x90
	stp	x2, x3, [sp, #0x00]
	stp	x4, x5, [sp, #0x10]
	stp	x6, x7, [sp, #0x20]
	stp	x8, x9, [sp, #0x30]
	stp	x10, x11, [sp, #0x40]
	stp	x12, x13, [sp, #0x50]
	stp	x14, x15, [sp, #0x60]
	stp	x16, x17, [sp, #0x70]
	stp	x18, x30, [sp, #0x80]
	bl	exc_dispatch		// x0 = vector index; returns only for IRQs
	ldp	x2, x3, [sp, #0x00]
	ldp	x4, x5, [sp, #0x10]
	ldp	x6, x7, [sp, #0x20]
	ldp	x8, x9, [sp, #0x30]
	ldp	x10, x11, [sp, #0x40]
	ldp	x12, x13, [sp, #0x50]
	ldp	x14, x15, [sp, #0x60]
	ldp	x16, x17, [sp, #0x70]
	ldp	x18, x30, [sp, #0x80]
	add	sp, sp, #0x90
	ldp	x0, x1, [sp], #16
	eret
