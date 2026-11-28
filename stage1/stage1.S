// Stage 1 test stub for the Galaxy A7 (2018) SM-A750FN (Exynos 7885).
// A raw arm64 "Image" that does nothing except draw a test pattern into the
// framebuffer S-Boot leaves at 0xEC000000 (1080x2220, 32 bpp, stride 4320) and then
// loop forever with a 4-bit counter, so you can see that it is running.
// It touches no system registers and no hardware other than that framebuffer, uses no
// stack, and is position independent (S-Boot may load the Image at a randomised address).
//
// Build variants (as --defsym DISPLAY=0|1):
// Observed on a real A750FN: the SoC reset below powers the phone OFF (it does not reboot into
// recovery), so the moment the phone switches off is the heartbeat: ~20 s after the logo for
// "ping", ~20 s (3 s + 16 x 1 s) for "display". An instant power-off means the delay is too short.
//   DISPLAY=0 "ping":    no framebuffer or display access at all. Waits, then resets the
//                        SoC into recovery (PMU SYSIP_DAT0 = 0xFF, PMU SWRESET = 1, as the
//                        Samsung kernel's exynos-reboot does for "reboot recovery").
//                        If the phone lands in Lineage recovery by itself after a while, the
//                        stub ran. No need to see anything on screen.
//   DISPLAY=1 "display": draws the pattern below, kicks the DECON (the panel is command
//                        mode and only shows a new frame when a trigger is sent), updates
//                        the counter 16 times, then resets into recovery like "ping".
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
	msr	daifset, #0xf		// mask all exceptions
.if DISPLAY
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
	ldr	x25, =0x78000000	// about 3 s: pattern is in memory, no display register touched yet
3:	subs	x25, x25, #1
	b.ne	3b
	bl	decon_kick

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
	bl	decon_kick
	ldr	x25, =0x28000000	// about 1 s per counter step
1:	subs	x25, x25, #1
	b.ne	1b
	add	x20, x20, #1
	cmp	x20, #16
	b.ne	beat
.else
	ldr	x25, =0x300000000	// "ping": wait about 20 s (calibrated: 0x4000000 iterations took well under 1 s)
1:	subs	x25, x25, #1
	b.ne	1b
.endif

	// reset the SoC into recovery
	ldr	x0, =0x11C80810		// PMU SYSIP_DAT0: reboot reason
	mov	w1, #0xFF		// REBOOT_MODE_RECOVERY
	str	w1, [x0]
	ldr	x0, =0x11C80400		// PMU SWRESET
	mov	w1, #1
	str	w1, [x0]
	dsb	sy
2:	wfe
	b	2b

.if DISPLAY
// DECON_F (0x14860000): direct-on, latch shadow registers, unmask / fire the trigger.
// Register layout from the Samsung decon_8890 driver (GLOBAL_CONTROL 0x00 bits 0-1,
// SHADOW_REG_UPDATE_REQ 0x60 bit 31, HW_SW_TRIG_CONTROL 0x70 bit 5 mask, bit 8 sw trigger).
decon_kick:
	ldr	x9, =0x14860000
	ldr	w0, [x9, #0x00]
	orr	w0, w0, #3
	str	w0, [x9, #0x00]
	mov	w0, #0x80000000
	str	w0, [x9, #0x60]
	ldr	w0, [x9, #0x70]
	and	w0, w0, #0xFFFFFFDF
	orr	w0, w0, #0x100
	str	w0, [x9, #0x70]
	dsb	sy
	ret
.endif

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
