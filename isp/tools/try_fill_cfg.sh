#!/bin/bash
# try_fill_cfg.sh -- 看哪个命令会让 TA 写出 algo cfg（max_fingers>0），无需按压
set -u
KEY=/home/luis/.ssh/k50_key
SSH="ssh -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=8 -i $KEY root@10.140.181.68"
TA=/opt/goodixta/ta/goodixfp.ta
H=/opt/goodixta/bin/ta_host.v87

for cmd in dac init; do
  echo "########## $cmd ##########"
  $SSH "cd /opt/goodixta && GOODIXTA_QUIET=1 timeout 60 $H $TA $cmd 2>&1 | grep -aE '^\[loader\]|^\[dac\]|^\[host\]|algo cfg|status=' | head -25"
done

echo "########## after: store ##########"
$SSH 'ls -l /var/lib/goodixta/'
