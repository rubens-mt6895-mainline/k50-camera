#!/bin/bash
# probe_after_refresh.sh -- 只读体检：刷机/换内核后设备当前状态
set -u
DEV=root@10.140.181.68
KEY=$HOME/.ssh/k50_key
SSH="ssh -o BatchMode=yes -o ConnectTimeout=8 -o StrictHostKeyChecking=no -o UserKnownHostsFile=$HOME/.ssh/known_hosts_k50 -i $KEY"

$SSH "$DEV" '
echo "== uname =="; uname -a
echo "== os =="; . /etc/os-release; echo "$PRETTY_NAME"
echo "== root fs =="; mount | grep -m1 " / " | cut -c1-140
echo "== disk =="; df -h / /data 2>/dev/null | tail -3
echo "== goodix dirs =="; ls -ld /opt/goodixta /var/lib/goodixta 2>&1; ls /opt/goodixta /opt/goodixta/bin /opt/goodixta/ta 2>&1 | head -20
echo "== store =="; ls -la /var/lib/goodixta 2>&1 | head -12
echo "== driver =="; ls -l /dev/goodix_fp 2>&1; ls -l /sys/bus/spi/devices/ 2>&1 | head; cat /sys/bus/spi/devices/spi0.0/uevent 2>&1 | grep -i driver
echo "== modules =="; lsmod | grep -i goodix; find /lib/modules/$(uname -r) -name "*goodix*" 2>/dev/null | head
echo "== dmesg goodix =="; dmesg 2>/dev/null | grep -i "goodix\|gf_spi\|gf-spi" | tail -8
echo "== spi devices via sysfs =="; for d in /sys/bus/spi/devices/*; do echo "$d -> $(cat $d/modalias 2>/dev/null) $(basename $(readlink -f $d/driver 2>/dev/null) 2>/dev/null)"; done | head
echo "== services =="; systemctl is-active goodix-fprintd.service 2>&1; systemctl list-unit-files | grep -i goodix | head
echo "== python/fprintd =="; which python3 fprintd-enroll fprintd-verify 2>&1
echo "== net =="; timeout 6 ping -c1 -W2 mirrors.tuna.tsinghua.edu.cn >/dev/null 2>&1 && echo internet-ok || echo internet-fail
'
