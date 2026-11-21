// Stage 1 test stub for the Galaxy A7 (2018) SM-A750FN (Exynos 7885).
// A raw arm64 "Image" that does nothing except draw a test pattern into the
// framebuffer S-Boot leaves at 0xEC000000 (1080x2220, 32 bpp, stride 4320) and then
// loop forever with a 4-bit counter, so you can see that it is running.
// It touches no system registers and no hardware other than that framebuffer, uses no
// stack, and is position independent (S-Boot may load the Image at a randomised address).
//
// Pattern, top to bottom: 8 bands (words 0xFFFF0000, 0xFF00FF00, 0xFF0000FF, 0xFFFFFFFF,
// 0xFFFFFF00, 0xFF00FFFF, 0xFFFF00FF, 0xFF808080 = red, green, blue, white, yellow, cyan,
// magenta, gray if the format is XRGB8888), a 4 px black frame around the screen, and
// 4 squares at the bottom left showing a counter that goes up about once a second.

	.equ	FB_BASE,   0xEC000000
	.equ	STRIDE,    4320
	.equ	WIDTH,     1080
	.equ	HEIGHT,    2220
	.equ	BAND_H,    277

	.section .text
	.globl	_start
_start:
	b	start			// code0: branch over the Image header
	.long	0			// code1
	.quad	0x80000			// text_offset (same as the stock kernel)
	.quad	_end - _start		// image_size
	.quad	0x0a			// flags (same as the stock kernel: LE, 4K pages)
	.quad	0			// res2
	.quad	0			// res3
	.quad	0			// res4
	.ascii	"ARM\x64"		// magic
	.long	0			// res5

start:
	msr	daifset, #0xf		// mask all exceptions
	adr	x10, bands
	mov	x11, #0			// band index
	mov	x12, #0			// y
band_loop:
	ldr	w4, [x10, x11, lsl #2]
	mov	x0, #0
	mov	x1, x12
	mov	x2, #WIDTH
	mov	x3, #BAND_H
	bl	fill_rect
	add	x12, x12, #BAND_H
	add	x11, x11, #1
	cmp	x11, #8
	b.ne	band_loop

	// black frame, 4 px wide
	mov	w4, #0xFF000000
	mov	x0, #0
	mov	x1, #0
	mov	x2, #4
	mov	x3, #HEIGHT
	bl	fill_rect
	mov	w4, #0xFF000000
	mov	x0, #(WIDTH - 4)
	mov	x1, #0
	mov	x2, #4
	mov	x3, #HEIGHT
	bl	fill_rect
	mov	w4, #0xFF000000
	mov	x0, #0
	mov	x1, #0
	mov	x2, #WIDTH
	mov	x3, #4
	bl	fill_rect
	mov	w4, #0xFF000000
	mov	x0, #0
	mov	x1, #(HEIGHT - 4)
	mov	x2, #WIDTH
	mov	x3, #4
	bl	fill_rect

	mov	x20, #0			// counter
beat:
	mov	x21, #0			// bit index
bit_loop:
	lsr	x22, x20, x21
	mov	w23, #-1		// 0xFFFFFFFF
	mov	w24, #0xFF000000
	tst	x22, #1
	csel	w4, w23, w24, ne
	mov	x0, #40
	add	x0, x0, x21, lsl #6	// x = 40 + 64 * bit
	mov	x1, #2140
	mov	x2, #48
	mov	x3, #48
	bl	fill_rect
	add	x21, x21, #1
	cmp	x21, #4
	b.ne	bit_loop
	dsb	sy
	mov	x25, #0x400000
1:	subs	x25, x25, #1
	b.ne	1b
	add	x20, x20, #1
	b	beat

// fill_rect(x0 = x, x1 = y, x2 = width, x3 = height, w4 = color)
// x, width must be even (64-bit stores, MMU off => stores must stay aligned).
// Clobbers x4-x9.
fill_rect:
	ldr	x9, =FB_BASE
	mov	x5, #STRIDE
	madd	x6, x1, x5, x9
	add	x6, x6, x0, lsl #2
	orr	x4, x4, x4, lsl #32
	lsr	x2, x2, #1
1:	mov	x7, x6
	mov	x8, x2
2:	str	x4, [x7], #8
	subs	x8, x8, #1
	b.ne	2b
	add	x6, x6, x5
	subs	x3, x3, #1
	b.ne	1b
	ret

	.align	2
bands:
	.long	0xFFFF0000, 0xFF00FF00, 0xFF0000FF, 0xFFFFFFFF
	.long	0xFFFFFF00, 0xFF00FFFF, 0xFFFF00FF, 0xFF808080

	.ltorg
	.align	3
_end:
