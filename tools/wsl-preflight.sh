#!/bin/bash
# Check that this Linux (WSL2 or a VM) can run tools/mkiosroot.sh, which builds the iOS root image.
# It needs: sudo, a case-sensitive Linux file system with lots of free space, FUSE (for apfs-fuse),
# loop devices, and a kernel that can mount a journaled HFS+ image read-write (mount -t hfsplus).
#   bash tools/wsl-preflight.sh [WORKDIR]      (default WORKDIR = your home directory)
# Changes nothing except a few temporary files (about 64 MB) that it removes again.
dir=${1:-$HOME}
fail=0; warn=0
ok()   { printf '  [ ok ] %s\n' "$*"; }
bad()  { printf '  [FAIL] %s\n' "$*"; fail=$((fail+1)); }
note() { printf '  [warn] %s\n' "$*"; warn=$((warn+1)); }

echo "kernel: $(uname -r)"
case "$(uname -r)" in *[Mm]icrosoft*|*WSL*) echo "running under WSL";; esac

echo "work directory: $dir"
case "$(readlink -f "$dir")" in /mnt/*) bad "work directory is on the Windows drive (/mnt/...): use your Linux home instead (slow and loop mounts are unreliable there)";; *) ok "work directory is on the Linux file system";; esac
avail=$(df -BG --output=avail "$dir" 2>/dev/null | tail -1 | tr -dc '0-9')
if [ -n "$avail" ] && [ "$avail" -ge 60 ]; then ok "free space ${avail} GB (need about 60 GB)"; else bad "free space ${avail:-unknown} GB, need about 60 GB (IPSW 6 GB + extracted images 8 GB + root image 16 GB + spare)"; fi

echo "tools:"
for c in git python3 rsync unzip sudo mkfs.hfsplus fsck.hfsplus cmake g++ make; do
  if command -v "$c" >/dev/null 2>&1; then ok "$c"; else bad "$c is missing"; fi
done
if command -v apfs-fuse >/dev/null 2>&1; then ok "apfs-fuse"; else note "apfs-fuse not installed yet (built from source, see the end)"; fi

echo "kernel features:"
if [ -c /dev/fuse ]; then ok "/dev/fuse"; else bad "/dev/fuse missing (FUSE not available)"; fi
if sudo -n true 2>/dev/null || sudo true; then ok "sudo works"; else bad "sudo does not work"; fi
if sudo losetup -f >/dev/null 2>&1; then ok "loop devices"; else bad "no loop devices (losetup -f failed)"; fi

echo "journaled HFS+ read-write mount test (this is the one WSL often fails):"
if command -v mkfs.hfsplus >/dev/null 2>&1; then
  t=$(mktemp -d "$dir/.hfstest.XXXXXX")
  truncate -s 64M "$t/test.img"
  if mkfs.hfsplus -s -J -v test "$t/test.img" >/dev/null 2>&1; then
    mkdir "$t/mnt"
    if sudo mount -t hfsplus -o loop,force "$t/test.img" "$t/mnt" 2>"$t/err"; then
      if echo hello | sudo tee "$t/mnt/hello.txt" >/dev/null && [ "$(sudo cat "$t/mnt/hello.txt")" = hello ]; then ok "mounted, wrote and read a file on HFS+"; else bad "mounted HFS+ but could not write a file"; fi
      sudo umount "$t/mnt"
    else
      bad "cannot mount HFS+: $(head -c 200 "$t/err")"
      echo "         (the WSL2 kernel may lack the hfsplus module: use a Linux VM or a custom WSL kernel)"
    fi
  else
    bad "mkfs.hfsplus failed on the test image"
  fi
  sudo rm -rf "$t"
else
  bad "skipped: mkfs.hfsplus (package hfsprogs) is missing"
fi

echo
if [ "$fail" -eq 0 ]; then echo "RESULT: all checks passed ($warn warning(s))."; else echo "RESULT: $fail check(s) FAILED. Send me this whole output."; fi
cat <<'TXT'

Install the missing packages (Ubuntu/Debian):
  sudo apt update && sudo apt install -y git python3 rsync unzip hfsprogs cmake g++ make \
       fuse3 libfuse3-dev bzip2 libbz2-dev libattr1-dev zlib1g-dev
Build apfs-fuse (needed later, for reading the IPSW's APFS images):
  git clone --recursive https://github.com/sgan81/apfs-fuse.git ~/apfs-fuse
  cd ~/apfs-fuse && mkdir build && cd build && cmake .. && make -j4 && sudo cp apfs-fuse /usr/local/bin/
TXT
exit "$fail"
