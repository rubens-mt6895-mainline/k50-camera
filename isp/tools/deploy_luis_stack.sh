#!/bin/bash
# deploy_luis_stack.sh -- 把用户 goodix-ta 实现装到设备（不做任何需要按压的实验）
# 用法: deploy_luis_stack.sh
set -eu
REPO=/mnt/d/K50-Debian/refs/luis_goodix_ta/goodix-ta
KEY=/home/luis/.ssh/k50_key
SSH="ssh -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=8 -i $KEY root@10.140.181.68"
SCP="scp -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=8 -i $KEY"

echo "=== local artifacts ==="
ls -l "$REPO/.bld/ta_host" "$REPO/bin/ta_host" "$REPO/bin/goodixfp.ta"
md5sum "$REPO/.bld/ta_host" "$REPO/bin/ta_host" "$REPO/bin/goodixfp.ta"

echo "=== wait for ssh ==="
ok=0
for i in $(seq 1 20); do
  if $SSH true 2>/dev/null; then ok=1; break; fi
  sleep 5
done
[ "$ok" = 1 ] || { echo "ssh unreachable"; exit 2; }

echo "=== dirs ==="
$SSH 'mkdir -p /opt/goodixta/bin /opt/goodixta/ta /var/lib/goodixta /opt/goodixta/src && ls -ld /opt/goodixta /var/lib/goodixta'

echo "=== push binaries ==="
$SCP "$REPO/.bld/ta_host"  root@10.140.181.68:/opt/goodixta/bin/ta_host.v87
$SCP "$REPO/bin/ta_host"   root@10.140.181.68:/opt/goodixta/bin/ta_host.build
$SCP "$REPO/bin/goodixfp.ta" root@10.140.181.68:/opt/goodixta/ta/goodixfp.ta
$SSH 'chmod 755 /opt/goodixta/bin/ta_host.v87 /opt/goodixta/bin/ta_host.build; chmod 644 /opt/goodixta/ta/goodixfp.ta; ls -l /opt/goodixta/bin /opt/goodixta/ta; md5sum /opt/goodixta/bin/* /opt/goodixta/ta/*'
