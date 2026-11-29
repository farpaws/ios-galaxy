# Galaxy A7 (2018) SM-A750FN (a7y18lte, Exynos 7885): hardware notes

Everything here is read from Samsung-derived kernel/device sources, NOT from a live
phone. Run `tools/a750fn-collect.sh` on the phone and compare before trusting any value.
Sources: github.com/prashantpaddune/android_kernel_samsung_a7y18lte
(arch/arm64/boot/dts/exynos/exynos7885*.dtsi, exynos7885-a7y18lte_*.dts),
github.com/samsungexynos7885/android_device_samsung_a7y18lte (BoardConfig.mk),
github.com/Mesa-Labs-Archive/android_kernel_samsung_universal7885.

| Area | Value | Where |
|---|---|---|
| CPUs | 6x Cortex-A53 (MPIDR 0x100-0x103, 0x200-0x201), 2x Cortex-A73 (0x0, 0x1), PSCI, CPU_ON 0xC4000003 | exynos7885.dtsi |
| Interrupts | GICv2: GICD 0x12301000, GICC 0x12302000, GICH 0x12304000, GICV 0x12306000 | exynos7885.dtsi |
| Timer | ARMv8 timer, 26 MHz, PPIs 13/14/11/10 (virtual = 11 = INTID 27) | exynos7885.dtsi |
| RAM | memory@0x80000000 (0x3DA00000), memory@0xC0000000 (1 GB), banks at 0x880000000 / 0x900000000 sized by S-Boot | a7y18lte_common.dtsi |
| Reserved | memreserve 0xE0000000+0xD00000; fb 0xEC000000+0x1400000; modem 0xF5400000+0x8800000; CP log 0xFDC00000+0x2000000; ess_setup 0x86000000 | exynos7885-rmem.dtsi, bootargs |
| Storage | eMMC, DW-MMC (Exynos) at 0x13500000, SPI 146; 8-bit, HS400/HS200/DDR 1.8 V, CMDQ, FIFO depth 0x40, non-removable; partitions under /dev/block/platform/13500000.dwmmc0/by-name | a7y18lte_common.dtsi |
| Display | MIPI **command mode** panel, 1080x2220, HW trigger (a frame needs a DECON push, like the Pixel 1) | display-lcd_a7y18_common.dtsi |
| Touch | Samsung LSI `sec,sec_ts` at I2C address 0x48 on i2c@0x13870000; IRQ gpa0-0; 30x15 lines, coords 4096x4096; supply `tsp_ldo_en` (fixed 1.8 V GPIO regulator); firmware y661_a750f.fw | exynos7885-a7y18lte_eur_open_00.dts |
| Buttons | GPIO keys on bank gpa1: vol-down gpa1-6, vol-up gpa1-5, power gpa1-7 (pin controller 0x11CB0000, ALIVE) | a7y18lte_common.dtsi |
| Boot image | Android boot.img v0, base 0x10000000, page 2048, kernel_offset 0x8000, ramdisk_offset 0x1000000, tags_offset 0x100, board SRPQG24A001RU, **separate DT image** (dtbhtoolExynos) | BoardConfig.mk |

## Differences from sweet / sailfish that need new code

1. GICv2 driver (both ports use GICv3). ARM's TF-A `gicv2_main.c` (BSD-3-Clause) is a
   usable reference for the register sequence, but it is written for the secure world
   (Group 0, FIQ). XNU runs non-secure at EL1: use Group 1, GICC_IAR/EOIR, and check
   whether S-Boot left the GIC enabled for the non-secure side.
2. DW-MMC eMMC driver instead of UFS (shim and kernel). Exynos adds a CLKSEL timing
   register and HS400 strobe, and links to Samsung's storage encryption (FMP/SMU):
   check whether it is active before trusting raw writes.
3. `tools/mkboot-v0.sh` assumes appended DTBs (Pixel). The A7 uses a separate DT image,
   so the boot image step needs adapting.
4. Command-mode panel: find the DECON trigger register (kick-off) as sailfish does.
5. Touch (Samsung sec_ts over I2C) and buttons (GPIO + EINT) drivers.

## Not verified

- RAM size/layout actually handed over by S-Boot (see /proc/iomem output).
- Whether S-Boot leaves the framebuffer at 0xEC000000 mapped and in what pixel format.
- Where the boot image really gets loaded (BoardConfig base 0x10000000 is not DRAM).
- Whether the bootloader allows an unsigned boot image after OEM unlock.

## Verified on the phone (non-root run of a750fn-collect.sh, 2026-11-24)

- SM-A750FN, bootloader A750FNXXU5CVG2, Android 11 (LineageOS), bootloader unlocked
  (verifiedbootstate=orange, sys.oem_unlock_allowed=1), Knox warranty bit already 1.
- 4 GB model (MemTotal about 3.8 GB visible to Linux).
- CPUs: cpu0-5 are Cortex-A53 (part 0xd03, max 1586 MHz), cpu6-7 are Cortex-A73 (part 0xd09, max 2184 MHz).
- eMMC is 13500000.dwmmc0, interrupt GIC 178 (matches the device tree). A second DW-MMC
  host, 13550000.dwmmc2 (interrupt 179), is the SD card slot.
- Partitions (by-name on dwmmc0): BOOT p11, RECOVERY p12, DTBO p13, EFS p3, USERDATA p28
  (28 partitions total). Sizes not collected (needs root).
- The Linux kernel uses the Exynos MCT timer (GIC 270-277), not the ARM generic timer,
  so check that CNTFRQ/CNTV registers are usable at EL1 before relying on them.

## Verified with a root run and the stock boot.img (2026-11-24)

- **GIC address confirmed.** The `gicd`/`gicc` entries at 0x14AF1000/0x14AF2000 in
  /proc/iomem belong to the audio engine's own GIC (ABOX), not the main one. The main
  GICv2 is not listed in iomem (the driver does not claim the region), but the DTB inside
  the stock boot.img has it at GICD 0x12301000, GICC 0x12302000, GICH 0x12304000,
  GICV 0x12306000, matching the source tree. Generic timer 26 MHz, PSCI via SMC,
  CPU_ON 0xC4000003, eMMC reg 0x13500000 (+0x13508000, 0x200), SPI 146: all confirmed.
- **RAM (4 GB model):** 0x80000000-0xBD4FFFFF, 0xC0000000-0xFFFFFFFF,
  0x880000000-0x8FFFFFFFF. The Linux kernel sits at 0x800A8000. S-Boot's carve-outs from
  the cmdline are all in the low bank (ess_setup 0x91200000, logs 0x9240A000-0x92892000,
  tima_log 0xB8000000). The DTB's only memreserve is 0xE0000000+0xD00000.
- **Framebuffer:** 0xEC000000 (cmdline `s3cfb.bootloaderfb`), 1080x2220, 32 bpp, stride 4320.
  Panel driver s6e3fa7 (Samsung AMOLED, command mode).
- **eMMC:** Samsung, 64 GB (61,071,360 KiB), name CUTA42, 8-bit, running at 200 MHz
  (the live ios dump shows timing "11"; the 3.3 V figure it prints looks wrong for HS400,
  so do not rely on it). Partition sizes: BOOT p11 32 MiB, RECOVERY p12 38 MiB,
  USERDATA p28 about 52.9 GiB, SYSTEM p20 about 3.8 GiB.
- **Boot image layout (stock A750FNXXU5CVG2):** Android v0 header with dt_size, raw arm64
  Image (Linux 4.4.177, 24.5 MB, not compressed, no appended DTB), gzip ramdisk, a DTBH
  image with three DTBs (this phone, revision 6, uses the one for rev 3-0xff), then a
  544-byte SEANDROIDENFORCE/signer trailer. `tools/mkboot-samsung.py` repacks it
  (self-test reproduces the stock file byte for byte).

## Still unknown

- Whether S-Boot hands our own boot the eMMC in the same state Linux sees (HS400, voltage).
- Pixel format byte order of the framebuffer and the DECON refresh trigger.
- Whether the generic timer is usable at EL1 (Linux uses the MCT).
- Whether the signed trailer must be kept for Odin to accept the image (kept, to be safe).

## Stage 1 (stage1/)

`stage1/stage1.S` is a 408-byte arm64 Image stub: it draws 8 colour bands, a black frame and
a 4-bit counter into the S-Boot framebuffer at 0xEC000000 and loops. `stage1/build.sh STOCK_BOOT.img OUT_DIR`
assembles it (aarch64 binutils) and repacks it into the stock Samsung boot image with
`tools/mkboot-samsung.py`. Back up BOOT first with `tools/a750fn-backup.sh`.

## Measured by stage1/probe on the phone (photo of the screen, 2026-11-29)

- Boot CPU: Cortex-A53 r0p4 (MIDR 410FD034), MPIDR 0x80000100 (= 0x100, as in the DT). CurrentEL = 1.
- Entry state: SCTLR 30C5183E: MMU off, I-cache ON, D-cache enable bit set, alignment checks ON
  (A=1), so keep every access naturally aligned. DAIF masked.
- Entry registers: x0 = 0x8A000000 (DTB, magic EDFE0DD0 as read little-endian), x1 = 0x80000000
  (DRAM base), x2 = 0x150000, x3 = 0x80150060. Our Image was loaded at 0x80150000 (not 0x80080000);
  check whether that changes between boots (kaslr_region on the cmdline suggests it may).
- DECON before any kick: GLOBAL_CTRL 0x133, SHADOW 0, TRIG_CTRL 0x1290 (HW trigger enabled,
  auto-mask bit 12 set). Offsets 0x130..0x138 are not window registers as guessed (0x130 reads 0x438 = 1080).
- GIC-400 (GICD_IIDR 0200143B, GICC_IIDR 0202143B): GICD_TYPER 0xFCEF = 512 interrupts, 8 CPUs,
  security extensions. GICD_CTLR = 0 (distributor disabled), GICC_CTLR = 1, GICC_PMR = 0xF0.
- DW-MMC 13500000: VERID 5342270A (2.70a), HCON 08E42541 (64-bit data width, one card), CTRL 0x10,
  PWREN 1, CLKDIV 1, CLKENA 1, CLKSRC 0, CTYPE 0x10000 (8-bit), UHS_REG 0x10000 (DDR mode, 3.3 V),
  FIFOTH 20100010 (MSIZE 2, watermarks 16), BMOD 0x282, STATUS 0x8906 (FIFO empty, last command
  index 17 = READ_SINGLE_BLOCK). FIFO data port is at +0x200 (VERID >= 2.40a).
- Generic timer works at EL1: CNTFRQ = 26,000,000, CNTPCT counts.
- Delay-loop calibration: 0x14000000 iterations of `subs; b.ne` took 2.647 s (about 7.9 ns each,
  I-cache on, data cache off), so 0x28000000 iterations is about 5.3 s, NOT 1 s as assumed in
  stage1.S. Use CNTPCT for delays from now on.
- PMU SYSIP_DAT0 reads 0 (normal boot).
