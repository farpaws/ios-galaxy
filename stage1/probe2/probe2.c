/* Stage 2 for the Galaxy A7 (2018) SM-A750FN.
 * Tests, with on-screen output: (1) EL1 exception vectors with a crash printer,
 * (2) a polled DesignWare-MMC single-block read (CMD17) from the eMMC using the state
 * S-Boot leaves behind, (3) GICv2 enable plus the ARM virtual timer interrupt (PPI 27).
 * Build with -DQEMU to run the GIC/timer/exception parts in an emulator (no eMMC, no
 * display controller). Freestanding, position independent, no globals. */
typedef unsigned long u64;
typedef unsigned int u32;
typedef unsigned char u8;

#include "font.h"

#define W 1080
#define H 2220
#define SCALE 3
#define CELL_W 18
#define CELL_H 28

#ifdef QEMU
#define GICD 0x08000000UL
#define GICC 0x08010000UL
#define FBADDR 0x50000000UL
#define CNT_ADDR 0x58000F00UL
#else
#define GICD 0x12301000UL
#define GICC 0x12302000UL
#define FBADDR 0xEC000000UL
#define CNT_ADDR 0xC0000F00UL
#define MMC 0x13500000UL
#endif
#define FB ((volatile u32 *)FBADDR)
#define CNT ((volatile u32 *)CNT_ADDR)

struct con { u32 x, y; };

static u32 rd(u64 a) { return *(volatile u32 *)a; }
static void wr(u64 a, u32 v) { *(volatile u32 *)a = v; }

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

static void decon_kick(void)
{
#ifndef QEMU
	volatile u32 *d = (volatile u32 *)0x14860000UL;
	d[0] |= 3;
	d[0x60 / 4] = 0x80000000u;
	u32 t = d[0x70 / 4];
	t &= ~0x20u;
	t |= 0x100u;
	d[0x70 / 4] = t;
	__asm__ volatile("dsb sy" ::: "memory");
#endif
}

static u64 now(void)
{
	u64 v;
	__asm__ volatile("isb\n\tmrs %0, cntpct_el0" : "=r"(v));
	return v;
}
static u64 freq(void)
{
	u64 v;
	__asm__ volatile("mrs %0, cntfrq_el0" : "=r"(v));
	return v;
}
static void wait_ms(u32 ms)
{
	u64 t = now(), d = freq() * ms / 1000;
	while (now() - t < d)
		;
}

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
/* redraw one row in place */
static void kv_at(u32 y, const char *k, u64 v, u32 digits)
{
	struct con c = { 40, y };
	fill(0, y, W, CELL_H, 0xFF000000);
	kv(&c, k, v, digits);
}

/* ---- exceptions ---- */
void irq_handler(void)
{
	u32 iar = rd(GICC + 0x0C);
	u32 id = iar & 0x3FF;
	if (id == 1023) {
		CNT[2]++;
		return;
	}
	if (id == 27) {
		__asm__ volatile("msr cntv_tval_el0, %0" :: "r"(freq() / 2));
		CNT[0]++;
	} else {
		CNT[1] = id;
	}
	wr(GICC + 0x10, iar);
}

void exc_dispatch(u64 idx)
{
	if (idx == 5 || idx == 1) {
		irq_handler();
		return;
	}
	u64 esr, elr, far;
	__asm__ volatile("mrs %0, esr_el1" : "=r"(esr));
	__asm__ volatile("mrs %0, elr_el1" : "=r"(elr));
	__asm__ volatile("mrs %0, far_el1" : "=r"(far));
	struct con c = { 40, 1700 };
	fill(0, 1700, W, 400, 0xFF500000);
	puts_(&c, "EXCEPTION VECTOR ");
	puthex(&c, idx, 2);
	nl(&c);
	kv(&c, "ESR_EL1", esr, 8);
	kv(&c, "ELR_EL1", elr, 16);
	kv(&c, "FAR_EL1", far, 16);
	for (;;)
		__asm__ volatile("wfe");
}

#ifndef QEMU
/* ---- DesignWare MMC, polled PIO read of one 512-byte block (CMD17) ---- */
static u32 mrd(u32 off) { return rd(MMC + off); }
static void mwr(u32 off, u32 v) { wr(MMC + off, v); }

static u32 mmc_read(u32 lba, u64 *buf)
{
	u64 f = freq(), t;
	mwr(0x44, 0xFFFFFFFF);			/* clear RINTSTS */
	mwr(0x00, mrd(0x00) | 0x2);		/* FIFO reset */
	t = now();
	while (mrd(0x00) & 0x2)
		if (now() - t > f / 10)
			return 0x10;
	t = now();
	while (mrd(0x48) & 0x200)		/* data busy */
		if (now() - t > f / 2)
			return 0x11;
	mwr(0x1C, 512);				/* BLKSIZ */
	mwr(0x20, 512);				/* BYTCNT */
	mwr(0x28, lba);				/* CMDARG: block address */
	/* CMD17 | resp expected | check CRC | data expected | wait prev data | start */
	mwr(0x2C, 17 | (1u << 6) | (1u << 8) | (1u << 9) | (1u << 13) | (1u << 31));
	t = now();
	while (mrd(0x2C) & (1u << 31))
		if (now() - t > f / 10)
			return 0x12;
	t = now();
	for (;;) {
		u32 st = mrd(0x44);
		if (st & 0xBFC2)
			return 0x20 | 1;	/* error, see RINTSTS */
		if (st & 0x4)
			break;			/* command done */
		if (now() - t > f / 10)
			return 0x13;
	}
	u32 got = 0;
	t = now();
	while (got < 64) {
		u32 st = mrd(0x44);
		if (st & 0xBFC2)
			return 0x21;
		if (!(mrd(0x48) & 0x4))		/* FIFO not empty */
			buf[got++] = *(volatile u64 *)(MMC + 0x200);
		else if (now() - t > f / 5)
			return 0x14;
	}
	t = now();
	while (!(mrd(0x44) & 0x8))		/* data transfer over */
		if (now() - t > f / 5)
			return 0x15;
	return 0;
}
#endif

void s2_main(u64 x0, u64 x1, u64 x2, u64 x3)
{
	struct con c = { 40, 60 };
	u64 v;
	(void)x1; (void)x2; (void)x3;

	fill(0, 0, W, H, 0xFF000000);
	line(&c, "A750FN STAGE 2");
	line(&c, "");
	__asm__ volatile("adr %0, _start" : "=r"(v));
	kv(&c, "LOAD_ADDR", v, 8);
	kv(&c, "ENTRY_X0", x0, 16);
	u64 vb;
	__asm__ volatile("adr %0, vectors" : "=r"(vb));
	kv(&c, "VBAR", vb, 8);
	int irq_ok = 0;
	if (vb & 0x7FF) {
		line(&c, "VBAR MISALIGNED, NO VECTORS");
	} else {
		__asm__ volatile("msr vbar_el1, %0\n\tisb" :: "r"(vb));
		irq_ok = 1;
		line(&c, "VECTORS INSTALLED");
	}
#ifdef TEST_EXC
	__asm__ volatile("brk #0");
#endif
	line(&c, "");

#ifndef QEMU
	line(&c, "READ EMMC LBA 1");
	u64 buf[64];
	for (u32 i = 0; i < 64; i++)
		buf[i] = 0;
	u32 rc = mmc_read(1, buf);
	kv(&c, "EMMC_RC", rc, 8);
	kv(&c, "RESP0", mrd(0x30), 8);
	kv(&c, "RINTSTS", mrd(0x44), 8);
	kv(&c, "STATUS", mrd(0x48), 8);
	if (rc == 0) {
		char s[9];
		for (u32 i = 0; i < 8; i++) {
			u8 b = (u8)(buf[0] >> (8 * i));
			s[i] = (b >= 'A' && b <= 'Z') || (b >= '0' && b <= '9') || b == ' ' ? (char)b : '.';
		}
		s[8] = 0;
		puts_(&c, "FIRST 8 BYTES: ");
		puts_(&c, s);
		nl(&c);
		for (u32 i = 0; i < 4; i++)
			kv(&c, i == 0 ? "WORD0" : i == 1 ? "WORD1" : i == 2 ? "WORD2" : "WORD3", buf[i], 16);
	}
	line(&c, "");
#endif

	if (irq_ok) {
		line(&c, "GIC AND TIMER TEST");
		kv(&c, "GICC_CTLR_OLD", rd(GICC), 8);
		kv(&c, "GICC_PMR_OLD", rd(GICC + 4), 8);
		wr(GICC + 4, 0xF0);		/* priority mask: let priorities below 0xF0 through */
		wr(GICC, 1);			/* enable the CPU interface (group 1, non-secure view) */
		kv(&c, "GICD_CTLR_OLD", rd(GICD), 8);
		wr(GICD, 1);
		kv(&c, "GICD_CTLR_NEW", rd(GICD), 8);
		u32 p = rd(GICD + 0x418);
		p = (p & ~(0xFFu << 24)) | (0x80u << 24);
		wr(GICD + 0x418, p);
		kv(&c, "IPRIORITY27", rd(GICD + 0x418) >> 24, 2);
		wr(GICD + 0x100, 1u << 27);
		kv(&c, "ISENABLER0", rd(GICD + 0x100), 8);
		kv(&c, "IGROUPR0", rd(GICD + 0x080), 8);
		CNT[0] = CNT[1] = CNT[2] = 0;
		__asm__ volatile("msr cntv_tval_el0, %0\n\tmsr cntv_ctl_el0, %1\n\tisb"
				 :: "r"(freq() / 2), "r"(1UL));
		__asm__ volatile("msr daifclr, #2");
		u32 y0 = c.y;
		for (u32 it = 0; it < 12; it++) {
			wait_ms(500);
			u64 ctl;
			__asm__ volatile("mrs %0, cntv_ctl_el0" : "=r"(ctl));
			kv_at(y0 + 0 * CELL_H, "IRQ_COUNT", CNT[0], 8);
			kv_at(y0 + 1 * CELL_H, "OTHER_IRQ_ID", CNT[1], 8);
			kv_at(y0 + 2 * CELL_H, "SPURIOUS", CNT[2], 8);
			kv_at(y0 + 3 * CELL_H, "ISPENDR0", rd(GICD + 0x200), 8);
			kv_at(y0 + 4 * CELL_H, "HPPIR", rd(GICC + 0x18), 8);
			kv_at(y0 + 5 * CELL_H, "CNTV_CTL", ctl, 8);
			kv_at(y0 + 6 * CELL_H, "SECONDS", (it + 1) / 2, 2);
		}
		__asm__ volatile("msr daifset, #2\n\tmsr cntv_ctl_el0, xzr");
		c.y = y0 + 7 * CELL_H;
	}
	line(&c, "");
	line(&c, "DONE. POWER OFF IN 90 S");
	wait_ms(90000);
#ifndef QEMU
	wr(0x11C80810UL, 0xFF);
	wr(0x11C80400UL, 1);
	__asm__ volatile("dsb sy");
#endif
	for (;;)
		__asm__ volatile("wfe");
}
