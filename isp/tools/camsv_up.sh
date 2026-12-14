#!/bin/sh
# camsv_up.sh - K50 CAMSV 相机一键启动（模块栈 → 上电 → V4L2）
#
#   sh /root/camsv_up.sh            # 4000x3000 预览模式（约 29.8 fps）
#   sh /root/camsv_up.sh 60fps      # 4000x2256 @60fps 模式（约 56 fps）
#   sh /root/camsv_up.sh 1080p      # 1920x1080 @120fps 模式（约 114 fps）
#
# 顺序是关键，漏一步就出不来帧：
#   1) cam_* 电源/时钟栈  2) vb2 基础模块（zz_v80 不加载，漏了会 Unknown symbol）
#   3) zz_v80 传感器上电+CSI+首帧验证  4) cam_cap(v4l2_bin=1)  5) 设格式并自检
#
# 跑到 60fps 时还有第 6 步：驱动侧切 custom3 之后，必须再用 IMX582_MODE=custom3
# 重放一次传感器侧的 60fps 模式表 —— 只切驱动侧会出 0 帧。
MODE=${1:-preview}
M=/root/pkg/mods

mod_have() { tr '-' '_' < /proc/modules | grep -q "^$1 "; }

echo "== 1. camera power/clock stack"
for m in cam_ovl cam_genpd cam_clk2 cam_clk cam_clk3 cam_rails; do
	mod_have $m || insmod /root/$m.ko 2>/dev/null
	sleep 0.3
done

echo "== 2. v4l2/vb2 base modules"
for m in mc videodev v4l2-async v4l2-fwnode v4l2-cci \
         videobuf2-common videobuf2-memops videobuf2-v4l2 \
         videobuf2-dma-contig videobuf2-vmalloc; do
	mod_have $(echo $m | tr '-' '_') && continue
	[ -f "$M/$m.ko" ] && insmod "$M/$m.ko" 2>/dev/null
done

echo "== 3. sensor + CAMSV bring-up (zz_v80)"
nice -n 19 sh /root/zz_v80.sh >/tmp/camsv_bring.log 2>&1
grep -q "frame_ready  : 1" /tmp/camsv_bring.log && echo "   first frame OK" || echo "   !! first frame FAILED"

echo "== 4. reload cam_cap with v4l2 + native resolution"
rmmod cam_cap 2>/dev/null; sleep 1
# main_flip_v=1 main_mirror=1：IMX582 在主板上是 180° 倒装的，驱动默认值 0/0
# （"historic"）不做校正，出图上下颠倒。这两个参数合起来是 180° 旋转。
insmod /root/cam_cap.ko v4l2_enable=1 v4l2_bin=1 pipe_slots=3 pipeline=1 \
	main_flip_v=1 main_mirror=1 2>&1 | head -2
sleep 2

if [ "$MODE" = "1080p" ]; then
	echo "== 5. switch to 1920x1080 @120fps"
	echo "mode custom2 1" > /proc/camcap 2>/dev/null
	sleep 2
	IMX582_MODE=custom2 python3 /root/imx582_bring.py >/tmp/camsv_1080.log 2>&1
	grep -q "sensor_bring done" /tmp/camsv_1080.log && echo "   sensor table replayed" || echo "   !! sensor table failed"
	W=1920; H=1080; PARM="--set-parm=120"; WANT=4147200
elif [ "$MODE" = "60fps" ]; then
	echo "== 5. switch to 4000x2256 @60fps"
	echo "mode custom3 1" > /proc/camcap 2>/dev/null
	sleep 2
	IMX582_MODE=custom3 python3 /root/imx582_bring.py >/tmp/camsv_60.log 2>&1
	grep -q "sensor_bring done" /tmp/camsv_60.log && echo "   sensor table replayed" || echo "   !! sensor table failed"
	W=4000; H=2256; PARM="--set-parm=60"; WANT=18048000
else
	echo "== 5. replay the driver's built-in preview table (VTS 3300 -> 33 fps)"
	# 注意：/root/mode_preview.txt 里 VTS 是 3658（只有 30.0 fps），
	# 而驱动内置表是 VTS 3300（33.26 fps）。这里让驱动重放它自己那份，
	# 否则会白丢 10% 帧率。
	echo "mode preview 1" > /proc/camcap 2>/dev/null
	sleep 2
	W=4000; H=3000; PARM=""; WANT=24000000
fi

v4l2-ctl -d /dev/video0 --set-fmt-video=width=$W,height=$H,pixelformat=YUYV >/dev/null 2>&1

# 60fps 的帧间隔要在管线真正跑起来之后再设一次才会生效：切换模式后的第一次
# stream-on 仍按默认 30fps 的间隔走，所以先做一次很短的预热流，再设 parm。
if [ -n "$PARM" ]; then
	timeout 20 v4l2-ctl -d /dev/video0 --stream-mmap --stream-count=5 --stream-to=/dev/null >/dev/null 2>&1
	v4l2-ctl -d /dev/video0 $PARM >/dev/null 2>&1
fi

echo "== 6. verify (${W}x${H}, 120 frames - short runs read low while the pipeline ramps)"
S=$(date +%s%N)
timeout 40 v4l2-ctl -d /dev/video0 --stream-mmap --stream-count=120 --stream-to=/dev/null >/dev/null 2>&1
E=$(date +%s%N)
D=$(( (E-S)/1000000 ))
echo "   120 frames in ${D} ms  ($(awk "BEGIN{printf \"%.2f\", 120/($D/1000)}") fps)"
