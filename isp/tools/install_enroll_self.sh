#!/bin/bash
# one-time device setup for the self-service enroll entry (run as root)
set -u
install -m 755 -o k50 -g k50 /tmp/enroll_self.sh /opt/goodixta/enroll_self.sh

cat > /etc/udev/rules.d/71-goodix-fp.rules <<'EOS'
# K50 fingerprint (goodix) -- let the desktop user run the TA without sudo
KERNEL=="goodix_fp", MODE="0666"
EOS
udevadm control --reload-rules
udevadm trigger --name-match=goodix_fp
chmod 666 /dev/goodix_fp
echo "node: $(ls -l /dev/goodix_fp)"

mkdir -p /home/k50/.local/share/applications
cat > /home/k50/.local/share/applications/fp-enroll.desktop <<'EOS'
[Desktop Entry]
Type=Application
Name=指纹录入
Comment=按提示音按压，把手指录入指纹存储
Exec=bash /opt/goodixta/enroll_self.sh
Icon=fingerprint
Terminal=true
Categories=System;Settings;
EOS
chown k50:k50 /home/k50/.local/share/applications/fp-enroll.desktop
update-desktop-database /home/k50/.local/share/applications >/dev/null 2>&1

# put it first in the GNOME favourites
su k50 -c 'XDG_RUNTIME_DIR=/run/user/1000 DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/1000/bus gsettings set org.gnome.shell favorite-apps "['"'"'fp-enroll.desktop'"'"', '"'"'org.gnome.Terminal.desktop'"'"', '"'"'org.gnome.Nautilus.desktop'"'"', '"'"'firefox-esr.desktop'"'"']"' 2>&1 | tail -2

echo "fprintd: $(systemctl is-active goodix-fprintd 2>&1) / enabled=$(systemctl is-enabled goodix-fprintd 2>&1)"
echo "--- desktop entry:"
cat /home/k50/.local/share/applications/fp-enroll.desktop
echo "--- favourite-apps:"
su k50 -c 'XDG_RUNTIME_DIR=/run/user/1000 DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/1000/bus gsettings get org.gnome.shell favorite-apps' 2>&1 | tail -2
