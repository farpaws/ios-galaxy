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


#ifndef QEMU
/* multi-block read (CMD18 with auto-stop) into buf (8-byte aligned) */
static u32 mmc_read_multi(u32 lba, u32 nblk, u64 *buf)
{
	u64 f = freq(), t;
	mwr(0x44, 0xFFFFFFFF);
	mwr(0x00, mrd(0x00) | 0x2);
	t = now();
	while (mrd(0x00) & 0x2)
		if (now() - t > f / 10)
			return 0x10;
	t = now();
	while (mrd(0x48) & 0x200)
		if (now() - t > f / 2)
			return 0x11;
	mwr(0x1C, 512);
	mwr(0x20, nblk * 512);
	mwr(0x28, lba);
	/* CMD18 | resp | crc | data | wait prev | auto stop | start */
	mwr(0x2C, 18 | (1u << 6) | (1u << 8) | (1u << 9) | (1u << 12) | (1u << 13) | (1u << 31));
	t = now();
	while (mrd(0x2C) & (1u << 31))
		if (now() - t > f / 10)
			return 0x12;
	t = now();
	for (;;) {
		u32 st = mrd(0x44);
		if (st & 0xBFC2)
			return 0x22;
		if (st & 0x4)
			break;
		if (now() - t > f / 10)
			return 0x13;
	}
	u32 got = 0, total = nblk * 64;
	t = now();
	while (got < total) {
		if (mrd(0x44) & 0xBFC2)
			return 0x23;
		if (!(mrd(0x48) & 0x4)) {
			buf[got++] = *(volatile u64 *)(MMC + 0x200);
			t = now();
		} else if (now() - t > f / 5)
			return 0x14;
	}
	t = now();
	while (!(mrd(0x44) & 0x8))
		if (now() - t > f / 5)
			return 0x15;
	t = now();
	while (!(mrd(0x44) & (1u << 14)))	/* auto command done (CMD12) */
		if (now() - t > f / 5)
			return 0x16;
	return 0;
}
#endif

static void putdec(struct con *c, u64 v)
{
	char s[21];
	u32 n = 0;
	if (!v)
		s[n++] = '0';
	while (v) {
		s[n++] = (char)('0' + v % 10);
		v /= 10;
	}
	char r[21];
	for (u32 i = 0; i < n; i++)
		r[i] = s[n - 1 - i];
	r[n] = 0;
	puts_(c, r);
}

/* ---- minimal flattened device tree reader ---- */
static u32 be32(const u8 *p) { return ((u32)p[0] << 24) | ((u32)p[1] << 16) | ((u32)p[2] << 8) | p[3]; }
static u64 be64(const u8 *p) { return ((u64)be32(p) << 32) | be32(p + 4); }
static int streq(const char *a, const char *b)
{
	while (*a && *a == *b) { a++; b++; }
	return *a == *b;
}
static int starts(const char *a, const char *pre)
{
	while (*pre && *a == *pre) { a++; pre++; }
	return !*pre;
}

/* Walk the tree. Callback style without function pointers: this one function fills a
 * small result record for the things we care about. */
struct dtinfo {
	u64 initrd_start, initrd_end;
	int have_initrd;
	const char *bootargs;
	u32 nmem;
	u64 mem_base[8], mem_size[8];
	u32 addr_cells, size_cells;
};

static void dt_parse(const u8 *dtb, struct dtinfo *r)
{
	r->have_initrd = 0; r->bootargs = 0; r->nmem = 0; r->addr_cells = 2; r->size_cells = 2;
	r->initrd_start = r->initrd_end = 0;
	if (be32(dtb) != 0xd00dfeed)
		return;
	u32 off_struct = be32(dtb + 8), off_str = be32(dtb + 12);
	const u8 *p = dtb + off_struct;
	const char *strs = (const char *)dtb + off_str;
	const char *names[8];
	int depth = -1;
	int have_s = 0, have_e = 0;
	for (;;) {
		u32 tag = be32(p); p += 4;
		if (tag == 1) {
			const char *name = (const char *)p;
			u32 l = 0; while (name[l]) l++;
			p += (l + 1 + 3) & ~3u;
			depth++;
			if (depth < 8) names[depth] = name;
		} else if (tag == 2) {
			depth--;
		} else if (tag == 3) {
			u32 len = be32(p), nameoff = be32(p + 4);
			const u8 *val = p + 8;
			p += 8 + ((len + 3) & ~3u);
			const char *pn = strs + nameoff;
			if (depth == 0 && streq(pn, "#address-cells")) r->addr_cells = be32(val);
			if (depth == 0 && streq(pn, "#size-cells")) r->size_cells = be32(val);
			if (depth == 1 && names[1] && streq(names[1], "chosen")) {
				if (streq(pn, "bootargs")) r->bootargs = (const char *)val;
				if (streq(pn, "linux,initrd-start")) { r->initrd_start = len == 8 ? be64(val) : be32(val); have_s = 1; }
				if (streq(pn, "linux,initrd-end")) { r->initrd_end = len == 8 ? be64(val) : be32(val); have_e = 1; }
			}
			if (depth == 1 && names[1] && starts(names[1], "memory") && streq(pn, "reg")) {
				u32 ac = r->addr_cells, sc = r->size_cells, ent = (ac + sc) * 4;
				for (u32 o = 0; o + ent <= len && r->nmem < 8; o += ent) {
					u64 a = ac == 2 ? be64(val + o) : be32(val + o);
					u64 s = sc == 2 ? be64(val + o + ac * 4) : be32(val + o + ac * 4);
					r->mem_base[r->nmem] = a; r->mem_size[r->nmem] = s; r->nmem++;
				}
			}
		} else if (tag == 4) {
			continue;
		} else {
			break;			/* FDT_END */
		}
		if (depth < 0)
			break;
	}
	r->have_initrd = have_s && have_e;
}

static void show_text(struct con *c, const char *s, u32 maxlen)
{
	char t[64];
	u32 n = 0;
	while (*s && n < maxlen) {
		char ch = *s++;
		t[n % 56] = ch;
		n++;
		if (n % 56 == 0 || !*s || n == maxlen) {
			t[(n - 1) % 56 + 1] = 0;
			/* map lower case to upper (font has capitals only) */
			for (u32 i = 0; t[i]; i++)
				if (t[i] >= 'a' && t[i] <= 'z') t[i] -= 32;
			puts_(c, t);
			nl(c);
		}
	}
}

void s2_main(u64 x0, u64 x1, u64 x2, u64 x3)
{
	struct con c = { 40, 60 };
	u64 v;
	(void)x1; (void)x2; (void)x3;

	fill(0, 0, W, H, 0xFF000000);
	line(&c, "A750FN STAGE 3 PAYLOAD AND DISK MAP");
	__asm__ volatile("adr %0, _start" : "=r"(v));
	kv(&c, "LOAD_ADDR", v, 8);
	u64 vb;
	__asm__ volatile("adr %0, vectors" : "=r"(vb));
	if (!(vb & 0x7FF))
		__asm__ volatile("msr vbar_el1, %0\n\tisb" :: "r"(vb));
	line(&c, "");

	/* ---- device tree from the bootloader ---- */
	line(&c, "DEVICE TREE");
	struct dtinfo di;
	dt_parse((const u8 *)x0, &di);
	kv(&c, "DTB_ADDR", x0, 8);
	kv(&c, "ADDR_SIZE_CELLS", (di.addr_cells << 4) | di.size_cells, 2);
	for (u32 i = 0; i < di.nmem; i++) {
		puts_(&c, "MEM ");
		puthex(&c, di.mem_base[i], 12);
		puts_(&c, " SIZE ");
		puthex(&c, di.mem_size[i], 10);
		nl(&c);
	}
	if (di.have_initrd) {
		kv(&c, "INITRD_START", di.initrd_start, 9);
		kv(&c, "INITRD_END", di.initrd_end, 9);
		kv(&c, "INITRD_BYTES", di.initrd_end - di.initrd_start, 8);
		int inram = 0;
		for (u32 i = 0; i < di.nmem; i++)
			if (di.initrd_start >= di.mem_base[i] && di.initrd_start + 8 <= di.mem_base[i] + di.mem_size[i])
				inram = 1;
		if (inram) {
			const u8 *b = (const u8 *)di.initrd_start;
			puts_(&c, "INITRD FIRST 8: ");
			for (u32 i = 0; i < 8; i++)
				puthex(&c, b[i], 2);
			nl(&c);
		}
	} else {
		line(&c, "NO INITRD IN CHOSEN");
	}
	if (di.bootargs) {
		line(&c, "BOOTARGS:");
		show_text(&c, di.bootargs, 400);
	}
	line(&c, "");

#ifndef QEMU
	/* ---- GPT ---- */
	line(&c, "GPT PARTITIONS (IDX NAME FIRSTLBA MIB)");
	u64 buf[64 * 4];
	u32 rc = mmc_read(1, buf);
	if (rc) {
		kv(&c, "GPT_HDR_RC", rc, 8);
	} else if (buf[0] != 0x5452415020494645UL) {
		line(&c, "NO GPT SIGNATURE");
	} else {
		u32 nent = (u32)(buf[10] & 0xFFFFFFFF);	/* offset 80 */
		u32 esz = (u32)(buf[10] >> 32);		/* offset 84 */
		u64 elba = buf[9];			/* offset 72 */
		kv(&c, "ENTRIES", nent, 4);
		kv(&c, "ENTRY_SIZE", esz, 4);
		u32 shown = 0;
		for (u32 i = 0; i < nent && esz == 128; i += 4) {
			if (mmc_read((u32)elba + i / 4, buf))
				break;
			for (u32 k = 0; k < 4 && i + k < nent; k++) {
				const u8 *e = (const u8 *)buf + k * 128;
				int used = 0;
				for (u32 j = 0; j < 16; j++)
					if (e[j]) used = 1;
				if (!used)
					continue;
				u64 first = 0, last = 0;
				for (u32 j = 0; j < 8; j++) {
					first |= (u64)e[32 + j] << (8 * j);
					last |= (u64)e[40 + j] << (8 * j);
				}
				char nm[13];
				for (u32 j = 0; j < 12; j++) {
					u8 ch = e[56 + 2 * j];
					nm[j] = ch ? (char)((ch >= 'a' && ch <= 'z') ? ch - 32 : ch) : ' ';
					if (ch && (nm[j] < ' ' || nm[j] > '~')) nm[j] = '?';
				}
				nm[12] = 0;
				puthex(&c, i + k + 1, 2);
				puts_(&c, " ");
				puts_(&c, nm);
				puts_(&c, " ");
				puthex(&c, first, 8);
				puts_(&c, " ");
				putdec(&c, (last - first + 1) / 2048);
				puts_(&c, " MIB");
				nl(&c);
				shown++;
			}
		}
		kv(&c, "SHOWN", shown, 4);
	}
	line(&c, "");

	/* ---- read speed: 64 KB with CMD17 one block at a time, then CMD18 in one go ---- */
	line(&c, "READ SPEED");
	u64 f = freq();
	u64 t0 = now();
	u32 r1 = 0;
	for (u32 i = 0; i < 128 && !r1; i++)
		r1 = mmc_read(2048 + i, buf);
	u64 t1 = now();
	kv(&c, "CMD17_RC", r1, 8);
	if (!r1 && t1 > t0)
		kv(&c, "CMD17_KB_S", (65536 * f) / (t1 - t0) / 1024, 8);
	t0 = now();
	u32 r2 = mmc_read_multi(2048, 4, buf);	/* 4 blocks keeps the stack small */
	t1 = now();
	kv(&c, "CMD18_4BLK_RC", r2, 8);
	if (!r2 && t1 > t0)
		kv(&c, "CMD18_TICKS", t1 - t0, 8);
	line(&c, "");
#endif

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
