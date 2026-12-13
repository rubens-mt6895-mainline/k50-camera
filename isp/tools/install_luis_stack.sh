#!/bin/bash
# install_luis_stack.sh -- 按 zip 的 Install 章节装完整栈（不改 PAM、不 enable 服务）
#   /usr/local/bin/goodix-fprintd          (python D-Bus provider)
#   /usr/local/bin/goodix-fp-pam           (PAM helper, 之后才接 PAM)
#   /usr/local/bin/goodix-fp-{status,syncslots,restore}
#   /usr/local/bin/ta_host -> /opt/goodixta/bin/ta_host.v87
#   /etc/dbus-1/system.d/net.reactivated.Fprint.conf
#   /etc/systemd/system/{goodix-fprintd,goodix-fp-capture}.service
#   /opt/goodixta/bin/ta_host              (pam/fprintd.py 里用的相对名)
#   /var/lib/goodixta k50:k50 700/600
# 服务先 enable 好但保持现状不启动；fprintd 要时自己 park/unpark capture。
set -eu
REPO=/mnt/d/K50-Debian/refs/luis_goodix_ta/goodix-ta
KEY=/home/luis/.ssh/k50_key
SSH="ssh -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=8 -i $KEY root@10.140.181.68"

# python 需要 dbus + gi
echo "=== device python deps ==="
$SSH "python3 -c 'import dbus, gi; from gi.repository import GLib; print(\"dbus+gi ok\")' 2>&1"

echo "=== push sources ==="
SCP="scp -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=8 -i $KEY"
$SCP "$REPO/src/goodix-fprintd.py"  root@10.140.181.68:/tmp/goodix-fprintd.py
$SCP "$REPO/src/goodix-fp-pam.py"   root@10.140.181.68:/tmp/goodix-fp-pam.py
for f in status syncslots restore; do
  $SCP "$REPO/src/goodix-fp-$f.sh" root@10.140.181.68:/tmp/goodix-fp-$f.sh
done
$SCP "$REPO/systemd/goodix-fprintd.service"   root@10.140.181.68:/tmp/
$SCP "$REPO/systemd/goodix-fp-capture.service" root@10.140.181.68:/tmp/
$SCP "$REPO/systemd/net.reactivated.Fprint.conf" root@10.140.181.68:/tmp/

echo "=== install ==="
$SSH 'set -e
install -m755 /tmp/goodix-fprintd.py /usr/local/bin/goodix-fprintd
install -m755 /tmp/goodix-fp-pam.py  /usr/local/bin/goodix-fp-pam
install -m755 /tmp/goodix-fp-status.sh     /usr/local/bin/goodix-fp-status
install -m755 /tmp/goodix-fp-syncslots.sh  /usr/local/bin/goodix-fp-syncslots
install -m755 /tmp/goodix-fp-restore.sh    /usr/local/bin/goodix-fp-restore
ln -sf /opt/goodixta/bin/ta_host.v87 /opt/goodixta/bin/ta_host
install -m644 /tmp/net.reactivated.Fprint.conf /etc/dbus-1/system.d/
install -m644 /tmp/goodix-fprintd.service /etc/systemd/system/
install -m644 /tmp/goodix-fp-capture.service /etc/systemd/system/
chown -R k50:k50 /var/lib/goodixta && chmod 700 /var/lib/goodixta
systemctl daemon-reload
echo "--- installed ---"
ls -l /usr/local/bin/goodix-fp* /usr/local/bin/ta_host /etc/dbus-1/system.d/net.reactivated.Fprint.conf
ls -l /opt/goodixta/bin/
systemctl list-unit-files | grep goodix || true'
