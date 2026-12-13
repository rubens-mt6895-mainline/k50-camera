#!/bin/bash
E="XDG_RUNTIME_DIR=/run/user/1000 DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/1000/bus WAYLAND_DISPLAY=wayland-0 DISPLAY=:1"
XA=$(ls /run/user/1000/xauth_* | head -1)
U() { runuser -u k50 -- env $E XAUTHORITY=$XA "$@"; }
shot() { # $1 = output path
  rm -f "$1"
  timeout 60 ffmpeg -hide_banner -loglevel error -device /dev/dri/card0 -f kmsgrab -i - \
    -frames:v 1 -vf 'hwdownload,format=bgra' -update 1 -y "$1" 2>&1 | tail -3
  ls -l "$1" 2>&1
}

echo "===== 1. KWin supportInformation: windows / panels / outputs ====="
U qdbus org.kde.KWin /KWin supportInformation 2>/dev/null | egrep -i "^(Screen|Output|Number|Operation Mode|Active|Compositing|Windows|Client)" | head -30
echo "-- windows --"
U qdbus org.kde.KWin /KWin supportInformation 2>/dev/null | sed -n '/Windows/,/^$/p' | head -40
echo "-- panels --"
U qdbus org.kde.KWin /KWin supportInformation 2>/dev/null | egrep -i "panel|dock" | head -10

echo
echo "===== 2. plasma panel via D-Bus ====="
U qdbus org.kde.plasmashell /PlasmaShell org.kde.PlasmaShell.evaluateScript 'print(panels().length)' 2>&1 | head -5

echo
echo "===== 3. current window list (kwin debug console?) ====="
U qdbus org.kde.KWin /KWin org.kde.KWin.queryWindowInfo 2>&1 | head -5

echo
echo "===== 4. screenshot BEFORE (with OBS on top) ====="
shot /root/shot_with_obs.png

echo
echo "===== 5. showDesktop(true) then screenshot (desktop exposed) ====="
U qdbus org.kde.KWin /KWin showDesktop true 2>&1 | head -3
sleep 3
shot /root/shot_desktop.png

echo
echo "===== 6. list visible X11 windows (xdotool/xwininfo if present) ====="
command -v xdotool xwininfo wmctrl 2>&1
U xwininfo -root -children 2>&1 | head -30

echo
echo "===== 7. restore: showDesktop(false) ====="
U qdbus org.kde.KWin /KWin showDesktop false 2>&1 | head -3
echo DONE
