#!/bin/bash
# Build the hardware probe and repack it into a Samsung boot image.
# Usage: stage1/probe/build.sh TEMPLATE_BOOT.img OUT_DIR
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
tpl=$1 out=$2; mkdir -p "$out"
A=${CROSS:-aarch64-linux-gnu-}
CFLAGS="-O2 -ffreestanding -fno-builtin -nostdlib -mgeneral-regs-only -mstrict-align -mcmodel=tiny -fno-pic -fno-pie -fno-stack-protector -fno-asynchronous-unwind-tables -fno-unwind-tables -fno-jump-tables -fno-tree-loop-distribute-patterns -fomit-frame-pointer -Wall"
${A}gcc $CFLAGS -c "$here/probe.c" -o "$out/probe.o"
${A}gcc -c "$here/head.S" -o "$out/head.o"
${A}ld -T "$here/probe.ld" -o "$out/probe.elf" "$out/head.o" "$out/probe.o"
${A}objcopy -O binary "$out/probe.elf" "$out/probe.bin"
python3 - "$out/probe.bin" "$out/probe-Image" <<'PY'
import sys
b = open(sys.argv[1], 'rb').read()
open(sys.argv[2], 'wb').write(b.ljust(1 << 20, b'\0'))
PY
python3 "$here/../../tools/mkboot-samsung.py" "$tpl" "$out/probe-Image" "$out/boot-probe1.img" --trailer marker
d=$(mktemp -d); cp "$out/boot-probe1.img" "$d/boot.img"
(cd "$d" && tar -H ustar -cf probe1-AP.tar boot.img \
   && cp probe1-AP.tar "$out/probe1-AP.tar" \
   && md5sum -t probe1-AP.tar >> probe1-AP.tar \
   && mv probe1-AP.tar "$out/probe1-AP.tar.md5")
