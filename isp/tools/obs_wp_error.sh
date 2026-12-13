#!/bin/bash
U() { runuser -u k50 -- env XDG_RUNTIME_DIR=/run/user/1000 DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/1000/bus WAYLAND_DISPLAY=wayland-0 DISPLAY=:1 XAUTHORITY=$(ls /run/user/1000/xauth_* | head -1) "$@"; }

echo "===== 1. wireplumber error log ====="
U journalctl --user -u wireplumber.service --no-pager -n 60 2>&1 | tail -50

echo
echo "===== 2. run wireplumber in foreground to see the error ====="
U timeout 12 /usr/bin/wireplumber 2>&1 | tail -30
echo "rc=$?"

echo
echo "===== 3. leftovers in k50 user unit dir ====="
ls -la /home/k50/.config/systemd/user/pipewire.service.wants/ 2>&1
ls -la /home/k50/.config/wireplumber/ 2>&1 | head
echo "-- system unit file --"
cat /usr/lib/systemd/user/wireplumber.service
echo "-- /etc/wireplumber tree --"
find /etc/wireplumber -maxdepth 2 2>/dev/null
echo "-- /usr/share/wireplumber top --"
ls /usr/share/wireplumber/ 2>/dev/null
ls /usr/share/wireplumber/main.lua.d/ 2>/dev/null | head -20
echo DONE
