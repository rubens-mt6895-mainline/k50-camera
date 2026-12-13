#!/bin/bash
# test_seedcfg.sh -- 部署 v88 并验证 TA_SEED_CFG 是否让 PRE_ENROLL 门禁通过（无需按压）
set -u
KEY=/home/luis/.ssh/k50_key
SSH="ssh -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=8 -i $KEY root@10.140.181.68"
SCP="scp -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=8 -i $KEY"
$SCP /tmp/ta_host.v88 root@10.140.181.68:/opt/goodixta/bin/ta_host.v88
$SSH 'chmod 755 /opt/goodixta/bin/ta_host.v88; cd /opt/goodixta
echo "=== seed run (enroll 1, no finger: expect press prompt, no 1005) ==="
printf "\n\n\n" | GOODIXTA_QUIET=1 TA_PRESS=1 TA_SEED_CFG=1 TA_MIN_TPL=24 timeout 45 ./bin/ta_host.v88 ./ta/goodixfp.ta enroll 1 2>&1 | grep -aE "TA_SEED_CFG|algo cfg|PRE_ENROLL|press finger|1005|enroll_allowed|REACH|SAVE|\[enroll\]" | head -25
echo "=== rc done ==="'