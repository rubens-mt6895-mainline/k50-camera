#!/bin/bash
# k50-shutdown-diag.sh -- 记录关机全过程（重启前已部署，重启后读取）
# 放置在持久分区，用 nohup 独立于 systemd 运行，避免被 SIGTERM 杀掉时来不及写
LOG=/var/log/k50-shutdown-diag.log
{
echo "=================== $(date '+%F %T') ==================="
echo "kernel: $(uname -r)"
echo "cmdline: $(cat /proc/cmdline)"
echo "reboot mode: $(cat /sys/kernel/reboot/mode 2>/dev/null)"
echo "rc_before: $(cat /sys/kernel/reboot-cpu 2>/dev/null)"
} >> "$LOG" 2>&1

# 用 sync + 直接写 /proc/sysrq-trigger 前先记录
echo "--- 触发 reboot ---" >> "$LOG"
date '+%F %T.%3N' >> "$LOG"
