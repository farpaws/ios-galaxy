#!/usr/bin/env python3
"""Build the minimal Apple Device Tree that the SWEET xnu needs to boot.

Only what the early boot path actually reads (see NOTES.md); every MMIO
address comes from the sweet live FDT. Usage:  mkadt.py OUT.adt [--dump] [--qemu] [--highmem] [--pixel1] [--a750fn]
--pixel1: Google Pixel 1 (sailfish, MSM8996) presented as an iPhone 8 instead.
--a750fn: Samsung Galaxy A7 (2018) SM-A750FN (Exynos 7885) presented as an iPhone 8 (D20AP, ARMv8.0-clean userland like the Pixel 1, which has the same kind of Cortex cores). UNVERIFIED, see A750FN.md.
"""
import hashlib, os, struct, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import adt  # noqa: E402

# Kernel-managed RAM: above every Qualcomm XPU carve-out (see NOTES.md)
PHYS_BASE = 0xb0000000
MEM_SIZE = 0x4d000000
# --highmem (phone only): the whole upper DDR bank. The live FDT memory node is
# <0x80000000 2G>, <0x1_00000000 0xfcc00000>; every fixed reserved-memory
# carve-out is in the low bank and the dynamic pools are limited below 4G.
HIGH_PHYS_BASE = 0x100000000
HIGH_MEM_SIZE = 0xfcc00000
# /arm-io children are relative to this; it must not be 0 (serial_init bails)
SOC_BASE = 0x01000000

GICD, GICD_SIZE = 0x17a00000, 0x10000
GICR, GICR_SIZE = 0x17a60000, 0x100000
FB, FB_SIZE = 0x9c000000, 0x1700000
SWEET_ECID = 0x5357454554000001  # 'SWEET' + 1, synthetic
FB_W, FB_H, FB_STRIDE = 1080, 2400, 1080 * 4
# Internal UFS host (ufshc@1d84000 "ufs_mem"); QEMU virt has none
UFS, UFS_SIZE = 0x01d84000, 0x3000
TIMEBASE = 19200000
VTIMER_INTID = 19
# QEMU virt (-M virt,gic-version=3 -cpu cortex-a76): GICD/GICR and the generic timer's CNTFRQ
QEMU_GICD, QEMU_GICR, QEMU_TIMEBASE = 0x08000000, 0x080a0000, 62500000
QEMU_VTIMER_INTID = 27

# Google Pixel 1 (sailfish, MSM8996), from its live FDT and shim probes (NOTES.md).
PIXEL1 = dict(
    phys_base=0x100000000, mem_size=0x7e550000,  # upper DDR bank, no carve-outs
    gicd=0x9bc0000, gicr=0x9c00000, gicr_stride=0x40000,  # not the usual 0x20000
    vtimer=27,  # standard PPI numbering here (sweet: 19)
    fb=0xc0001000, fb_size=0x31ff000, fb_w=1080, fb_h=1920, fb_bpp=24,
    fb_kickoff=0x90201c,  # command-mode panel: MDP CTL0 START sends a frame
    ufs=0x624000, ufs_size=0x2500,
    # MPIDR, cluster, max clock: 2 x 1.6 GHz + 2 x 2.15 GHz Kryo
    cpus=[(0x0, 0, 1593600000), (0x1, 0, 1593600000),
          (0x100, 1, 2150400000), (0x101, 1, 2150400000)],
)

# Samsung Galaxy A7 (2018), SM-A750FN (a7y18lte, Exynos 7885), from the Samsung kernel
# device tree (arch/arm64/boot/dts/exynos/exynos7885*.dtsi, e.g. the Quantum Quack
# kernel source). Everything marked UNVERIFIED must be checked on the real phone
# (tools/a750fn-collect.sh) before a first boot: a wrong memory map or MMIO base
# gives a dead phone screen with no log.
A750FN = dict(
    # DRAM as seen by the running Linux kernel (/proc/iomem on a 4 GB phone):
    # 0x80000000-0xBD4FFFFF, 0xC0000000-0xFFFFFFFF, 0x880000000-0x8FFFFFFF. S-Boot's
    # carve-outs (cmdline logs, ess_setup, tima_log) are all in the low bank. In the
    # high 1 GB bank only 0xE0000000+0xD00000 (memreserve), the framebuffer at
    # 0xEC000000 and the modem/CP areas (0xF5400000 and up) are special, so use 512 MB
    # at 0xC0000000. Not yet proven to be usable from our own boot: the first boot
    # attempt is the test.
    phys_base=0xC0000000, mem_size=0x20000000,
    # GICv2 (arm,cortex-a15-gic): distributor, CPU interface. NOT GICv3.
    gicd=0x12301000, gicd_size=0x1000, gicc=0x12302000, gicc_size=0x1000,
    vtimer=27,           # virtual timer PPI 11 -> INTID 27
    timebase=26000000,   # DT: clock-frequency of the arch timer
    # Framebuffer ABL/S-Boot hands over; UNVERIFIED pixel format, stride and whether
    # the panel needs a refresh kick (so no kick-off register is emitted).
    fb=0xEC000000, fb_size=0x1400000, fb_w=1080, fb_h=2220, fb_bpp=32,
    # eMMC: DesignWare MMC (samsung,exynos-dw-mshc), SPI 146 -> INTID 178
    mmc=0x13500000, mmc_size=0x2000, mmc_intid=146 + 32,
    # MPIDR, cluster (Aff1), max clock: 6 x Cortex-A53 (2 clusters) + 2 x Cortex-A73.
    # DT order: the A53s come first, so the boot CPU is the A53 at MPIDR 0x100.
    # Clock rates: cpuinfo_max_freq read from the phone (1586 MHz A53, 2184 MHz A73).
    cpus=[(0x100, 1, 1586000000), (0x101, 1, 1586000000),
          (0x102, 1, 1586000000), (0x103, 1, 1586000000),
          (0x200, 2, 1586000000), (0x201, 2, 1586000000),
          (0x0, 0, 2184000000), (0x1, 0, 2184000000)],
)

BOOT_MANIFEST_HASH = hashlib.sha384(b'sweet boot manifest').digest()

# The iOS userland is the iPhone X (iPhone10,3 / D22AP) IPSW. MobileGestalt
# derives product type, device class, home-button-less UI, artwork etc. from
# the root identity and /product of the real D22AP device tree. That tree is
# an Apple artifact (kept out of git): extract it from the IPSW with
#   tools/remotezip.py URL DeviceTree.d22ap.im4p DIR
#   ipsw img4 im4p extract DIR/Firmware/all_flash/DeviceTree.d22ap.im4p -o d22ap.adt
D22AP_ADT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '../research/ipsw-x/d22ap.adt')
# Pixel 1: iPhone 8 (iPhone10,1 / D20AP) userland, iPhone_4.7_P3 IPSW, same way:
#   tools/remotezip.py URL DeviceTree.d20ap DIR; tools/adt.py unwrap DIR/.../DeviceTree.d20ap.im4p d20ap.adt
D20AP_ADT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '../research/ipsw-8/d20ap.adt')


def d22ap_product(path=D22AP_ADT):
    """/product properties of the real D22AP tree, without the syscfg
    placeholders iBoot would fill in (flag bit set) and the node bookkeeping."""
    if not os.path.exists(path):
        print(f'warning: {path} missing, no /product node', file=sys.stderr)
        return None
    root, _ = adt.parse(open(path, 'rb').read())
    for c in root.children:
        if dict((k, v) for k, f, v in c.props).get('name') == b'product\0':
            return [(k, v) for k, f, v in c.props if not f and k not in ('name', 'AAPL,phandle')]
    raise SystemExit(f'{path}: no /product node')

u32 = lambda *v: struct.pack('<%dI' % len(v), *v)
u64 = lambda *v: struct.pack('<%dQ' % len(v), *v)
cstr = lambda s: s.encode() + b'\0'


def node(name, props=(), children=()):
    n = adt.Node()
    n.props = [('name', 0, cstr(name))] + [(k, 0, v) for k, v in props]
    n.children = list(children)
    return n


def build(seed=None, qemu=False, highmem=False, pixel1=False, a750fn=False):
    """qemu=True: same tree, but with QEMU virt's GIC addresses and CNTFRQ (tools/qemu-sweet.py)."""
    phys_base, mem_size = (HIGH_PHYS_BASE, HIGH_MEM_SIZE) if highmem else (PHYS_BASE, MEM_SIZE)
    gicd, gicr, timebase = (QEMU_GICD, QEMU_GICR, QEMU_TIMEBASE) if qemu else (GICD, GICR, TIMEBASE)
    vtimer = QEMU_VTIMER_INTID if qemu else VTIMER_INTID
    if pixel1:
        P = PIXEL1
        phys_base, mem_size, gicd, gicr, vtimer = P['phys_base'], P['mem_size'], P['gicd'], P['gicr'], P['vtimer']
    if a750fn:
        P = A750FN
        phys_base, mem_size, gicd, gicr, vtimer, timebase = (
            P['phys_base'], P['mem_size'], P['gicd'], P['gicc'], P['vtimer'], P['timebase'])
        print('WARNING: --a750fn framebuffer format and DRAM usability from a custom boot are UNVERIFIED', file=sys.stderr)
    seed = seed if seed is not None else os.urandom(64)
    phandle = iter(range(1, 1000))
    ph = lambda: ('AAPL,phandle', u32(next(phandle)))

    chosen = node('chosen', [
        ph(),
        ('dram-base', u64(phys_base)),
        ('dram-size', u64(mem_size)),
        ('random-seed', seed),
        ('debug-enabled', u32(1)),
        ('firmware-version', cstr('sweet-shim')),
        ('system-firmware-version', cstr('sweet-shim')),
        # iBoot's SHA-384 of the boot manifest; /sbin/mount -P 1 exits unless
        # it exists (bind mounts /private/preboot/<hex>/usr/standalone/firmware,
        # tolerating a missing directory). Fixed stand-in value.
        ('boot-manifest-hash', BOOT_MANIFEST_HASH),
        # libimg4 (cryptexd) aborts "failed to get crypto algorithm" without
        # it; real A11+ device trees say sha2-384.
        ('crypto-hash-method', cstr('sha2-384')),
        # MobileGestalt's screen class: display-scale (u32, default 0) comes
        # from /chosen, the pixel size from IOMobileFramebuffer. Scale 0 makes
        # SpringBoard's FBSDisplayMode "infxinf@0x" invalid. 1080x2400 @3x =
        # 360x800 points (like iPhone X class devices); iPhone 8: 750x1334 @2x.
        ('display-scale', u32(2 if pixel1 else 3)),
        # XNU derives IOPlatformUUID (gethostuuid) from these on arm; without
        # them CFPreferences cannot use kCFPreferencesCurrentHost (no ByHost
        # files), so e.g. DataMigration never records LastSystemVersion and
        # migrates on every boot. Synthetic ECID (not the phone's); chip-id
        # of the A11 that the iPhone X userland expects.
        ('unique-chip-id', struct.pack('<Q', SWEET_ECID)),
        ('chip-id', u32(0x8015)),
        # MAC addresses iBoot copies from syscfg (WMac/BMac). MobileGestalt's
        # WifiAddress (part of the A11 UniqueDeviceID) reads /chosen first,
        # else waits forever for an IONetworkController (Pixel 1: lsd's first
        # database seed hung there). Synthetic, locally administered.
        ('mac-address-wifi0', bytes.fromhex('02005e77ee10')),
        ('mac-address-bluetooth0', bytes.fromhex('02005e77ee11')),
        # Security status as on a dev-fused, undemoted board (tuple 0,0,1,1):
        # MobileGestalt reads these from /chosen, and mobileactivationd's
        # DeviceType then takes its native "Hactivation" branch (state
        # Activated without an activation record; no SEP, no baseband here).
        ('certificate-production-status', u32(0)),
        ('effective-production-status-ap', u32(0)),
        ('certificate-security-mode', u32(1)),
        ('effective-security-mode-sep', u32(1)),
    ], [node('memory-map', [ph()]),
        # Local boot policy (kern_csr.c): SIP relaxed like `csrutil disable`
        # (lp-sip0: untrusted kexts, unrestricted FS, task_for_pid, kernel
        # debugger, dtrace, nvram), lp-sip1: unauthenticated (unsealed) root.
        # The iOS shared cache is in no trust cache, so dyld can only map it
        # with CSR_ALLOW_UNRESTRICTED_FS (vm_unix.c shared region checks).
        node('asmb', [ph(), ('lp-sip0', u64(0x6f)), ('lp-sip1', u32(1))])])

    # SWEET SMP: all eight cores in physical-core order (0-5 Cortex-A55,
    # 6-7 Cortex-A76), one homogeneous cluster. The kernel defaults to one
    # and uses cpus=N to select an initial prefix (N <= 8).
    # QEMU retains its original single-CPU tree: its MPIDRs differ from sweet.
    cpu_nodes = []
    for core in range(1 if qemu else 8):
        if pixel1 or a750fn:
            break
        cpu_nodes.append(node(f'cpu{core}', [
            ph(),
            ('device_type', cstr('cpu')),
            ('compatible', cstr('qcom,kryo470') + cstr('ARM,v8')),
            ('reg', u32(core << 8)),  # actual MPIDR Aff1:Aff0, NOT logical ID
            ('cpu-id', u32(core)),   # descriptive: XNU assigns IDs by DT order
            ('cluster-id', u32(0)),  # descriptive; see ml_parse_cpu_topology
            ('cluster-type', u32(0)),  # homogeneous CLUSTER_TYPE_SMP, not AMP
            ('die-cluster-id', u32(0)),
            ('cluster-core-id', u32(core)),
            ('l2-cache-id', u32(core)),  # distinct per-core L2 nodes in live FDT
            ('l3-cache-id', u32(0)),     # shared L3
            ('state', cstr('running' if core == 0 else 'stopped')),
            ('timebase-frequency', u32(timebase)),
            ('clock-frequency', u32(2304000000 if core >= 6 else 1804800000)),
            ('bus-frequency', u32(100000000)),
            ('memory-frequency', u32(1866000000)),
            ('peripheral-frequency', u32(timebase)),
            ('fixed-frequency', u32(timebase)),
        ]))
    # Pixel 1: 2 + 2 Kryo (same core, different clocks) as one SMP cluster too.
    for core, (mpidr, cluster, hz) in enumerate(PIXEL1['cpus'] if pixel1 else []):
        cpu_nodes.append(node(f'cpu{core}', [
            ph(),
            ('device_type', cstr('cpu')),
            ('compatible', cstr('qcom,kryo') + cstr('ARM,v8')),
            ('reg', u32(mpidr)),
            ('cpu-id', u32(core)),
            ('cluster-id', u32(0)),
            ('cluster-type', u32(0)),
            ('die-cluster-id', u32(0)),
            ('cluster-core-id', u32(core)),
            ('l2-cache-id', u32(cluster)),  # one L2 per pair
            ('state', cstr('running' if core == 0 else 'stopped')),
            ('timebase-frequency', u32(timebase)),
            ('clock-frequency', u32(hz)),
            ('bus-frequency', u32(100000000)),
            ('memory-frequency', u32(1866000000)),
            ('peripheral-frequency', u32(timebase)),
            ('fixed-frequency', u32(timebase)),
        ]))
    # A750FN: 6 x Cortex-A53 + 2 x Cortex-A73, one SMP cluster as on sweet; only the
    # boot CPU (first in DT order) starts running, the rest are started via PSCI.
    for core, (mpidr, cluster, hz) in enumerate(A750FN['cpus'] if a750fn else []):
        cpu_nodes.append(node(f'cpu{core}', [
            ph(),
            ('device_type', cstr('cpu')),
            ('compatible', cstr('arm,cortex-a73' if mpidr < 0x100 else 'arm,cortex-a53') + cstr('ARM,v8')),
            ('reg', u32(mpidr)),
            ('cpu-id', u32(core)),
            ('cluster-id', u32(0)),
            ('cluster-type', u32(0)),
            ('die-cluster-id', u32(0)),
            ('cluster-core-id', u32(core)),
            ('l2-cache-id', u32(cluster)),
            ('state', cstr('running' if core == 0 else 'stopped')),
            ('timebase-frequency', u32(timebase)),
            ('clock-frequency', u32(hz)),
            ('bus-frequency', u32(100000000)),
            ('memory-frequency', u32(1866000000)),
            ('peripheral-frequency', u32(timebase)),
            ('fixed-frequency', u32(timebase)),
        ]))
    cpus = node('cpus', [ph(), ('#address-cells', u32(1)),
                         ('#size-cells', u32(0))], cpu_nodes)

    gic = node('gic', [
        ph(),
        ('compatible', cstr('arm,gic-v3')),
        ('interrupt-controller', b''),
        ('virtual-timer-intid', u32(vtimer)),
        ('reg', u64(gicd - SOC_BASE, GICD_SIZE, gicr - SOC_BASE, GICR_SIZE)),
    ] + ([('redistributor-stride', u32(PIXEL1['gicr_stride']))] if pixel1 else []))
    if a750fn:
        # GICv2: distributor + CPU interface instead of distributor + redistributors.
        # The kernel needs a new GICv2 driver for this (not written yet).
        P = A750FN
        gic = node('gic', [
            ph(),
            ('compatible', cstr('arm,gic-v2')),
            ('interrupt-controller', b''),
            ('virtual-timer-intid', u32(vtimer)),
            ('reg', u64(P['gicd'] - SOC_BASE, P['gicd_size'], P['gicc'] - SOC_BASE, P['gicc_size'])),
        ])
    arm_io = node('arm-io', [
        ph(),
        ('device_type', cstr('sweet-io')),
        ('compatible', cstr('sweet-io') + cstr('arm-io')),
        ('#address-cells', u32(2)),
        ('#size-cells', u32(2)),
        ('ranges', u64(0, SOC_BASE, 0x100000000 - SOC_BASE)),
    ], [gic,
        # No hardware: watchdogd checks IODeviceTree:/arm-io/wdt for no-pmu and
        # otherwise crashes trying to set the PMU boot stage (customer builds
        # ignore the -wdt_no_pmu boot-arg).
        node('wdt', [ph(), ('no-pmu', u32(1))]),
        # Main display: IOMobileFramebuffer.framework counts /arm-io children
        # with this device_type and reads the canvas size from the node
        # (the presented iPhone X size, see SweetFramebuffer.cpp);
        # the kernel's AppleCLCD matches the compatible string.
        node('disp0', [
            ph(),
            ('device_type', cstr('display-subsystem')),
            ('compatible', cstr('sweet,display')),
            ('canvas-width', u32(750 if (pixel1 or a750fn) else 1125)),
            ('canvas-height', u32(1334 if (pixel1 or a750fn) else 2436)),
        ])] + ([
        # Wi-Fi (bsd/dev/sailfish_wlan.c, QCA6174 on PCIe): launchd starts
        # wifid only if the tree has a node named wlan; SailfishWLAN (the
        # interface's controller) matches this nub.
        node('wlan', [
            ph(),
            ('device_type', cstr('wlan')),
            ('compatible', cstr('wlan-pcie,sailfish')),
        ])] if pixel1 else []))

    fbcon = node('sweet-fbcon', [
        ph(),
        ('reg', u64(FB, FB_SIZE)),
        ('width', u32(FB_W)),
        ('height', u32(FB_H)),
        ('stride', u32(FB_STRIDE)),
    ])
    if pixel1:
        P = PIXEL1
        fbcon = node('sweet-fbcon', [
            ph(),
            ('reg', u64(P['fb'], P['fb_size'])),
            ('width', u32(P['fb_w'])),
            ('height', u32(P['fb_h'])),
            ('stride', u32(P['fb_w'] * P['fb_bpp'] // 8)),
            ('bits-per-pixel', u32(P['fb_bpp'])),
            # write 1 here after drawing: the panel only refreshes on request
            ('kickoff-reg', u64(P['fb_kickoff'])),
        ])

    if a750fn:
        P = A750FN
        fbcon = node('sweet-fbcon', [
            ph(),
            ('reg', u64(P['fb'], P['fb_size'])),
            ('width', u32(P['fb_w'])),
            ('height', u32(P['fb_h'])),
            ('stride', u32(P['fb_w'] * P['fb_bpp'] // 8)),
            ('bits-per-pixel', u32(P['fb_bpp'])),
            ('decon-base', u64(0x14860000)),
        ])

    # bsd/dev/sweet_ufs.c: the UFS host ABL leaves running (absolute physical reg).
    ufs = node('sweet-ufs', [
        ph(),
        ('compatible', cstr('qcom,ufshc')),
        ('reg', u64(PIXEL1['ufs'], PIXEL1['ufs_size']) if pixel1 else u64(UFS, UFS_SIZE)),
    ])

    if a750fn:
        # eMMC host (DesignWare MMC, Exynos variant); needs a new kernel driver
        # replacing sweet_ufs.c (not written yet). Absolute physical reg.
        P = A750FN
        ufs = node('sweet-mmc', [
            ph(),
            ('compatible', cstr('samsung,exynos-dw-mshc')),
            ('reg', u64(P['mmc'], P['mmc_size'])),
            ('interrupt-id', u32(P['mmc_intid'])),
        ])

    # pmap_compute_max_asids requires the node even when no overrides are set.
    # An absent pmap-max-asids property selects XNU's own MAX_ASIDS default.
    # No effaceable storage: keybagd then reads /private/var/keybags/systembag.kb
    # as a plain plist instead of decrypting it with the effaceable key.
    defaults = node('defaults', [ph(), ('no-effaceable-storage', u32(1))])

    # MobileGestalt HomeButtonType = IODeviceTree:/buttons home-button-type
    # (D22AP: 2, no Home button; absent = 0 = Home-button device).
    buttons = node('buttons', [
        ph(),
        ('button-names', cstr('volup') + cstr('voldown') + cstr('hold')),
        ('home-button-type', u32(1 if pixel1 else 2)),  # iPhone 8: Home button
        ('opposed-power-vol-buttons', u32(1)),
    ])

    product_props = d22ap_product(D20AP_ADT if (pixel1 or a750fn) else D22AP_ADT)
    if pixel1 and product_props:
        # The Pixel panel is sRGB, and with "P3" iOS picks deep-color snapshot
        # surfaces (MaterialKit b3a8, CA w30r) that CoreAnimation's CPU renderer
        # cannot draw into: the dock / App Library backgrounds stayed white.
        product_props = [(k, cstr('sRGB') if k in ('artwork-display-gamut', 'display-gamut') else v)
                         for k, v in product_props]
    product = [node('product', [ph()] + product_props)] if product_props else []

    # Identity of the iPhone X whose userland runs here: compatible[0] is
    # hw.model/hw.target (D22AP), model is hw.machine/hw.product
    # (iPhone10,3). 'xiaomi,sweet' stays for SweetPlatformExpert matching.
    # Pixel 1 keeps 'xiaomi,sweet' for the same kernel matching (one platform expert).
    ident = (('D20AP', 'iPhone10,1', 'D20', 'google,sailfish', 'qcom,msm8996') if pixel1 else
             ('D20AP', 'iPhone10,1', 'D20', 'samsung,a7y18lte', 'samsung,exynos7885') if a750fn else
             ('D22AP', 'iPhone10,3', 'D22', 'xiaomi,sweet', 'qcom,sm7150'))
    compat = cstr(ident[0]) + cstr(ident[1]) + cstr('xiaomi,sweet')
    if pixel1:
        compat += cstr(ident[3])
    if a750fn:
        ident = ident[:3] + ('samsung,a7y18lte', 'samsung,exynos7885')
        compat += cstr(ident[3])
    return node('device-tree', [
        ph(),
        ('compatible', compat + cstr(ident[4]) + cstr('AppleARM')),
        ('model', cstr(ident[1])),
        ('target-type', cstr(ident[2])),
        ('target-sub-type', cstr(ident[0])),
        ('manufacturer', cstr('Apple Inc.')),
        ('#address-cells', u32(2)),
        ('#size-cells', u32(2)),
    ], [chosen, defaults, cpus, arm_io, fbcon, buttons] + product + ([] if qemu else [ufs]))


if __name__ == '__main__':
    root = build(qemu='--qemu' in sys.argv, highmem='--highmem' in sys.argv, pixel1='--pixel1' in sys.argv, a750fn='--a750fn' in sys.argv)
    blob = adt.serialize(root)
    open(sys.argv[1], 'wb').write(blob)
    if '--dump' in sys.argv:
        adt.dump(adt.parse(blob)[0])
    print(f'{sys.argv[1]}: {len(blob)} bytes', file=sys.stderr)
