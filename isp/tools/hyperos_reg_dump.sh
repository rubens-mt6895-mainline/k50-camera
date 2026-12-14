#!/bin/bash
# hyperos_reg_dump.sh —— 在 HyperOS 侧 dump IMX582 寄存器（找 PD/VC2 使能位）
#
# 前提：设备已切到 HyperOS、网络 adb 可达、已 root（KernelSU）。
# 用法: ./hyperos_reg_dump.sh <adb序列号或IP:端口>
#
# 做的事：推静态 i2cdump → 起相机 → 等对焦稳定 → dump 0x0100..0x021F 与 0x0300..0x036F
#        （覆盖格式/曝光/增益/时序寄存器），拉回 logs/hyperos/
#
# 拿到 dump 后与 Debian 侧对比：
#   Debian 侧: i2ctransfer -f -y 10 w2@0x10 0x01 0x12 r1   （逐个读）
#   或直接用本仓库的 tools/i2cdump_android 在 Debian 上跑（同一套地址）
set -u
TARGET=${1:?用法: $0 <adb target>}
ADB=/home/luis/tools/platform-tools/adb
HERE=$(cd "$(dirname "$0")" && pwd)
OUT=$HERE/../logs/hyperos
TOOL=$HERE/../out/i2cdump_android
mkdir -p "$OUT"
A="$ADB -s $TARGET"

[ -f "$TOOL" ] || { echo "缺 $TOOL（先 make: aarch64-linux-gnu-gcc -static）"; exit 2; }

echo "== 0. 连设备"
$A wait-for-device || { echo "adb 不可用"; exit 3; }
$A root >/dev/null 2>&1 || true
sleep 1

echo "== 1. 推工具"
$A push "$TOOL" /data/local/tmp/i2cdump >/dev/null || { echo "push 失败"; exit 4; }
$A shell 'chmod 755 /data/local/tmp/i2cdump'

echo "== 2. 起相机并唤醒"
$A shell 'svc power stayon true; input keyevent 224; input keyevent 82' >/dev/null 2>&1
$A shell 'am start -a android.media.action.STILL_IMAGE_CAMERA' >/dev/null 2>&1
sleep 6

echo "== 3. 等对焦稳定（8 秒）"
sleep 8

echo "== 4. dump 寄存器"
TAG=$(date +%H%M%S)
for rng in "0x0100 0x021f" "0x0300 0x036f"; do
	set -- $rng
	f=$OUT/hyperos_${1}_${2}_${TAG}.txt
	$A shell "su -c '/data/local/tmp/i2cdump 10 0x10 $1 $2'" > "$f" 2>/dev/null
	n=$(grep -c '^0x' "$f" 2>/dev/null || echo 0)
	echo "   $1..$2 -> $f  ($n 条)"
done

echo "== 5. 同时记录运行中的 sensor 模式信息"
$A shell 'dumpsys media.camera 2>/dev/null | head -60' > "$OUT/hyperos_mediacam_${TAG}.txt" 2>/dev/null

echo
echo "完成。下一步：把 Debian 侧同一范围的读回也 dump 一份，然后 diff。"
echo "  Debian: for a in \$(seq 0x100 0x21f); do ...; done   （或用同一份 i2cdump）"
