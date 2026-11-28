	.section .text.head, "ax"
	.globl	_start
_start:
	b	1f			// code0: branch over the Image header
	.long	0			// code1
	.quad	0x80000			// text_offset
	.quad	_end			// image_size (linked at address 0, so _end is the size)
	.quad	0x0a			// flags: LE, 4K pages
	.quad	0, 0, 0
	.ascii	"ARM\x64"
	.long	0
1:	msr	daifset, #0xf
	ldr	x4, =0xC1000000		// stack in plain Linux RAM, 16-byte aligned
	mov	sp, x4
	bl	probe_main		// x0-x3 are still the bootloader's values
2:	wfe
	b	2b
	.ltorg
