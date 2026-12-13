#!/bin/bash
# install_luis_stack2.sh -- 补完安装（symlink/单元/daemon-reload/权限）
set -eu
KEY=/home/luis/.ssh/k50_key
SSH="ssh -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=8 -i $KEY root@10.140.181.68"
$SSH 'set -e
ln -sf /opt/goodixta/bin/ta_host.v87 /opt/goodixta/bin/ta_host
chown -R k50:k50 /var/lib/goodixta && chmod 700 /var/lib/goodixta
systemctl daemon-reload
echo "--- /opt/goodixta/bin ---"
ls -l /opt/goodixta/bin/
echo "--- units ---"
systemctl list-unit-files | grep goodix || true
echo "--- dbus policy ---"
cat /etc/dbus-1/system.d/net.reactivated.Fprint.conf'
