#!/bin/bash
# why_reboot.sh -- 只读：查上一次启动的内核日志尾部，判断是 panic 还是断电/重启。
set -u
DEV=root@10.140.181.68
KEY=$HOME/.ssh/k50_key

ssh -o BatchMode=yes -i "$KEY" "$DEV" '
echo "== uptime =="; uptime
echo "== current boot: last 15 kernel lines =="; dmesg | tail -15
echo "== previous boot (if any) =="
journalctl -b -1 -k --no-pager 2>/dev/null | tail -25 || echo "(no previous boot log)"
echo "== reboot/power markers =="
journalctl --no-pager 2>/dev/null | grep -aiE "reboot|shutdown|panic|Oops|watchdog|thermal" | tail -15
'
