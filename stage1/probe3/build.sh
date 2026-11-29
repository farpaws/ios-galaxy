#!/bin/bash
# Build stage 2. Usage: stage1/probe3/build.sh TEMPLATE_BOOT.img OUT_DIR [qemu]
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
tpl=$1 out=$2 mode=${3:-hw}; mkdir -p "$out"
A=${CROSS:-aarch64-linux-gnu-}
CFLAGS="-O2 -ffreestanding -fno-builtin -nostdlib -mgeneral-regs-only -mstrict-align -mcmodel=tiny -fno-pic -fno-pie -fno-stack-protector -fno-asynchronous-unwind-tables -fno-unwind-tables -fno-jump-tables -fno-tree-loop-distribute-patterns -fomit-frame-pointer -Wall -I$here/../probe"
EXTRA=""; STACK="0xC1000000"
if [ "$mode" = qemu ]; then EXTRA="-DQEMU ${TEST_EXC:+-DTEST_EXC}"; STACK="0x59000000"; fi
${A}gcc $CFLAGS $EXTRA -c "$here/probe3.c" -o "$out/probe3.o"
${A}gcc -DSTACK_TOP=$STACK -c "$here/head.S" -o "$out/head2.o"
${A}ld -T "$here/probe3.ld" -o "$out/probe3.elf" "$out/head2.o" "$out/probe3.o"
${A}objcopy -O binary "$out/probe3.elf" "$out/probe3.bin"
[ "$mode" = qemu ] && exit 0
python3 - "$out/probe3.bin" "$out/probe3-Image" <<'PY'
import sys
b = open(sys.argv[1], 'rb').read()
open(sys.argv[2], 'wb').write(b.ljust(1 << 20, b'\0'))
PY
python3 "$here/../../tools/mkboot-samsung.py" "$tpl" "$out/probe3-Image" "$out/boot-probe3.img" --trailer marker
d=$(mktemp -d); cp "$out/boot-probe3.img" "$d/boot.img"
(cd "$d" && tar -H ustar -cf probe3-AP.tar boot.img \
   && cp probe3-AP.tar "$out/probe3-AP.tar" \
   && md5sum -t probe3-AP.tar >> probe3-AP.tar \
   && mv probe3-AP.tar "$out/probe3-AP.tar.md5")
