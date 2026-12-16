#!/bin/sh
# pd_probe.sh —— 直接试探 PD 通道是否在出数据（VC2 / DT 0x36）
#
#   sh /root/pd_probe.sh            # 探测
#
# 原理：route_vc/route_dt 是 insmod 时参数（0444，运行时不可改），
#      所以改路由必须重载模块。厂商注释（IMX586 同门）写明
#      "VC2 for PDAF(DT=0X36), unit : 10bit"。
#
# 安全：无论成败，最后都会恢复成标准路由（VC0 / DT 0x2b）并重新上电。
#
# 判读：
#   抓到非零帧      → PD 通道在出数据，继续用 tools/pd_phase.py 分析
#   抓不到帧        → 传感器没开 PD 输出，需要那条使能寄存器（见文档 §11）
#   抓到但尺寸异常  → 路由到了别的东西，检查 DT/位数
set -u
KO=/root/cam_cap.ko
say() { echo "$*"; }

restore() {
	say "== 恢复标准路由（VC0 / DT 0x2b）"
	rmmod cam_cap 2>/dev/null
	sleep 1
	insmod $KO v4l2_enable=1 v4l2_bin=1 pipe_slots=3 pipeline=1 \
		main_flip_v=1 main_mirror=1 2>/dev/null
	sleep 1
	say "   已恢复"
}
trap restore EXIT INT TERM

say "=== 0. 确保相机已上电（刚重启后 /dev/video0 还不存在）"
if [ ! -e /dev/video0 ]; then
	say "   /dev/video0 不在，先跑 camsv_up.sh"
	sh /root/camsv_up.sh >/tmp/pd_probe_up.log 2>&1
fi
if [ ! -e /dev/video0 ]; then
	say "   !! 上电失败，见 /tmp/pd_probe_up.log"
	exit 1
fi
say "   /dev/video0 就绪"

say "=== 1. 当前主图基线（确认相机本身是好的）"
rm -f /root/pd_baseline.yuv
timeout 25 v4l2-ctl -d /dev/video0 --stream-mmap --stream-count=2 \
	--stream-to=/root/pd_baseline.yuv >/dev/null 2>&1
B=$(stat -c%s /root/pd_baseline.yuv 2>/dev/null || echo 0)
say "   基线 2 帧 = $B 字节"
rm -f /root/pd_baseline.yuv
if [ "$B" != 48000000 ]; then
	say "   !! 基线不正常，先别探 PD。退出。"
	exit 1
fi

say "=== 2. 重载模块，路由切到 VC2 / DT 0x36"
rmmod cam_cap 2>/dev/null
sleep 1
insmod $KO v4l2_enable=1 v4l2_bin=1 pipe_slots=3 pipeline=1 \
	route_vc=2 route_dt=0x36 main_flip_v=1 main_mirror=1 2>/dev/null
sleep 2

say "=== 3. 尝试抓帧"
rm -f /root/pd_frame.bin
dmesg -C
timeout 30 v4l2-ctl -d /dev/video0 --stream-mmap --stream-count=2 \
	--stream-to=/root/pd_frame.bin >/dev/null 2>&1
B=$(stat -c%s /root/pd_frame.bin 2>/dev/null || echo 0)
say "   抓到 $B 字节"

if [ "$B" -gt 0 ] 2>/dev/null; then
	say "   ✓ PD 通道有数据！分析 L/R 均值是否接近（应差 <10%）："
	python3 /root/pd_phase.py /root/pd_frame.bin --bits 10 --geom 4000x3000 2>&1 | head -5
	cp /root/pd_frame.bin /root/pd_frame_keep.bin
	say "   帧已保留在 /root/pd_frame_keep.bin"
else
	say "   ✗ 没有数据 —— 传感器没有输出 PD 通道。"
	say "     需要那条使能寄存器：上机时跑 tools/hyperos_reg_dump.sh 采 HyperOS 的配置来 diff。"
	dmesg | grep -iE "route:|arm:" | tail -4 | sed 's/^/     /'
fi
rm -f /root/pd_frame.bin
# trap 会恢复路由
