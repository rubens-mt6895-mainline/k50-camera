#!/bin/bash
# final_state.sh -- 只读汇总：当前部署、服务、store 权限、镜像模式
set -u
DEV=root@10.140.181.68
KEY=$HOME/.ssh/k50_key

ssh -o BatchMode=yes -o ConnectTimeout=8 -i "$KEY" "$DEV" '
echo "== os =="; . /etc/os-release; echo "$PRETTY_NAME  kernel=$(uname -r)"
echo "== root fs =="; mount | grep -m1 " / " | cut -c1-160
echo "== deployed host =="; ls -l /opt/goodixta/bin/ta_host.v17* 2>/dev/null | tail -3; md5sum /opt/goodixta/bin/ta_host.v174 2>/dev/null
echo "== gate script =="; grep -n "^V=" /opt/goodixta/fp_enroll_gate.sh; grep -n "PGW_TIMEOUT=" /opt/goodixta/fp_enroll_gate.sh | head -2
echo "== store service =="; systemctl is-enabled k50-fp-store.service; systemctl is-active k50-fp-store.service
echo "== store =="; ls -l /var/lib/goodixta | head -12; echo "finger_*.so count: $(ls /var/lib/goodixta/finger_*.so 2>/dev/null | wc -l)"
echo "== sensor =="; ls -l /dev/goodix_fp; cat /sys/bus/spi/devices/spi0.0/uevent 2>/dev/null | grep DRIVER
echo "== desktop entry =="; grep -E "^(Name|Exec)=" /home/k50/.local/share/applications/k50-fp-enroll.desktop
'
