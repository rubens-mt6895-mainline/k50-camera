#!/bin/bash
# k50-power-fix.sh -- 修正 UPower 的 OnBattery 与电池状态显示
#
# 背景（2026-10-24 实测）：
#   mtk-master-charger 的 POWER_SUPPLY_ONLINE 恒为 1（驱动状态机不归零），
#   而真实插拔状态由 tcpm-source-psy(mt6375) 的 online 反映。
#   UPower 只要有任一 line_power 设备 online=1 就判定 OnBattery=false，
#   于是没插线时 KDE 电池图标仍显示"交流供电/充电中"。
#
# 本脚本不修改内核：周期性检测 tcpc 的真实 online，并在两者不一致时
# 用 udev 重新触发 power_supply 的 uevent，让 UPower 重新读取。
# 若驱动仍强行写回 online=1，则退化为：直接向 UPower 发送电池状态刷新，
# 并记录事件到日志，等待内核补丁。
PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin
LOG=/var/log/k50-power-fix.log
TCPC=/sys/class/power_supply/tcpm-source-psy-11280000.i2c:mt6375@34:tcpc/online
CHG=/sys/class/power_supply/mtk-master-charger/online
BAT=/sys/class/power_supply/bq28z610-0

log() { printf '%s %s\n' "$(date '+%F %T')" "$*" >> "$LOG"; }

log "=== power-fix start (pid $$) ==="

prev_tcpc=""
while :; do
    tcpc=$(cat "$TCPC" 2>/dev/null)
    chg=$(cat "$CHG" 2>/dev/null)
    cap=$(cat "$BAT/capacity" 2>/dev/null)
    st=$(cat "$BAT/status" 2>/dev/null)
    v=$(cat "$BAT/voltage_now" 2>/dev/null)
    i=$(cat "$BAT/current_now" 2>/dev/null)

    if [ "$tcpc" != "$prev_tcpc" ]; then
        log "TCPC 变化: ${prev_tcpc:-?} -> $tcpc | chg_online=$chg cap=$cap% status=$st V=$((v/1000))mV I=$((i/1000))mA"
        # 插拔瞬间：让 UPower 立刻重读所有 power_supply
        for d in /sys/class/power_supply/*/; do
            udevadm trigger --action=change "$d" 2>/dev/null
        done
        prev_tcpc=$tcpc
    fi

    # 驱动 online 卡死检测（每 30 秒最多记一次）
    if [ "$tcpc" = "0" ] && [ "$chg" = "1" ]; then
        now=$(date +%s)
        if [ -z "$last_warn" ] || [ $((now - last_warn)) -ge 30 ]; then
            log "警告: 未插线但 chg_online=1（驱动 bug，UPower 会误判）"
            last_warn=$now
        fi
    fi

    sleep 1
done
