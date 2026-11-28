/* Stage 1 "probe" for the Galaxy A7 (2018) SM-A750FN: prints what S-Boot leaves behind
 * (exception level, MMU/cache state, GIC, eMMC controller, display, timer) on the screen,
 * one line at a time, so a photo of the screen is the log. Freestanding, position
 * independent (tiny code model), no globals. Reads are ordered so that a hang shows up as
 * the last visible line: a "READ ..." line is printed before each hardware block.
 * After about 2 minutes the SoC is reset, which powers the phone off (observed). */
typedef unsigned long u64;
typedef unsigned int u32;
typedef unsigned char u8;

#include "font.h"

#define W 1080
#define H 2220
#define SCALE 3
#define CELL_W 18
#define CELL_H 28

#ifdef HOST
extern u32 *host_fb;
#define FB host_fb
#else
#define FB ((volatile u32 *)0xEC000000UL)
#endif

struct con { u32 x, y; };

static void fill(u32 x, u32 y, u32 w, u32 h, u32 c)
{
	for (u32 j = 0; j < h; j++)
		for (u32 i = 0; i < w; i++)
			FB[(y + j) * W + x + i] = c;
}

static u32 glyph_index(char ch)
{
	u32 i = 0;
	for (; font_chars[i]; i++)
		if (font_chars[i] == ch)
			return i;
	return 0;
}

static void put_glyph(u32 x, u32 y, char ch, u32 fg)
{
	u32 g = glyph_index(ch);
	for (u32 r = 0; r < 7; r++)
		for (u32 b = 0; b < 5; b++)
			if (font_rows[g][r] & (0x10 >> b))
				fill(x + b * SCALE, y + r * SCALE, SCALE, SCALE, fg);
}

static void puts_(struct con *c, const char *s)
{
	for (; *s; s++) {
		if (c->x + CELL_W > W - 20) { c->x = 40; c->y += CELL_H; }
		put_glyph(c->x, c->y, *s, 0xFFFFFFFF);
		c->x += CELL_W;
	}
}

static void puthex(struct con *c, u64 v, u32 digits)
{
	char s[17];
	for (u32 i = 0; i < digits; i++)
		s[i] = "0123456789ABCDEF"[(v >> ((digits - 1 - i) * 4)) & 0xF];
	s[digits] = 0;
	puts_(c, s);
}

#ifdef HOST
static void decon_kick(void) {}
static u32 rd(u64 a) { return (u32)(a * 2654435761u); }
#define SYSREG(dst, name) ((dst) = 0x1234)
#else
static void decon_kick(void)
{
	volatile u32 *d = (volatile u32 *)0x14860000UL;
	d[0] |= 3;
	d[0x60 / 4] = 0x80000000u;
	u32 t = d[0x70 / 4];
	t &= ~0x20u;
	t |= 0x100u;
	d[0x70 / 4] = t;
	__asm__ volatile("dsb sy" ::: "memory");
}
static u32 rd(u64 a) { return *(volatile u32 *)a; }
#define SYSREG(dst, name) __asm__ volatile("mrs %0, " name : "=r"(dst))
#endif

static void delay(u64 n)
{
#ifndef HOST
	__asm__ volatile("1: subs %0, %0, #1\n\tb.ne 1b" : "+r"(n) : : "cc");
#else
	(void)n;
#endif
}

/* about one second per 0x28000000 iterations (calibrated on the phone) */
#define ONE_SECOND 0x28000000UL

static void nl(struct con *c) { c->x = 40; c->y += CELL_H; decon_kick(); }
static void line(struct con *c, const char *s) { puts_(c, s); nl(c); }
static void kv(struct con *c, const char *k, u64 v, u32 digits)
{
	puts_(c, k);
	while (c->x < 40 + 16 * CELL_W)
		c->x += CELL_W;
	puts_(c, "= ");
	puthex(c, v, digits);
	nl(c);
}

void probe_main(u64 x0, u64 x1, u64 x2, u64 x3)
{
	struct con c = { 40, 60 };
	u64 v, el;

	/* snapshot the display controller before our first kick changes it */
	u32 dec_glob = rd(0x14860000UL), dec_shadow = rd(0x14860060UL), dec_trig = rd(0x14860070UL);
	u32 dec_win0 = rd(0x14860130UL), dec_ws = rd(0x14860134UL), dec_we = rd(0x14860138UL);

	fill(0, 0, W, H, 0xFF000000);
	line(&c, "A750FN PROBE 1");
	line(&c, "");

	SYSREG(el, "CurrentEL");
	kv(&c, "CURRENTEL", el >> 2, 1);
	SYSREG(v, "midr_el1");
	kv(&c, "MIDR_EL1", v, 8);
	SYSREG(v, "mpidr_el1");
	kv(&c, "MPIDR_EL1", v, 8);
#ifndef HOST
	if ((el >> 2) == 1)
		__asm__ volatile("mrs %0, sctlr_el1" : "=r"(v));
	else if ((el >> 2) == 2)
		__asm__ volatile("mrs %0, sctlr_el2" : "=r"(v));
	else
		__asm__ volatile("mrs %0, sctlr_el3" : "=r"(v));
	kv(&c, "SCTLR", v, 8);
	__asm__ volatile("adr %0, _start" : "=r"(v));
	kv(&c, "LOAD_ADDR", v, 8);
#else
	kv(&c, "SCTLR", 0x30D00800, 8);
	kv(&c, "LOAD_ADDR", 0x80080000, 8);
#endif
	kv(&c, "ENTRY_X0", x0, 16);
	kv(&c, "ENTRY_X1", x1, 16);
	kv(&c, "ENTRY_X2", x2, 16);
	kv(&c, "ENTRY_X3", x3, 16);
	if (x0 >= 0x80000000UL && x0 < 0x100000000UL)
		kv(&c, "WORD_AT_X0", rd(x0), 8);
	else
		line(&c, "WORD_AT_X0 SKIPPED");
	line(&c, "");

	line(&c, "DECON BEFORE OUR KICK");
	kv(&c, "GLOBAL_CTRL", dec_glob, 8);
	kv(&c, "SHADOW_REQ", dec_shadow, 8);
	kv(&c, "TRIG_CTRL", dec_trig, 8);
	kv(&c, "WIN0_CTRL", dec_win0, 8);
	kv(&c, "WIN0_START", dec_ws, 8);
	kv(&c, "WIN0_END", dec_we, 8);
	line(&c, "");

	line(&c, "READ PMU");
	kv(&c, "SYSIP_DAT0", rd(0x11C80810UL), 8);
	line(&c, "");

	line(&c, "READ GICD 12301000");
	kv(&c, "GICD_CTLR", rd(0x12301000UL), 8);
	kv(&c, "GICD_TYPER", rd(0x12301004UL), 8);
	kv(&c, "GICD_IIDR", rd(0x12301008UL), 8);
	line(&c, "READ GICC 12302000");
	kv(&c, "GICC_CTLR", rd(0x12302000UL), 8);
	kv(&c, "GICC_PMR", rd(0x12302004UL), 8);
	kv(&c, "GICC_IIDR", rd(0x123020FCUL), 8);
	line(&c, "");

	line(&c, "READ DWMMC 13500000");
	kv(&c, "CTRL", rd(0x13500000UL), 8);
	kv(&c, "PWREN", rd(0x13500004UL), 8);
	kv(&c, "CLKDIV", rd(0x13500008UL), 8);
	kv(&c, "CLKSRC", rd(0x1350000CUL), 8);
	kv(&c, "CLKENA", rd(0x13500010UL), 8);
	kv(&c, "CTYPE", rd(0x13500018UL), 8);
	kv(&c, "INTMASK", rd(0x13500024UL), 8);
	kv(&c, "STATUS", rd(0x13500048UL), 8);
	kv(&c, "FIFOTH", rd(0x1350004CUL), 8);
	kv(&c, "VERID", rd(0x1350006CUL), 8);
	kv(&c, "HCON", rd(0x13500070UL), 8);
	kv(&c, "UHS_REG", rd(0x13500074UL), 8);
	kv(&c, "BMOD", rd(0x13500080UL), 8);
	line(&c, "");

	line(&c, "READ TIMER");
	SYSREG(v, "cntfrq_el0");
	kv(&c, "CNTFRQ", v, 8);
	u64 t0, t1;
	SYSREG(t0, "cntpct_el0");
	kv(&c, "CNTPCT_1", t0, 16);
	delay(ONE_SECOND / 2);
	SYSREG(t1, "cntpct_el0");
	kv(&c, "CNTPCT_2", t1, 16);
	kv(&c, "TICKS_DELTA", t1 - t0, 16);
	line(&c, "");
	line(&c, "END. POWER OFF IN 2 MIN");

#ifndef HOST
	delay(120 * ONE_SECOND);
	*(volatile u32 *)0x11C80810UL = 0xFF;
	*(volatile u32 *)0x11C80400UL = 1;
	__asm__ volatile("dsb sy");
	for (;;)
		__asm__ volatile("wfe");
#endif
}
