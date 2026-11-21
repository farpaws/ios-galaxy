#!/bin/bash
# Build the stage-1 stub and repack it into a Samsung boot image.
# Usage: stage1/build.sh STOCK_BOOT.img OUT_DIR
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
stock=$1 out=$2; mkdir -p "$out"
A=${CROSS:-aarch64-linux-gnu-}
${A}as -o "$out/stage1.o" "$here/stage1.S"
${A}ld -T "$here/stage1.ld" -o "$out/stage1.elf" "$out/stage1.o"
${A}objcopy -O binary "$out/stage1.elf" "$out/stage1.bin"
# pad to 1 MiB so the bootloader sees a plausible kernel size; image_size in the header
# is the real stub size, which is fine for a raw Image
python3 - "$out/stage1.bin" "$out/stage1-Image" <<'PY'
import sys
b = open(sys.argv[1], 'rb').read()
open(sys.argv[2], 'wb').write(b.ljust(1 << 20, b'\0'))
PY
python3 "$here/../tools/mkboot-samsung.py" "$stock" "$out/stage1-Image" "$out/boot-stage1.img"
