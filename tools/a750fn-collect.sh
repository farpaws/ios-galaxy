#!/system/bin/sh
# Collect the hardware facts needed for the A750FN (Galaxy A7 2018, Exynos 7885) iOS port.
# Run on the phone as root (adb shell, then su; or a root terminal app):
#   sh /sdcard/a750fn-collect.sh
# Output: /sdcard/a750fn-collect.txt  (send that file back; read-only, changes nothing)
# Deliberately NOT collected: serial number, IMEI, MAC addresses, eMMC CID, accounts.
OUT=/sdcard/a750fn-collect.txt
: > "$OUT"
if [ "$(id -u)" != "0" ]; then
  echo "WARNING: not root. /proc/iomem, dmesg, partitions, framebuffer and the device tree will be empty."
  echo "Run from a recovery adb shell, or via su, and re-run."
fi
sec() { printf '\n===== %s =====\n' "$1" >> "$OUT"; }
run() { sec "$*"; "$@" >> "$OUT" 2>&1; }
cat_f() { sec "cat $1"; cat "$1" >> "$OUT" 2>&1; }

sec "id"; id >> "$OUT" 2>&1
for p in ro.product.model ro.product.device ro.boot.bootloader ro.build.version.release \
         ro.boot.flash.locked ro.boot.verifiedbootstate ro.boot.warranty_bit \
         ro.boot.em.status ro.oem_unlock_supported sys.oem_unlock_allowed ro.hardware ro.board.platform; do
  printf '%s=%s\n' "$p" "$(getprop $p)" >> "$OUT"
done

cat_f /proc/iomem
cat_f /proc/meminfo
cat_f /proc/cpuinfo
cat_f /proc/cmdline
cat_f /proc/interrupts
cat_f /proc/partitions
run ls -l /dev/block/platform
run ls -l /dev/block/by-name
for d in /dev/block/platform/*/by-name; do run ls -l "$d"; done

sec "cpu max freq"
for c in /sys/devices/system/cpu/cpu[0-7]; do
  printf '%s max=%s\n' "$c" "$(cat $c/cpufreq/cpuinfo_max_freq 2>/dev/null)" >> "$OUT"
done
sec "cpu mpidr (if exposed)"
for c in /sys/devices/system/cpu/cpu[0-7]; do
  printf '%s %s\n' "$c" "$(cat $c/regs/identification/midr_el1 2>/dev/null)" >> "$OUT"
done

sec "mmc hosts"
for h in /sys/class/mmc_host/*; do
  echo "$h -> $(readlink $h)" >> "$OUT"
  for f in ios; do cat "$h/../$f" 2>/dev/null >> "$OUT"; done
done
cat_f /sys/kernel/debug/mmc0/ios
sec "mmcblk0 device"
for f in name type manfid oemid date fwrev hwrev rev life_time pre_eol_info enhanced_area_offset; do
  printf '%s=%s\n' "$f" "$(cat /sys/block/mmcblk0/device/$f 2>/dev/null)" >> "$OUT"
done
cat_f /sys/block/mmcblk0/size

sec "framebuffer"
for f in virtual_size bits_per_pixel stride name modes; do
  printf '%s=%s\n' "$f" "$(cat /sys/class/graphics/fb0/$f 2>/dev/null)" >> "$OUT"
done
cat_f /proc/fb

sec "dmesg (hardware lines only)"
dmesg 2>/dev/null | grep -i -E "gic|arch_timer|psci|dwmmc|mmc0|mmcblk|fmp|smu|decon|dsim|panel|touch|input:|sec_ts|stm|melfas|zinitix|fts|uart|serial|memblock|reserved|cma|iommu|sysmmu|pmic|s2mpu|s2mps" | head -400 >> "$OUT"

sec "device tree (names only)"
find /proc/device-tree -maxdepth 2 2>/dev/null | head -300 >> "$OUT"

# Whole device tree as a tarball, if tar exists (no personal data in it)
if command -v tar >/dev/null 2>&1; then
  tar -C /proc/device-tree -cf /sdcard/a750fn-device-tree.tar . 2>/dev/null
  echo "also wrote /sdcard/a750fn-device-tree.tar" >> "$OUT"
fi
echo "done: $OUT"
