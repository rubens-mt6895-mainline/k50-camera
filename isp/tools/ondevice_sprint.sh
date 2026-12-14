#!/bin/sh
# ondevice_sprint.sh —— 一次性上机跑完所有待验证项
#
#   sh /root/ondevice_sprint.sh            # 全跑
#   sh /root/ondevice_sprint.sh quick      # 只跑关键项（约 3 分钟）
#
# 前置：cam_cap.ko 已部署到 /root/cam_cap.ko（含 af_peak_pct / af_default_pos /
#       af_weight / ae_weight 四个新参数），camsv_up.sh 等脚本已在 /root。
#
# 设计原则：设备时间贵，每一项都产出可直接判读的数字，失败也继续往下跑。
set -u
MODE=${1:-full}
OK=0; BAD=0
say() { echo "$*"; }
pass() { OK=$((OK+1)); say "  [PASS] $*"; }
fail() { BAD=$((BAD+1)); say "  [FAIL] $*"; }
have() { tr '-' '_' < /proc/modules | grep -q "^$1 "; }

say "=== ondevice_sprint $(date '+%F %T')  bat=$(cat /sys/class/power_supply/bq28z610-0/capacity)%"

# ---------- 0. 熄屏纪律 + 基础环境 ----------
echo 0 > /sys/class/backlight/l11a/brightness 2>/dev/null
echo 4 > /proc/sys/kernel/printk

# ---------- 1. 新参数是否真的存在 ----------
say "=== 1. cam_cap 新参数"
for p in af_peak_pct af_default_pos af_weight ae_weight; do
	if modinfo /root/cam_cap.ko 2>/dev/null | grep -q "parm:.*\b$p:"; then
		pass "参数 $p 存在"
	else
		fail "参数 $p 缺失（cam_cap.ko 不是新版本？）"
	fi
done

# ---------- 2. 完整上电 ----------
say "=== 2. 上电（camsv_up.sh）"
sh /root/camsv_up.sh >/tmp/sprint_up.log 2>&1
if grep -q "sensor table replayed\|replay the driver" /tmp/sprint_up.log; then
	pass "上电脚本跑到模式设置"
else
	fail "上电脚本异常，见 /tmp/sprint_up.log"
fi
[ -e /dev/video0 ] && pass "/dev/video0 存在" || fail "/dev/video0 缺失"

# ---------- 3. 对焦修复：平坦场景是否走默认位置 ----------
say "=== 3. 对焦修复（平坦场景）"
dmesg -C
insmod /root/cam_cap.ko >/dev/null 2>&1 || true
# 触发一次自动扫描，看日志里是 normal peak 还是 no texture
timeout 30 v4l2-ctl -d /dev/video0 --stream-mmap --stream-count=60 --stream-to=/dev/null >/dev/null 2>&1
sleep 1
if dmesg | grep -q "no texture -- default"; then
	pass "平坦场景被判为无纹理，镜头走 af_default_pos"
elif dmesg | grep -qE "cam_af: scan [0-9]+ done"; then
	say "  [INFO] 扫描找到了峰值（场景可能有纹理）——正常"
	pass "对比度扫描完成（有峰值）"
else
	fail "没有看到 AF 扫描日志（af_trace 是否为 0？）"
fi
dmesg | grep -E "cam_af: scan" | tail -3 | sed 's/^/    /'

# ---------- 3.5 af_peak_pct A/B：默认开会不会误判正常场景 ----------
say "=== 3.5 af_peak_pct A/B（这是本轮最该看的一项）"
say "    用同一个有纹理的场景，分别以 af_peak_pct=0（旧行为）和 8（新默认）各扫一次"
for PCT in 0 8; do
	rmmod cam_cap 2>/dev/null; sleep 1
	insmod /root/cam_cap.ko v4l2_enable=1 v4l2_bin=1 v4l2_src_stride=8000 \
		pipe_slots=3 pipeline=1 ae_enable=1 af_trace=1 af_peak_pct=$PCT \
		main_flip_v=1 main_mirror=1 2>/dev/null
	sleep 2
	dmesg -C
	timeout 30 v4l2-ctl -d /dev/video0 --stream-mmap --stream-count=80 \
		--stream-to=/dev/null >/dev/null 2>&1
	sleep 1
	R=$(dmesg | grep -E "cam_af: scan [0-9]+ (done|peak)" | tail -1)
	N=$(dmesg | grep -c "no texture")
	say "    af_peak_pct=$PCT → $R   (无纹理判定 $N 次)"
	if [ "$PCT" = "8" ] && [ "$N" -gt 0 ]; then
		say "    !! 若场景是有纹理的，说明 8% 太严，需要调低"
	fi
done
# 恢复默认
rmmod cam_cap 2>/dev/null; sleep 1
insmod /root/cam_cap.ko v4l2_enable=1 v4l2_bin=1 v4l2_src_stride=8000 \
	pipe_slots=3 pipeline=1 main_flip_v=1 main_mirror=1 2>/dev/null
sleep 1

# ---------- 4. af_default_pos 五点扫描 ----------
if [ "$MODE" = "full" ]; then
	say "=== 4. af_default_pos 五点（量化哪一档最清楚）"
	for pos in 0 256 512 768 1023; do
		rmmod cam_cap 2>/dev/null; sleep 1
		insmod /root/cam_cap.ko v4l2_enable=1 v4l2_bin=1 v4l2_src_stride=8000 \
			pipe_slots=3 pipeline=1 ae_enable=1 af_auto=0 af_pos=$pos 2>/dev/null
		sleep 2
		timeout 25 v4l2-ctl -d /dev/video0 \
			--set-fmt-video=width=4000,height=3000,pixelformat=YUYV >/dev/null 2>&1
		timeout 25 v4l2-ctl -d /dev/video0 --stream-mmap --stream-count=2 \
			--stream-to=/root/afpos_$pos.yuv >/dev/null 2>&1
		B=$(stat -c%s /root/afpos_$pos.yuv 2>/dev/null || echo 0)
		if [ "$B" = 48000000 ]; then
			say "  pos=$pos 抓到 2 帧，用 Tenengrad 比较:"
			python3 - "$pos" <<'PY' 2>/dev/null || say "    (python 不可用，跳过量化)"
import sys, math
pos=sys.argv[1]
d=open('/root/afpos_%s.yuv'%pos,'rb').read(4000*3000*2)
W,H=4000,3000
# Tenengrad on the Y plane, central 1000x1000
ys=lambda x,y: d[(y*W+x)*2]
tot=0.0; n=0
for y in range(1500,2500,4):
    for x in range(1500,2500,4):
        gx=abs(ys(x+2,y)-ys(x-2,y)); gy=abs(ys(x,y+2)-ys(x,y-2))
        tot+=math.hypot(gx,gy); n+=1
print("    pos=%s  Tenengrad(中央)=%.1f" % (pos, tot/n))
PY
		else
			fail "pos=$pos 抓帧失败（$B 字节）"
		fi
		rm -f /root/afpos_$pos.yuv
	done
fi

# ---------- 5. 三模式帧率回归 ----------
if [ "$MODE" = "full" ]; then
	say "=== 5. 三模式帧率（15s 窗口 + 字节精确）"
	for M in "" "60fps" "1080p"; do
		L=${M:-preview}
		sh /root/camsv_up.sh $M >/dev/null 2>&1
		T0=$(date +%s%N)
		timeout 40 v4l2-ctl -d /dev/video0 --stream-mmap --stream-count=480 \
			--stream-to=/root/sprint.raw >/dev/null 2>&1
		T1=$(date +%s%N)
		MS=$(( (T1-T0)/1000000 )); B=$(stat -c%s /root/sprint.raw 2>/dev/null || echo 0)
		rm -f /root/sprint.raw
		FPS=$(awk "BEGIN{printf \"%.2f\", 480/($MS/1000)}")
		say "  $L: 480 帧 / ${MS}ms = $FPS fps, $B 字节"
		awk "BEGIN{exit !($FPS >= 28)}" && pass "$L ≥28fps" || fail "$L <28fps"
	done
fi

# ---------- 6. 停开流 ----------
say "=== 6. 停开流 10 轮"
sh /root/camsv_up.sh >/dev/null 2>&1
n=0
for i in $(seq 1 10); do
	timeout 20 v4l2-ctl -d /dev/video0 --stream-mmap --stream-count=20 \
		--stream-to=/dev/null >/dev/null 2>&1 && n=$((n+1))
done
say "  通过 $n/10"
[ "$n" -ge 9 ] && pass "停开流" || fail "停开流"

# ---------- 7. 取向（180 度） ----------
say "=== 7. 朝向（人工确认）"
timeout 20 v4l2-ctl -d /dev/video0 --stream-mmap --stream-count=1 \
	--stream-to=/root/orient.yuv >/dev/null 2>&1
python3 - <<'PY' 2>/dev/null || say "  (python 不可用，请人工看图)"
d=open('/root/orient.yuv','rb').read(4000*3000*2)
W=4000
# 比较左上 1/4 与右上 1/4 的亮度：修正后暗区应在右上
def mean_region(x0,y0,w,h):
    s=0;n=0
    for y in range(y0,y0+h,8):
        for x in range(x0,x0+w,8):
            s+=d[(y*W+x)*2]; n+=1
    return s/n
ul=mean_region(0,0,1000,750); ur=mean_region(3000,0,1000,750)
print("    左上亮度 %.0f  右上亮度 %.0f  ⇒ %s" % (ul, ur, "暗区在右上（朝向正确）" if ur<ul else "暗区不在右上（朝向可疑）"))
PY
rm -f /root/orient.yuv

# ---------- 收尾：写一份可读摘要 ----------
REPORT=/root/ondevice_sprint_report.txt
{
	echo "=== K50 CAMSV 上机验收摘要 ==="
	echo "时间: $(date '+%F %T')"
	echo "电量: $(cat /sys/class/power_supply/bq28z610-0/capacity)%"
	echo "内核: $(uname -r)"
	echo "cam_cap: $(md5sum /root/cam_cap.ko 2>/dev/null | cut -c1-12)"
	echo "结果: PASS $OK / FAIL $BAD"
	echo
	echo "--- AF 扫描日志（判读 af_peak_pct 是否误判）---"
	dmesg | grep -E "cam_af: (scan|coarse|fine)" | tail -20
	echo
	echo "--- AE 日志（若开了 ae_trace）---"
	dmesg | grep -E "cam_ae:" | tail -10
} > "$REPORT" 2>&1
say "=== 结果: PASS $OK / FAIL $BAD"
say "    摘要已写入 $REPORT（可直接 cat 查看）"
echo 0 > /sys/class/backlight/l11a/brightness 2>/dev/null
say "    已熄屏。电量 $(cat /sys/class/power_supply/bq28z610-0/capacity)%"
