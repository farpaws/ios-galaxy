#!/bin/bash
# Build the stage-1 stubs (ping + display) and repack them into a Samsung boot image.
# Usage: stage1/build.sh TEMPLATE_BOOT.img OUT_DIR   (template: a boot.img that boots on the phone)
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
tpl=$1 out=$2; mkdir -p "$out"
A=${CROSS:-aarch64-linux-gnu-}
for v in ping:0 display:1; do
  name=${v%%:*}; flag=${v##*:}
  ${A}as --defsym DISPLAY=$flag -o "$out/stage1-$name.o" "$here/stage1.S"
  ${A}ld -T "$here/stage1.ld" -o "$out/stage1-$name.elf" "$out/stage1-$name.o"
  ${A}objcopy -O binary "$out/stage1-$name.elf" "$out/stage1-$name.bin"
  python3 - "$out/stage1-$name.bin" "$out/stage1-$name-Image" <<'PY'
import sys
b = open(sys.argv[1], 'rb').read()
open(sys.argv[2], 'wb').write(b.ljust(1 << 20, b'\0'))
PY
  python3 "$here/../tools/mkboot-samsung.py" "$tpl" "$out/stage1-$name-Image" "$out/boot-stage1-$name.img" --trailer marker
  d=$(mktemp -d); cp "$out/boot-stage1-$name.img" "$d/boot.img"
  (cd "$d" && tar -H ustar -cf "stage1-$name-AP.tar" boot.img \
     && cp "stage1-$name-AP.tar" "$out/stage1-$name-AP.tar" \
     && md5sum -t "stage1-$name-AP.tar" >> "stage1-$name-AP.tar" \
     && mv "stage1-$name-AP.tar" "$out/stage1-$name-AP.tar.md5")   # md5 line uses a bare file name, as Odin expects
done
