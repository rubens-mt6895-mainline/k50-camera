#!/bin/bash
# k50-locktrace.sh -- 抓谁调用了锁屏相关 DBus 方法
# 教训（2026-10-24）：busctl --json=short 输出的 interface 与 member 在同一个 JSON 行里，
# 但 "ScreenSaver" 与 "Lock" 之间隔着 "member": 等字段，用 *A*B* 的通配在大小写/字段顺序上很脆。
# 改为整体宽松匹配：只要行里出现 ScreenSaver 或 Login1 或 screenlocker，就整行记录下来。
# 日志量会大一些（每次锁屏相关调用一行），但不会漏。
PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin
LOG=/var/log/k50-locktrace.log

printf '%s === locktrace start (pid %d) ===\n' "$(date '+%F %T.%3N')" $$ >> "$LOG"

exec su - k50 -c '
  export XDG_RUNTIME_DIR=/run/user/1000
  export DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/1000/bus
  busctl --user monitor --json=short 2>/dev/null | while IFS= read -r line; do
    case "$line" in
      *ScreenSaver*|*screenlocker*|*Login1*|*org.kde.KWin.ScreenSaver*|*powerdevil*|*PowerDevil*)
        printf "%s TRACE %s\n" "$(date "+%F %T.%3N")" "$line" >> /var/log/k50-locktrace.log ;;
    esac
  done
'
