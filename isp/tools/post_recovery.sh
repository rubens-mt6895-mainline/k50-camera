#!/bin/bash
# Post-recovery triage: did the box reboot, and what killed userspace?
set -u
DEV=root@10.140.181.68
SSHOPTS="-i $HOME/.ssh/k50_key -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=8 -o BatchMode=yes"
ssh $SSHOPTS $DEV 'bash -s' <<'EOF'
set -u
echo "== uptime =="; uptime
echo "== kernel =="; uname -r
echo "== last boots =="; journalctl --list-boots 2>/dev/null | tail -5
echo "== oom / killer =="; journalctl -b -k --no-pager 2>/dev/null | grep -iE "out of memory|oom-kill|killed process|panic|BUG:" | tail -15
echo "== errors this boot =="; journalctl -b -p err --no-pager 2>/dev/null | tail -20
echo "== goodix dmesg =="; dmesg | grep -iE "goodix|spi0.0" | tail -20
echo "== ta_host procs =="; ps aux | grep -E "ta_host" | grep -v grep || echo "(none)"
echo "== last log writes =="; ls -l --time-style=+%m-%d\ %H:%M /tmp/v1*.log 2>/dev/null | tail -5
EOF
