#!/bin/bash
U() { runuser -u k50 -- env XDG_RUNTIME_DIR=/run/user/1000 DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/1000/bus WAYLAND_DISPLAY=wayland-0 DISPLAY=:1 XAUTHORITY=$(ls /run/user/1000/xauth_* | head -1) "$@"; }

echo "===== 1. full 90-enable-all.lua ====="
cat -n /usr/share/wireplumber/main.lua.d/90-enable-all.lua

echo
echo "===== 2. wireplumber policies mentioning screencast / target ====="
grep -rn "Screen\|screencast\|node.target\|target.object" /usr/share/wireplumber/scripts/*.lua 2>/dev/null | head -20
echo "-- policy blobs --"
ls /usr/share/wireplumber/scripts/ | head -30

echo
echo "===== 3. disable device monitors the official way (same-name override) ====="
rm -f /etc/wireplumber/main.lua.d/99-k50-screencast-only.lua
cp /usr/share/wireplumber/main.lua.d/90-enable-all.lua /etc/wireplumber/main.lua.d/90-enable-all.lua
sed -i 's/^\(alsa_monitor\.enable()\)/-- \1  -- K50: audio stays with PulseAudio/; s/^\(v4l2_monitor\.enable()\)/-- \1  -- K50: do not touch the camera devices/; s/^\(libcamera_monitor\.enable()\)/-- \1  -- K50: no libcamera/' /etc/wireplumber/main.lua.d/90-enable-all.lua
echo "--- /etc version now:"
cat -n /etc/wireplumber/main.lua.d/90-enable-all.lua

echo
echo "===== 4. restart wireplumber ====="
U systemctl --user restart wireplumber.service 2>&1
sleep 6
U systemctl --user --no-pager status wireplumber.service 2>&1 | egrep 'Active:|Main PID' | head -3
U journalctl --user -u wireplumber.service --no-pager -n 8 2>&1 | tail -6

echo
echo "===== 5. nodes now (expect only Dummy/Freewheel drivers; NO v4l2/alsa) ====="
U pw-cli ls Node 2>&1 | egrep 'node.name|media.class' | paste - - | head -20
echo "-- client list --"
U pw-dump 2>/dev/null | python3 -c "
import json,sys
for o in json.load(sys.stdin):
    if o.get('type','').endswith('Client'):
        print('CLIENT', o.get('info',{}).get('props',{}).get('application.name'))
"

echo
echo "===== 6. camera + audio unaffected? ====="
dmesg | grep -i "cam_cap\|cam_conv\|v4l2" | tail -5
ls -l /dev/video* 2>&1 | head -5
U pactl info 2>&1 | egrep 'Server Name|Default Sink' | head -2
echo DONE
