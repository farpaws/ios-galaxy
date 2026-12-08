#!/bin/bash
set -euo pipefail
stock=$(realpath "$1")
payload=${2:+$(realpath "$2")}
cd "$(dirname "$0")"
X=${CROSS:-aarch64-linux-gnu-}
command -v ${X}gcc >/dev/null || X=aarch64-elf-
CFLAGS="-O2 -ffreestanding -nostdlib -fno-pic -mgeneral-regs-only -mstrict-align -fno-stack-protector -Wall -Wextra -DA750FN"
mkdir -p out/a750fn
for f in start.S a750fn.c console.c fdt.c loader.c; do
        ${X}gcc $CFLAGS -c $f -o out/a750fn/${f%.*}.o
done
abs=$(${X}readelf -r out/a750fn/a750fn.o out/a750fn/console.o out/a750fn/fdt.o out/a750fn/loader.o | grep -c ABS64 || true)
[ "$abs" = 0 ] || { echo "error: $abs absolute relocations in C objects" >&2; exit 1; }
${X}gcc $CFLAGS -static -T shim.ld -Wl,--build-id=none -Wl,--no-warn-rwx-segments -Wl,-N \
        out/a750fn/start.o out/a750fn/a750fn.o out/a750fn/console.o out/a750fn/fdt.o out/a750fn/loader.o -o out/a750fn/shim.elf
${X}objcopy -O binary out/a750fn/shim.elf out/a750fn/Image
size=$(${X}nm out/a750fn/shim.elf | awk '$3=="_end"{print $1}')
truncate -s $((16#$size)) out/a750fn/Image
rd_args=()
if [ -n "$payload" ]; then
        python3 ../tools/payload_hole.py pack "$payload" out/a750fn/ramdisk.bin
        rd_args=(--ramdisk out/a750fn/ramdisk.bin)
fi
python3 ../tools/mkboot-samsung.py "$stock" out/a750fn/Image out/a750fn-boot.img --trailer keep "${rd_args[@]}"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cp out/a750fn-boot.img "$tmp/boot.img"
(cd "$tmp" && tar -H ustar -cf a750fn-AP.tar boot.img && md5sum -t a750fn-AP.tar >> a750fn-AP.tar)
mv "$tmp/a750fn-AP.tar" out/a750fn-AP.tar.md5
ls -lh out/a750fn/Image out/a750fn-boot.img out/a750fn-AP.tar.md5
