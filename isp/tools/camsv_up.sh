#!/bin/sh
# camsv_up.sh - K50 CAMSV 相机一键启动（模块栈 → 上电 → V4L2）
# 用法: sh /root/camsv_up.sh [模式名，默认 preview]
MODE=${1:-preview}
M=/root/pkg/mods

echo "== 1. camera power/clock stack"
for m in cam_ovl cam_genpd cam_clk2 cam_clk cam_clk3 cam_rails; do
	tr '-' '_' < /proc/modules | grep -q "^$m " || insmod /root/$m.ko 2>/dev/null
	sleep 0.3
done

echo "== 2. v4l2/vb2 base modules (cam_cap needs them)"
for m in mc videodev v4l2-async v4l2-fwnode v4l2-cci \
         videobuf2-common videobuf2-memops videobuf2-v4l2 \
         videobuf2-dma-contig videobuf2-vmalloc; do
	mu=$(echo "$m" | tr '-' '_')
	tr '-' '_' < /proc/modules | grep -q "^$mu " && continue
	[ -f "$M/$m.ko" ] && insmod "$M/$m.ko" 2>/dev/null
done

echo "== 3. sensor + CAMSV bring-up (zz_v80)"
nice -n 19 sh /root/zz_v80.sh >/tmp/camsv_bring.log 2>&1
grep -q "frame_ready  : 1" /tmp/camsv_bring.log && echo "   first frame OK" || echo "   !! first frame FAILED"

echo "== 4. reload cam_cap with v4l2 + native resolution"
rmmod cam_cap 2>/dev/null; sleep 1
insmod /root/cam_cap.ko v4l2_enable=1 v4l2_bin=1 pipe_slots=3 pipeline=1 2>&1 | head -2
sleep 2

[ "$MODE" != preview ] && { echo "mode $MODE 1" > /proc/camcap 2>/dev/null; sleep 1; }

echo "== 5. format + verify"
v4l2-ctl -d /dev/video0 --set-fmt-video=width=4000,height=3000,pixelformat=YUYV >/dev/null 2>&1
S=$(date +%s%N)
timeout 40 v4l2-ctl -d /dev/video0 --stream-mmap --stream-count=20 --stream-to=/tmp/camsv_chk.raw >/dev/null 2>&1
E=$(date +%s%N)
B=$(stat -c%s /tmp/camsv_chk.raw 2>/dev/null || echo 0)
D=$(( (E-S)/1000000 ))
echo "   20 frames: ${B} bytes in ${D} ms  ($(( B / 24000000 )) frames)"
[ "$B" = 480000000 ] && echo "   READY" || echo "   !! expected 480000000 bytes"
