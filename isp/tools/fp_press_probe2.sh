#!/bin/bash
# fp_press_probe2.sh -- 按压检测实验 2：传感器 armed 且空闲（不发 1016），
# 只测 INT 线在“手指按住 / 抬起”时的变化。200ms 一个采样窗口，共 60 秒。
# 结果给 konsole 里 tail -f 的窗口看：/home/k50/fp_press_probe.txt
OUT=/home/k50/fp_press_probe.txt
LOG=/root/fp_probe_idle.log
INS=">>> 请做三组：按住 3 秒 → 完全抬起 → 停 2 秒 → 再按住 3 秒 …… 共三组 <<<"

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

systemctl stop goodix-fprintd 2>/dev/null
pkill -x ta_host.v89 2>/dev/null
pkill -x ta_host.v88 2>/dev/null
sleep 1
cd /opt/goodixta || exit 1

w "=== 按压检测实验 2（只测量：不录入、不保存任何数据）==="
w "传感器启动中（约 16 秒，请稍等）..."
TA_PROBE=1 TA_PROBE_SECS=60 TA_LOG_LEVEL=3 GOODIXTA_QUIET=1 setsid \
	/root/ta_host.v89 ta/goodixfp.ta auth 1 >"$LOG" 2>&1 &
sleep 16
w "传感器已就绪（armed 空闲状态）→ INT 累计 $(irq_count)"
w ""
w "$INS"
w ""
w "    时间      本窗口边沿数     引脚 hi 采样数"
prev=$(irq_count)
for i in $(seq 1 300); do
	s_hi=0; s_tot=0
	end=$(( $(date +%s%N) / 1000000 + 200 ))
	while [ $(( $(date +%s%N) / 1000000 )) -lt $end ]; do
		l=$(lvl)
		if [ "$l" = "hi" ]; then s_hi=$((s_hi + 1)); fi
		s_tot=$((s_tot + 1))
	done
	now=$(irq_count); d=$((now - prev)); prev=$now
	w "$(date +%H:%M:%S)      $(printf '%3d' "$d")            ${s_hi}/${s_tot}"
	if [ $((i % 25)) -eq 0 ]; then
		w ""
		w "$INS"
		w ""
	fi
done
w "=== 结束（本次运行没有录入或保存任何数据）==="
