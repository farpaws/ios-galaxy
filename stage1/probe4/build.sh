#!/bin/bash
# Build the ramdisk capacity probe. Usage: stage1/probe4/build.sh TEMPLATE_BOOT.img OUT_DIR [qemu]
# Hardware mode makes two boot images (12 MiB and 28 MiB of patterned ramdisk).
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
tpl=$1 out=$2 mode=${3:-hw}; mkdir -p "$out"
A=${CROSS:-aarch64-linux-gnu-}
CFLAGS="-O2 -ffreestanding -fno-builtin -nostdlib -mgeneral-regs-only -mstrict-align -mcmodel=tiny -fno-pic -fno-pie -fno-stack-protector -fno-asynchronous-unwind-tables -fno-unwind-tables -fno-jump-tables -fno-tree-loop-distribute-patterns -fomit-frame-pointer -Wall -Wno-unused-function -I$here/../probe"
mkrd() { python3 - "$1" "$2" <<'PY'
import sys
n = int(sys.argv[1]) // 4
import array
a = array.array('I', ((i * 2654435761) & 0xFFFFFFFF ^ 0xA5A5A5A5 for i in range(n)))
open(sys.argv[2], 'wb').write(a.tobytes())
PY
}
build() { # name bytes stack extra
  local name=$1 bytes=$2 stack=$3 extra=$4
  ${A}gcc $CFLAGS -DRD_BYTES=$bytes $extra -c "$here/probe4.c" -o "$out/probe4-$name.o"
  ${A}gcc -DSTACK_TOP=$stack -c "$here/head.S" -o "$out/head4-$name.o"
  ${A}ld -T "$here/probe4.ld" -o "$out/probe4-$name.elf" "$out/head4-$name.o" "$out/probe4-$name.o"
  ${A}objcopy -O binary "$out/probe4-$name.elf" "$out/probe4-$name.bin"
}
if [ "$mode" = qemu ]; then
  mkrd $((4<<20)) "$out/rd-ok.bin"
  python3 - "$out/rd-ok.bin" "$out/rd-bad.bin" <<'PY'
import sys
b = bytearray(open(sys.argv[1], 'rb').read())
b[0x1234] ^= 0xFF; b[0x300000] ^= 0x01
open(sys.argv[2], 'wb').write(b)
PY
  build qemu $((4<<20)) 0x59000000 "-DQEMU"
  exit 0
fi
for mib in 12 28; do
  bytes=$((mib<<20)); name=${mib}m
  build $name $bytes 0xC1000000 ""
  python3 - "$out/probe4-$name.bin" "$out/probe4-$name-Image" <<'PY'
import sys
b = open(sys.argv[1], 'rb').read()
open(sys.argv[2], 'wb').write(b.ljust(1 << 20, b'\0'))
PY
  mkrd $bytes "$out/rd-$name.bin"
  python3 "$here/../../tools/mkboot-samsung.py" "$tpl" "$out/probe4-$name-Image" "$out/boot-probe4-$name.img" --trailer marker --ramdisk "$out/rd-$name.bin"
  d=$(mktemp -d); cp "$out/boot-probe4-$name.img" "$d/boot.img"
  (cd "$d" && tar -H ustar -cf probe4-$name-AP.tar boot.img \
     && cp probe4-$name-AP.tar "$out/probe4-$name-AP.tar" \
     && md5sum -t probe4-$name-AP.tar >> probe4-$name-AP.tar \
     && mv probe4-$name-AP.tar "$out/probe4-$name-AP.tar.md5")
done
