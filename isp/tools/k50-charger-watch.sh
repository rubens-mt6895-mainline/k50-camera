#!/bin/bash
# 监控 charger 插拔事件，每 0.5 秒采样一次，持续 60 秒
# 用法：插拔期间保持运行，事后看日志
LOG=/var/log/k50-charger-watch.log
echo "=== charger watch start $(date '+%F %T') ===" > "$LOG"
for i in $(seq 1 120); do
    on=$(cat /sys/class/power_supply/mtk-master-charger/online 2>/dev/null)
    st=$(cat /sys/class/power_supply/mtk-master-charger/status 2>/dev/null)
    tc=$(cat /sys/class/power_supply/tcpm-source-psy-11280000.i2c:mt6375@34:tcpc/online 2>/dev/null)
    vo=$(cat /sys/class/power_supply/bq28z610-0/voltage_now 2>/dev/null)
    cu=$(cat /sys/class/power_supply/bq28z610-0/current_now 2>/dev/null)
    cap=$(cat /sys/class/power_supply/bq28z610-0/capacity 2>/dev/null)
    printf '%s chg_online=%s chg_status=%-12s tcpc=%s V=%smV I=%smA cap=%s%%\n' \
        "$(date '+%H:%M:%S')" "$on" "$st" "$tc" "$((vo/1000))" "$((cu/1000))" "$cap" >> "$LOG"
    sleep 0.5
done
echo "=== charger watch end $(date '+%F %T') ===" >> "$LOG"
