#!/bin/bash
# k50-lockwatch.sh -- 抓锁屏触发者（只观察，不改任何配置）
# 每 2 秒采样：会话 LockedHint、前台活动应用、输入设备的最后事件时间、
# 以及所有可能触发锁屏的路径（logind 电源键、DPMS 状态、KWin ScreenSaver 的 Active）。
# 输出追加到 /var/log/k50-lockwatch.log，并在状态翻转时写一条醒目 FLIP 行。
PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin
LOG=/var/log/k50-lockwatch.log
export XDG_RUNTIME_DIR=/run/user/1000
export DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/1000/bus

prev_locked=""
prev_active=""

log() { printf '%s %s\n' "$(date '+%F %T')" "$*" >> "$LOG"; }

log "=== lockwatch start (pid $$) ==="

while :; do
    # 1) 会话锁状态
    locked=$(loginctl show-session 1 -p LockedHint --value 2>/dev/null)

    # 2) KWin 的 screensaver active（真正表示"锁屏界面在显示"）
    ss_active=$(su - k50 -c 'busctl --user call org.kde.KWin /ScreenSaver org.freedesktop.ScreenSaver GetActive 2>/dev/null' 2>/dev/null | awk '{print $2}')

    # 3) 谁在前台（活动窗口所属进程）
    fg=$(su - k50 -c 'busctl --user call org.kde.KWin /KWin org.kde.KWin queryWindowInfo 2>/dev/null' 2>/dev/null | head -c 200)

    # 4) 电源键设备最后事件（距现在多少秒）
    ev2=$(stat -c %Y /dev/input/event2 2>/dev/null)
    ev0=$(stat -c %Y /dev/input/event0 2>/dev/null)
    now=$(date +%s)
    age2=$(( now - ${ev2:-$now} ))
    age0=$(( now - ${ev0:-$now} ))

    # 5) 谁持有 logind 的 idle inhibitor / 谁调用了 lock
    inhibitors=$(loginctl list-sessions --no-legend 2>/dev/null | wc -l)

    line="locked=${locked:-?} ss_active=${ss_active:-?} ev2_idle=${age2}s ev0_idle=${age0}s sessions=${inhibitors}"

    if [ "$locked" != "$prev_locked" ]; then
        log "FLIP locked: '${prev_locked}' -> '${locked}' | $line"
        if [ "$locked" = "yes" ]; then
            # 锁屏瞬间：抓一次调用栈与最近日志，谁调用了 Lock
            log "  --- 此刻调用 Lock 的候选 ---"
            log "  dpms_pid=$(cat /run/k50-dpms.pid 2>/dev/null)"
            log "  logind_powerkey=$(grep -h HandlePowerKey /etc/systemd/logind.conf /etc/systemd/logind.conf.d/* 2>/dev/null | tr '\n' ' ')"
            log "  --- 最近 20 行 journal（过滤锁屏相关）---"
            journalctl --since "-8 seconds" --no-pager 2>/dev/null \
              | grep -iE "lock|logind|power|dpms|screensaver|idle" | grep -viE "BTIF|bluetooth|block|clock" \
              | tail -20 | sed 's/^/    /' >> "$LOG"
            # 抓一次进程树，看是否 xscreensaver / swayidle / light-locker 之类在跑
            log "  --- 可能的锁屏守护 ---"
            ps -eo pid,comm,args 2>/dev/null | grep -iE "xscreensaver|swayidle|light-locker|xdg-screensaver|kscreenlocker|caffeine|inhibit" | grep -v grep | head -5 | sed 's/^/    /' >> "$LOG"
        fi
        prev_locked="$locked"
    else
        log "$line"
    fi
    sleep 2
done
