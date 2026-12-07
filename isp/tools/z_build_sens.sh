#!/bin/bash
# 构建 K50 ISP 线的传感器模块（mainline 驱动，取自 MT6895-Mainline PR#18）
# 用法：K=<内核树> OUT=<产物目录> SRC=<src_sens> bash z_build_sens.sh
set -u
K=${K:-/home/luis/work/k50-wt-0b8dd2e}
SRC=${SRC:-/mnt/d/K50-Debian/src_sens}
OUT=${OUT:-/mnt/d/K50-Debian/out/sens}

echo "K=$K  SRC=$SRC  OUT=$OUT"
[ -d "$K" ] || { echo "no kernel tree: $K"; exit 1; }

rm -rf "$OUT"; mkdir -p "$OUT"
cp -a "$SRC"/. "$OUT"/
sed -i 's/\r$//' "$OUT"/*.c "$OUT"/Makefile 2>/dev/null

make -C "$K" M="$OUT" ARCH=arm64 LLVM=1 KBUILD_MODPOST_WARN=1 modules 2>&1 | tail -25
rc=${PIPESTATUS[0]}
echo "make rc=$rc"
echo "--- products ---"
ls -l "$OUT"/*.ko 2>/dev/null || echo "(no .ko)"
for f in "$OUT"/*.ko; do
  [ -e "$f" ] || continue
  echo "$(basename "$f"): vermagic=$(modinfo -F vermagic "$f" 2>/dev/null)"
done
exit $rc
