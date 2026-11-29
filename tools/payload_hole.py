#!/usr/bin/env python3
"""Pack / unpack a payload for delivery in the A750FN boot-image ramdisk.

S-Boot loads the ramdisk at 0x89000000 and later writes the device tree at 0x8A000000, which
is 16 MiB into the ramdisk, so a ramdisk bigger than 16 MiB loses 0x27ECC bytes there (measured
with stage1/probe4). `pack` therefore inserts a zero hole of HOLE_SIZE bytes at HOLE_OFFSET;
`unpack` removes it again (this is also what the loader does at run time: copy
rd[0:HOLE_OFFSET] and rd[HOLE_OFFSET+HOLE_SIZE:]).
Usage: payload_hole.py pack PAYLOAD RAMDISK_OUT | unpack RAMDISK_IN PAYLOAD_OUT | selftest"""
import os, sys

HOLE_OFFSET = 0x1000000
HOLE_SIZE = 0x80000      # measured DTB: 0x27ECC bytes; this leaves a large margin

def pack(payload: bytes) -> bytes:
    if len(payload) <= HOLE_OFFSET:
        return payload
    return payload[:HOLE_OFFSET] + bytes(HOLE_SIZE) + payload[HOLE_OFFSET:]

def unpack(rd: bytes) -> bytes:
    if len(rd) <= HOLE_OFFSET:
        return rd
    return rd[:HOLE_OFFSET] + rd[HOLE_OFFSET + HOLE_SIZE:]

def selftest():
    for n in (0, 1, HOLE_OFFSET - 1, HOLE_OFFSET, HOLE_OFFSET + 1, 20 << 20, (28 << 20) - HOLE_SIZE):
        p = os.urandom(n)
        rd = pack(p)
        assert unpack(rd) == p, n
        if len(rd) > HOLE_OFFSET:
            # simulate S-Boot overwriting the hole with a 0x27ECC byte device tree
            bad = bytearray(rd)
            bad[HOLE_OFFSET:HOLE_OFFSET + 0x27ECC] = os.urandom(0x27ECC)
            assert unpack(bytes(bad)) == p, n
    print('selftest ok')

if __name__ == '__main__':
    if sys.argv[1:2] == ['selftest']:
        selftest()
    elif sys.argv[1:2] == ['pack']:
        open(sys.argv[3], 'wb').write(pack(open(sys.argv[2], 'rb').read()))
    elif sys.argv[1:2] == ['unpack']:
        open(sys.argv[3], 'wb').write(unpack(open(sys.argv[2], 'rb').read()))
    else:
        sys.exit(__doc__)
