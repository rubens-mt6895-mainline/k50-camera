#!/bin/bash
# probe_enroll_pipeline.sh -- 把客户端推上去，先跑 probe（不按压）验证管道
set -u
KEY=/home/luis/.ssh/k50_key
SSH="ssh -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=8 -i $KEY root@10.140.181.68"
SCP="scp -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=8 -i $KEY"
$SCP /mnt/d/K50-Debian/tools/fp_enroll_client.py root@10.140.181.68:/usr/local/bin/fp_enroll_client.py
$SSH 'chmod 755 /usr/local/bin/fp_enroll_client.py; echo "=== service ==="; systemctl is-active goodix-fprintd; echo "=== list ==="; python3 /usr/local/bin/fp_enroll_client.py list; echo "=== probe (no press) ==="; timeout 40 python3 /usr/local/bin/fp_enroll_client.py probe 2>&1 | tail -25; echo "=== journal tail ==="; journalctl -u goodix-fprintd --no-pager -n 25 | tail -25'
