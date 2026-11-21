#!/system/bin/sh
# Read-only backup of the small partitions of a Galaxy A7 (2018) SM-A750FN before any
# boot experiment. Run as root:  sh /sdcard/a750fn-backup.sh
# Writes /sdcard/a750fn-backup/*.img and SHA256SUMS.txt (about 100 MB). Changes nothing.
# KEEP THESE FILES PRIVATE: EFS/CPEFS/m9kefs* contain your IMEI and radio calibration.
D=/sdcard/a750fn-backup
BY=/dev/block/platform/13500000.dwmmc0/by-name
if [ "$(id -u)" != "0" ]; then echo "Not root, aborting."; exit 1; fi
mkdir -p "$D"
for p in BOOT RECOVERY DTBO EFS CPEFS m9kefs1 m9kefs2 m9kefs3 PERSISTENT PARAM BOTA0 BOTA1 CM NA; do
  if dd if="$BY/$p" of="$D/$p.img" bs=4096 2>/dev/null; then echo "ok    $p"; else echo "FAIL  $p"; fi
done
for b in boot0 boot1; do
  if dd if=/dev/block/mmcblk0$b of="$D/mmcblk0$b.img" bs=4096 2>/dev/null; then echo "ok    mmcblk0$b"; else echo "FAIL  mmcblk0$b"; fi
done
cd "$D" && sha256sum *.img > SHA256SUMS.txt
# verify the most important one: BOOT on the phone must equal the copy we just made
a=$(sha256sum "$BY/BOOT" | cut -d' ' -f1); b=$(sha256sum "$D/BOOT.img" | cut -d' ' -f1)
if [ "$a" = "$b" ]; then echo "BOOT verified"; else echo "BOOT MISMATCH - do not continue"; fi
ls -l "$D"
echo "done. Copy $D to your computer, e.g.: adb pull $D"
