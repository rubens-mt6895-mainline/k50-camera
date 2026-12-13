#!/bin/bash
U() { runuser -u k50 -- env XDG_RUNTIME_DIR=/run/user/1000 DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/1000/bus WAYLAND_DISPLAY=wayland-0 DISPLAY=:1 XAUTHORITY=$(ls /run/user/1000/xauth_* | head -1) "$@"; }

echo "===== 1. default enable-all + bluetooth component ====="
cat /usr/share/wireplumber/main.lua.d/90-enable-all.lua
echo "-- bluetooth.lua.d --"
ls /usr/share/wireplumber/bluetooth.lua.d/ 2>/dev/null
echo "-- which monitors exist as globals --"
grep -rn "^[a-z_]*monitor" /usr/share/wireplumber/main.lua.d/*.lua /usr/share/wireplumber/bluetooth.lua.d/*.lua 2>/dev/null | grep -v "\.enabled" | head -20

echo
echo "===== 2. rewrite config (99- so it wins over 90-enable-all) ====="
rm -f /etc/wireplumber/main.lua.d/51-k50-screencast-only.lua
cat > /etc/wireplumber/main.lua.d/99-k50-screencast-only.lua <<'EOF'
-- K50: wireplumber 只当 PipeWire 会话管理器（给 OBS 屏幕采集建链接）
-- 不创建任何设备节点：音频仍由 PulseAudio 16.1 负责，采集/蓝牙不受影响
if alsa_monitor then alsa_monitor.enabled = false end
if v4l2_monitor then v4l2_monitor.enabled = false end
if libcamera_monitor then libcamera_monitor.enabled = false end
if bluez_monitor then bluez_monitor.enabled = false end
if bluetooth_monitor then bluetooth_monitor.enabled = false end
if default_policy then default_policy.enabled = true end
EOF
cat /etc/wireplumber/main.lua.d/99-k50-screencast-only.lua

echo
echo "===== 3. restart sequence ====="
U systemctl --user reset-failed wireplumber.service 2>&1
U systemctl --user restart pipewire.socket pipewire.service 2>&1
sleep 3
U systemctl --user start wireplumber.service 2>&1
sleep 5
U systemctl --user --no-pager status wireplumber.service pipewire.service 2>&1 | egrep 'Active:|Main PID|status=' | head -8
echo "-- wireplumber log tail --"
U journalctl --user -u wireplumber.service --no-pager -n 15 2>&1 | tail -12

echo
echo "===== 4. nodes (expect no alsa/v4l2) + clients ====="
U pw-cli ls Node 2>&1 | egrep 'node.name|media.class' | paste - - | head -20
U pw-dump 2>/dev/null | python3 -c "
import json,sys
for o in json.load(sys.stdin):
    if o.get('type','').endswith('Client'):
        print('CLIENT', o.get('info',{}).get('props',{}).get('application.name'))
"

echo
echo "===== 5. audio still PulseAudio ====="
U pactl info 2>&1 | egrep 'Server Name|Server Version|Default Sink' | head -3
echo DONE
