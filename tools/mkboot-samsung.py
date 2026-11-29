#!/usr/bin/env python3
"""Repack a Samsung Exynos boot.img (Android v0 header, separate DTBH image, signed
trailer), replacing only the kernel. Ramdisk, DT image, header fields and the
SEANDROIDENFORCE trailer are kept as in the stock image.
Usage: tools/mkboot-samsung.py STOCK_BOOT.img KERNEL_IMAGE OUT.img [--cmdline STR] [--trailer keep|marker|none] [--ramdisk FILE]
--ramdisk: replace the ramdisk with FILE (any bytes; the loader, not Android, reads it).
--trailer: keep (default) the stock 544-byte signer trailer, marker = only the 16-byte
SEANDROIDENFORCE string, none = no trailer at all.
Without a replacement kernel (KERNEL_IMAGE = -) it re-packs the stock kernel; the
output should then be byte-identical to the input (self-test)."""
import hashlib, struct, sys

def main():
    args = [a for a in sys.argv[1:]]
    cmdline = None
    if '--cmdline' in args:
        i = args.index('--cmdline'); cmdline = args[i + 1].encode(); del args[i:i + 2]
    ramdisk_path = None
    if '--ramdisk' in args:
        i = args.index('--ramdisk'); ramdisk_path = args[i + 1]; del args[i:i + 2]
    trailer_mode = 'keep'
    if '--trailer' in args:
        i = args.index('--trailer'); trailer_mode = args[i + 1]; del args[i:i + 2]
        assert trailer_mode in ('keep', 'marker', 'none')
    stock, kernel_path, out = args
    b = open(stock, 'rb').read()
    assert b[:8] == b'ANDROID!', 'not an Android boot image'
    ksize, kaddr, rsize, raddr, ssize, saddr, taddr, page, dtsize = struct.unpack_from('<9I', b, 8)
    up = lambda n: (n + page - 1) // page * page
    off = page
    kernel = b[off:off + ksize]; off += up(ksize)
    ramdisk = b[off:off + rsize]; off += up(rsize)
    second = b[off:off + ssize]; off += up(ssize)
    dt = b[off:off + dtsize]; off += up(dtsize)
    trailer = b[page + up(ksize) + up(rsize) + up(ssize) + dtsize:]
    if trailer_mode == 'marker':
        trailer = trailer[:16] if trailer[:16] == b'SEANDROIDENFORCE' else b'SEANDROIDENFORCE'
    elif trailer_mode == 'none':
        trailer = b''
    assert dt[:4] == b'DTBH', 'expected a DTBH device tree image'
    if kernel_path != '-':
        kernel = open(kernel_path, 'rb').read()
    if ramdisk_path:
        ramdisk = open(ramdisk_path, 'rb').read()
    h = bytearray(b[:page])
    struct.pack_into('<I', h, 8, len(kernel))
    struct.pack_into('<I', h, 16, len(ramdisk))
    if cmdline is not None:
        assert len(cmdline) < 512
        h[64:576] = cmdline.ljust(512, b'\0')
    sha = hashlib.sha1()
    for part in (kernel, ramdisk, second):
        sha.update(part); sha.update(struct.pack('<I', len(part)))
    sha.update(dt); sha.update(struct.pack('<I', len(dt)))
    h[576:608] = sha.digest().ljust(32, b'\0')
    pad = lambda d: d + b'\0' * (up(len(d)) - len(d))
    # the stock layout puts the DT image directly after the (padded) second area
    result = bytes(h) + pad(kernel) + pad(ramdisk) + pad(second) + dt + trailer
    open(out, 'wb').write(result)
    print(f'{out}: kernel {len(kernel)} B, ramdisk {len(ramdisk)} B, dt {len(dt)} B, trailer {len(trailer)} B')

main()
