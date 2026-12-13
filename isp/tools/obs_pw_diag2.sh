#!/bin/bash
U() { runuser -u k50 -- env XDG_RUNTIME_DIR=/run/user/1000 DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/1000/bus WAYLAND_DISPLAY=wayland-0 DISPLAY=:1 XAUTHORITY=$(ls /run/user/1000/xauth_* | head -1) "$@"; }

echo "===== A. FULL OBS log ====="
cat "/home/k50/.config/obs-studio/logs/2026-10-11 22-11-16.txt"

echo
echo "===== B. pipewire loaded modules ====="
U pw-cli ls Module 2>&1 | egrep 'name:|id:' | head -40

echo
echo "===== C. ports of the leftover nodes ====="
U pw-link -o 2>&1 | head -20
U pw-link -i 2>&1 | head -20

echo
echo "===== D. wireplumber availability ====="
apt-cache policy wireplumber pipewire-media-session 2>&1 | head -30
echo "-- what would be installed --"
apt-get install -s --no-install-recommends wireplumber 2>&1 | egrep '^(Inst|Conf|Remv)' | head -20

echo
echo "===== E. audio stack as-is ====="
U pactl info 2>&1 | head -12
systemctl --user status pulseaudio --no-pager 2>/dev/null | head -5
echo "-- pulseaudio owner --"
ps -eo user,pid,comm | grep -i pulse | head -5
echo DONE
