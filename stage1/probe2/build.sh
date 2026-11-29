#!/bin/bash
# Build stage 2. Usage: stage1/probe2/build.sh TEMPLATE_BOOT.img OUT_DIR [qemu]
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
tpl=$1 out=$2 mode=${3:-hw}; mkdir -p "$out"
A=${CROSS:-aarch64-linux-gnu-}
CFLAGS="-O2 -ffreestanding -fno-builtin -nostdlib -mgeneral-regs-only -mstrict-align -mcmodel=tiny -fno-pic -fno-pie -fno-stack-protector -fno-asynchronous-unwind-tables -fno-unwind-tables -fno-jump-tables -fno-tree-loop-distribute-patterns -fomit-frame-pointer -Wall -I$here/../probe"
EXTRA=""; STACK="0xC1000000"
if [ "$mode" = qemu ]; then EXTRA="-DQEMU ${TEST_EXC:+-DTEST_EXC}"; STACK="0x59000000"; fi
${A}gcc $CFLAGS $EXTRA -c "$here/probe2.c" -o "$out/probe2.o"
${A}gcc -DSTACK_TOP=$STACK -c "$here/head.S" -o "$out/head2.o"
${A}ld -T "$here/probe2.ld" -o "$out/probe2.elf" "$out/head2.o" "$out/probe2.o"
${A}objcopy -O binary "$out/probe2.elf" "$out/probe2.bin"
[ "$mode" = qemu ] && exit 0
python3 - "$out/probe2.bin" "$out/probe2-Image" <<'PY'
import sys
b = open(sys.argv[1], 'rb').read()
open(sys.argv[2], 'wb').write(b.ljust(1 << 20, b'\0'))
PY
python3 "$here/../../tools/mkboot-samsung.py" "$tpl" "$out/probe2-Image" "$out/boot-probe2.img" --trailer marker
d=$(mktemp -d); cp "$out/boot-probe2.img" "$d/boot.img"
(cd "$d" && tar -H ustar -cf probe2-AP.tar boot.img \
   && cp probe2-AP.tar "$out/probe2-AP.tar" \
   && md5sum -t probe2-AP.tar >> probe2-AP.tar \
   && mv probe2-AP.tar "$out/probe2-AP.tar.md5")
