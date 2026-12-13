#!/bin/bash
# k50-lockwho.sh -- 锁屏瞬间打印所有可疑调用者的完整进程信息
# 配合 k50-lockwatch 使用：由 lockwatch 在 FLIP 时调用
PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin
LOG=/var/log/k50-lockwho.log
export XDG_RUNTIME_DIR=/run/user/1000
export DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/1000/bus

log() { printf '%s %s\n' "$(date '+%F %T')" "$*" >> "$LOG"; }

log "=========== LOCK DETECTED ==========="

# 1) 谁连接了会话总线并且在最近活跃
log "--- 会话总线上所有连接（按启动时间）---"
for bus in $(ls /proc/*/fd 2>/dev/null >/dev/null; echo); do break; done
ps -eo pid,ppid,etimes,comm,args --sort=etimes 2>/dev/null \
  | grep -iE "kscreenlocker|ksmserver|plasmashell|powerdevil|xscreensaver|swayidle|light-locker|kded5|kwin|logind" \
  | grep -v grep | head -20 | sed 's/^/  /' >> "$LOG"

# 2) logind 记录：谁在锁屏前几秒做了什么
log "--- logind 最近 15 行 ---"
journalctl -u systemd-logind --since "-30 seconds" --no-pager 2>/dev/null | tail -15 | sed 's/^/  /' >> "$LOG"

# 3) 内核：电源键/输入事件（确认物理按键状态）
log "--- 输入事件（最近 30 秒）---"
journalctl -k --since "-30 seconds" --no-pager 2>/dev/null | grep -iE "power|key|input|spmi" | tail -10 | sed 's/^/  /' >> "$LOG"

# 4) 检查是谁持有 logind 的锁屏 inhibitor（锁屏前常有人 inhibit）
log "--- logind inhibitors ---"
loginctl list-sessions --no-legend 2>/dev/null | awk '{print $1}' | while read -r s; do
    info=$(loginctl show-session "$s" -p Id -p User -p LockedHint -p State 2>/dev/null | tr '\n' ' ')
    log "  session $s: $info"
done >> "$LOG" 2>/dev/null

# 5) 关键：看 kscreenlocker_greet 的父进程是谁（真正的触发源）
log "--- kscreenlocker 进程树 ---"
for p in $(pgrep -f kscreenlocker 2>/dev/null); do
    log "  pid=$p ppid=$(ps -o ppid= -p $p 2>/dev/null | tr -d ' ') cmd=$(ps -o args= -p $p 2>/dev/null)"
    pp=$(ps -o ppid= -p $p 2>/dev/null | tr -d ' ')
    if [ -n "$pp" ] && [ "$pp" != "1" ]; then
        log "    parent: cmd=$(ps -o args= -p $pp 2>/dev/null)"
    fi
done >> "$LOG" 2>/dev/null

# 6) 谁在最近 60 秒内调用过 DBus 的 Lock（从 journal 里找所有可能的服务）
log "--- 最近 60 秒所有含 'lock' 的 journal 行（排除噪音）---"
journalctl --since "-60 seconds" --no-pager 2>/dev/null \
  | grep -iE "lock" \
  | grep -viE "BTIF|bluetooth|block|clock|lockdep|kwallet|socket|clock_gettime|flock|codelock" \
  | tail -25 | sed 's/^/  /' >> "$LOG"

log "=========== END ==========="
