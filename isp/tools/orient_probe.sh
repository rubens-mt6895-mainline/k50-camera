#!/bin/bash
E="XDG_RUNTIME_DIR=/run/user/1000 DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/1000/bus WAYLAND_DISPLAY=wayland-0 DISPLAY=:1"
XA=$(ls /run/user/1000/xauth_* | head -1)
U() { runuser -u k50 -- env $E XAUTHORITY=$XA "$@"; }

echo "===== A. KWin Screenshot interface ====="
U qdbus org.kde.KWin /Screenshot 2>&1 | head -25
echo "-- try screenshotFullscreen --"
U qdbus org.kde.KWin /Screenshot org.kde.KWin.Screenshot.screenshotFullscreen /tmp/kwin_shot.png 2>&1 | head -5
sleep 2
ls -l /tmp/kwin_shot.png 2>&1
ffprobe -v error -select_streams v -show_entries stream=width,height -of csv=p=0 /tmp/kwin_shot.png 2>&1

echo
echo "===== B. KWin screens section (logical geometry) ====="
U qdbus org.kde.KWin /KWin supportInformation 2>/dev/null | sed -n '/^Screens/,/^Compositing/p' | head -20

echo
echo "===== C. obs-websocket config ====="
cat /home/k50/.config/obs-studio/plugin_config/obs-websocket/config.json 2>&1
echo "-- websocket lines in OBS log --"
L=$(ls -t /home/k50/.config/obs-studio/logs/ | head -1)
grep -a -i "websocket" "/home/k50/.config/obs-studio/logs/$L" | head -10

echo
echo "===== D. OBS log: capture size lines (all) ====="
grep -a -n "Size:\|Format:\|Modifier:\|Negotiated\|Rotat\|transform" "/home/k50/.config/obs-studio/logs/$L" | head -20

echo
echo "===== E. xrandr detail (X screen vs output) ====="
U xrandr --verbose 2>&1 | egrep -i "^Screen|XWAYLAND|connected|Transform|rotation|^\s+[0-9]+x[0-9]+" | head -20
echo DONE
