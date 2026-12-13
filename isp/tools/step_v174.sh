#!/bin/bash
# step_v174.sh <ver> -- 部署二进制 + 录入脚本，然后跑一次 2 轮/6s 的端到端自测（k50 身份）
set -u
V=${1:-v174}
DEV=root@10.140.181.68
KEY=$HOME/.ssh/k50_key

i=0
until ssh -o BatchMode=yes -o ConnectTimeout=6 -i "$KEY" "$DEV" true 2>/dev/null; do
	i=$((i + 1))
	[ "$i" -ge 40 ] && { echo "device still down after 40 tries" >&2; exit 3; }
	sleep 8
done
echo "== ssh up after $i retries =="

scp -o BatchMode=yes -i "$KEY" "/mnt/d/K50-Debian/out/ta_host.$V" "$DEV:/opt/goodixta/bin/" >/dev/null || exit 4
scp -o BatchMode=yes -i "$KEY" /mnt/d/K50-Debian/tools/fp_enroll_gate.sh "$DEV:/opt/goodixta/fp_enroll_gate.sh" >/dev/null || exit 4
ssh -o BatchMode=yes -i "$KEY" "$DEV" "
	set -e
	chmod 755 /opt/goodixta/bin/ta_host.$V /opt/goodixta/fp_enroll_gate.sh
	md5sum /opt/goodixta/bin/ta_host.$V
	grep -n '^V=' /opt/goodixta/fp_enroll_gate.sh
	bash -n /opt/goodixta/fp_enroll_gate.sh && echo syntax-ok
"
echo "== e2e (2 iters, 6s timeout, as k50) =="
ssh -o BatchMode=yes -i "$KEY" "$DEV" 'bash -s' < /mnt/d/K50-Debian/tools/e2e_gate_test.sh
