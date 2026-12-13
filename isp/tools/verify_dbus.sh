#!/bin/bash
# verify_dbus.sh -- 启动 goodix-fprintd，验证 D-Bus 层（无需按压）
set -u
KEY=/home/luis/.ssh/k50_key
SSH="ssh -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=8 -i $KEY root@10.140.181.68"

echo "=== start service ==="
$SSH 'systemctl start goodix-fprintd.service; sleep 3; systemctl is-active goodix-fprintd.service; systemctl status goodix-fprintd.service --no-pager -n 15 | tail -20'

echo
echo "=== dbus name + objects ==="
$SSH 'busctl --system list 2>/dev/null | grep -i fprint || echo "no fprint name"; echo ---; busctl --system tree net.reactivated.Fprint 2>&1 | head -20'

echo
echo "=== GetDevices ==="
$SSH 'busctl --system call net.reactivated.Fprint /net/reactivated/Fprint/Manager net.reactivated.Fprint.Manager GetDevices 2>&1 | head -5'

echo
echo "=== device props ==="
$SSH 'D=$(busctl --system call net.reactivated.Fprint /net/reactivated/Fprint/Manager net.reactivated.Fprint.Manager GetDevices 2>/dev/null | grep -o "/net/reactivated/Fprint/Device/[0-9]*" | head -1); echo "dev=$D"; [ -n "$D" ] && busctl --system call net.reactivated.Fprint "$D" org.freedesktop.DBus.Properties GetAll s net.reactivated.Fprint.Device 2>&1 | head -10'

echo
echo "=== status script ==="
$SSH 'goodix-fp-status 2>&1 | head -60'

echo
echo "=== py CLI options ==="
grep -n 'argparse\|--enroll\|add_argument\|__main__' /mnt/d/K50-Debian/refs/luis_goodix_ta/goodix-ta/src/goodix-fprintd.py | head -20
