#!/bin/bash
# check_gate_log.sh -- 只读：等设备上线，看最近的 enroll_gate 日志尾部与退出状态。
set -u
DEV=root@10.140.181.68
KEY=$HOME/.ssh/k50_key

i=0
until ssh -o BatchMode=yes -o ConnectTimeout=6 -i "$KEY" "$DEV" true 2>/dev/null; do
	i=$((i + 1))
	if [ "$i" -ge 30 ]; then echo "device still down after 30 tries" >&2; exit 3; fi
	sleep 8
done
echo "== ssh up after $i retries =="
ssh -o BatchMode=yes -i "$KEY" "$DEV" 'uptime; echo ---; ls -lt /tmp/enroll_gate_*.log 2>/dev/null | head -3; echo ---; L=$(ls -t /tmp/enroll_gate_*.log 2>/dev/null | head -1); if [ -n "$L" ]; then echo "tail of $L:"; grep -aE "PGWATCH|SAVE final|done rc|finger_|模板" "$L" | head -20; tail -5 "$L"; fi'
