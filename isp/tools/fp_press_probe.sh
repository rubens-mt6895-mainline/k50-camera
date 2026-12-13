#!/bin/bash
# fp_press_probe.sh -- 手指按压检测实验（root 运行；只测量，不录入、不改任何数据）
#
# 目的：确认“手指按下”到底能不能在 INT 线（GPIO136 / SCP_EINT_FPS）上被看见。
#   已知：传感器一启动，INT 就以约 50 Hz 自走（与是否按手指无关）；
#         SCREEN_OFF(1018)、TA 的 switch_mode 都还没能把它停下来。
#   现在测：按手指的那 5 秒里，INT 频率和引脚高电平占空比会不会变。
#   变（停/变快/占空比跳变）= 有戏，可以据此做“免回车”检测；
#   不变 = 这条线在我们的固件状态下拿不到按压信息（得换方案）。
#
# 结果写到 /home/k50/fp_press_probe.txt（konsole 里 tail -f 给 Luis 看）。
OUT=/home/k50/fp_press_probe.txt
LOG=/root/fp_press_probe_daemon.log

: > "$OUT"; chmod 644 "$OUT"
w() { printf '%s\n' "$*" >> "$OUT"; }

irq_count() {
	awk '/spi0.0/ {s=0; seen=0;
		for(i=1;i<=NF;i++){ if($i=="mt-eint") break;
			if(seen && $i ~ /^[0-9]+$/) s+=$i;
			if($i ~ /:$/) seen=1 }
		print s}' /proc/interrupts
}
lvl() {
	awk '/gpio-136/ {for(i=1;i<=NF;i++) if($i=="hi"||$i=="lo"){print $i; exit}}' \
		/sys/kernel/debug/gpio
}

w "=== 指纹按压检测实验（只测量：不录入、不改任何数据）==="
w ""
w "正在启动传感器（约 16 秒，请稍等）..."
systemctl stop goodix-fprintd 2>/dev/null
pkill -x ta_host.v89 2>/dev/null
pkill -x ta_host.v88 2>/dev/null
sleep 1
cd /opt/goodixta || exit 1
TA_ROUND_MS=6000 TA_ARM_SETTLE_MS=1000 TA_STATE_FILE=/tmp/goodix-fp.state \
	TA_LOG_LEVEL=3 GOODIXTA_QUIET=1 setsid \
	/root/ta_host.v89 ta/goodixfp.ta d >"$LOG" 2>&1 &
sleep 16
w "传感器已启动（INT 累计 $(irq_count)）。"
w ""
for i in 5 4 3 2 1; do w "  准备 $i ..."; sleep 1; done
w ""
w ">>> GO：现在把手指按在传感器上，保持 5 秒，然后完全抬起 <<<"
w ""
prev=$(irq_count)
for t in $(seq 1 30); do
	s_hi=0; s_tot=0
	end=$(( $(date +%s%N) / 1000000 + 1000 ))
	while [ $(( $(date +%s%N) / 1000000 )) -lt $end ]; do
		l=$(lvl)
		if [ "$l" = "hi" ]; then s_hi=$((s_hi + 1)); fi
		s_tot=$((s_tot + 1))
	done
	now=$(irq_count); d=$((now - prev)); prev=$now
	pc=0
	if [ "$s_tot" -gt 0 ]; then pc=$((s_hi * 100 / s_tot)); fi
	w "  t=$(printf '%2d' "$t")s   INT=${d}/s   引脚 hi=${s_hi}/${s_tot} (${pc}%)"
	if [ "$t" -eq 12 ]; then
		w "  （已经 12 秒：按满 5 秒的话现在可以抬起了）"
	fi
done
w ""
w "=== 结束 ==="
w "守护进程本次 get user id 次数: $(grep -c 'get user id' "$LOG" 2>/dev/null)"
w "（本次运行没有录入或保存任何数据）"
