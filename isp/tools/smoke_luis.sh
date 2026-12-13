#!/bin/bash
# smoke_luis.sh -- 部署后的无按压 smoke test（只跑 init/presence/spi 级别）
set -u
KEY=/home/luis/.ssh/k50_key
SSH="ssh -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=8 -i $KEY root@10.140.181.68"
TA=/opt/goodixta/ta/goodixfp.ta

echo "=== markers: .bld(v87) ==="
bash /mnt/d/K50-Debian/tools/markers.sh
echo
echo "=== device: spi diag ==="
$SSH "/opt/goodixta/bin/ta_host.v87 $TA spi 2>&1 | head -20"
echo
echo "=== device: presence 8 (no finger, must stay quiet / no crash) ==="
timeout 30 $SSH "GOODIXTA_QUIET=1 timeout 20 /opt/goodixta/bin/ta_host.v87 $TA presence 8 2>&1 | tail -30; echo rc=\$?"
