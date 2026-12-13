#!/bin/bash
U() { runuser -u k50 -- env XDG_RUNTIME_DIR=/run/user/1000 DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/1000/bus WAYLAND_DISPLAY=wayland-0 DISPLAY=:1 XAUTHORITY=$(ls /run/user/1000/xauth_* | head -1) "$@"; }

echo "===== A. what can we ask KWin? ====="
U qdbus org.kde.KWin /KWin 2>&1 | head -25

echo
echo "===== B. KWin support information (outputs + windows) ====="
U qdbus org.kde.KWin /KWin org.kde.KWin.supportInformation 2>&1 | head -80

echo
echo "===== C. Xwayland view of outputs ====="
U xrandr --query 2>&1 | head -12

echo
echo "===== D. panel hiding config (plasma-org.kde.plasma.desktop-appletsrc) ====="
grep -a -A3 'containment=0\|\[Containments\]\[1\]\|panelVisibility\|hiding=' /home/k50/.config/plasma-org.kde.plasma.desktop-appletsrc 2>/dev/null | head -20

echo
echo "===== E. any Wayland clients still alive besides obs ====="
ls -l /proc/*/fd 2>/dev/null | head -0
for p in $(pgrep -u k50 -f 'konsole|dolphin|kate|firefox|chromium' 2>/dev/null | head -5); do echo "client pid $p: $(tr '\0' ' ' < /proc/$p/cmdline | cut -c1-80)"; done
echo DONE
