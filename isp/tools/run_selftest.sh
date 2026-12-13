#!/bin/bash
# run_selftest.sh <ver> [ENVS] -- 部署并在设备上跑 selftest（无需手指），只打印关键行。
# 用法（WSL）: bash tools/run_selftest.sh v170 "ST_FAULT=ctx"
set -u
V="${1:?need version like v170}"
ENVS="${2:-ST_FAULT=ctx}"
DEV=root@10.140.181.68
KEY=~/.ssh/k50_key

i=0
until ssh -o BatchMode=yes -o ConnectTimeout=6 -i "$KEY" "$DEV" true 2>/dev/null; do
	i=$((i + 1))
	if [ "$i" -ge 30 ]; then echo "device still down after 30 tries" >&2; exit 3; fi
	sleep 6
done
echo "== ssh up after $i retries =="

scp -o BatchMode=yes -i "$KEY" "out/ta_host.$V" "$DEV:/opt/goodixta/bin/" >/dev/null || {
	echo "scp failed" >&2; exit 4; }
ssh -o BatchMode=yes -i "$KEY" "$DEV" "chmod 755 /opt/goodixta/bin/ta_host.$V; md5sum /opt/goodixta/bin/ta_host.$V"

ssh -o BatchMode=yes -i "$KEY" "$DEV" \
	"su k50 -s /bin/bash -c 'cd /opt/goodixta && GOODIXTA_QUIET=1 $ENVS timeout 300 ./bin/ta_host.$V ./ta/goodixfp.ta selftest > /tmp/st_$V.log 2>&1; echo exit=\$?'"

echo "== selftest output =="
ssh -o BatchMode=yes -i "$KEY" "$DEV" \
	"grep -aE '^\[st\]|^\[cap\]|^\[rec\]|^\[dacdump|^\[reinit|talog:.*NEED_RESET' /tmp/st_$V.log | head -60"
