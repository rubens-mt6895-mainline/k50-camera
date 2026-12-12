#!/bin/bash
# K50 色彩一次性检查：采集 -> 取回 -> 通道统计 -> 与参考图对照
#
# 目的：色彩这一项目前唯一的阻塞是"拍摄场景没有光"（镜头被遮挡或环境太暗）。
# 一旦有一次光照正常的采集，用这条命令就能一次性得到：
#   - BGGR 四相位均值与所需的灰世界增益
#   - 每通道偏色 dB（判断"偏多少"）
#   - 与厂商参考图的直方图交集与均值差（判断"像不像"）
#
# 用法（在主机上）：
#   ./color_capture.sh                      # 默认 12 帧，参考 logs/hyperos/s1.png
#   ./color_capture.sh 30                   # 自定义帧数
#   ./color_capture.sh 12 other.png         # 自定义参考图
#
# 注意：设备须先干净重启（否则 bringup 会 1 秒返回 0/0，见状态汇总 §七点五）。

set -u
N="${1:-12}"
REF="${2:-logs/hyperos/s1.png}"
TMP=/tmp/k50color.bin
HOSTBIN=frames/color_capture.bin

echo "== 1/4 熄屏 + 采集 =="
ssh k50 'echo "backlight:0|0" > /sys/kernel/debug/mtkfb 2>/dev/null' 2>/dev/null
ssh k50 "timeout $((N / 2 + 120)) /root/v4l2cap /dev/video4 $N 4000 3000 BG10 8 $TMP 2>&1 | tail -2"

echo
echo "== 2/4 取回 =="
mkdir -p "$(dirname "$HOSTBIN")"
if scp -q "k50:$TMP" "$HOSTBIN" 2>/dev/null && [ -s "$HOSTBIN" ]; then
	echo "ok: $HOSTBIN ($(stat -c%s "$HOSTBIN") bytes)"
else
	echo "失败：没能取回帧（设备可能没出帧，先按状态汇总 §七点五 干净重启）"
	exit 1
fi

echo
echo "== 3/4 完整性 + 通道统计 =="
python3 tools/raw10_decode.py "$HOSTBIN" --check | tail -2
python3 tools/color_align.py "$HOSTBIN" --stats

echo
echo "== 4/4 与参考图对照 =="
if [ -f "$REF" ]; then
	python3 tools/color_align.py "$HOSTBIN" --compare "$REF"
	echo
	echo "判读：hist_intersection 越接近 1.000 越像；"
	echo "      但它同时受场景内容影响，只有\"同一场景\"的对照才有意义。"
else
	echo "参考图不存在：$REF"
fi
