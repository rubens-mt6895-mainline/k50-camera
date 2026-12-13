#!/bin/bash
# 安装会话管理器（wireplumber，仅做 PipeWire 会话管理，不接管任何设备）
set -u
U() { runuser -u k50 -- env XDG_RUNTIME_DIR=/run/user/1000 DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/1000/bus WAYLAND_DISPLAY=wayland-0 DISPLAY=:1 XAUTHORITY=$(ls /run/user/1000/xauth_* | head -1) "$@"; }

echo "===== 1. install wireplumber (no recommends) ====="
DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends wireplumber 2>&1 | tail -12
dpkg -l | egrep 'wireplumber|libwireplumber|liblua5' | awk '{print $1,$2,$3}'

echo
echo "===== 2. config: session manager only, no device monitoring ====="
mkdir -p /etc/wireplumber/main.lua.d
cat > /etc/wireplumber/main.lua.d/51-k50-screencast-only.lua <<'EOF'
-- K50: wireplumber 只当 PipeWire 会话管理器（给 OBS 屏幕采集建链接用）
-- 不创建任何 ALSA/v4l2/蓝牙节点：音频仍由 PulseAudio 16.1 负责，采集/蓝牙不受影响
alsa_monitor.enabled  = false
v4l2_monitor.enabled  = false
bluez_monitor.enabled = false
EOF
cat /etc/wireplumber/main.lua.d/51-k50-screencast-only.lua

echo
echo "===== 3. is wireplumber's screencast handling in the lua policy? ====="
grep -rln "Screen\|screencast\|Stream/Input/Video" /usr/share/wireplumber/ 2>/dev/null | head
grep -rn "media.role.*Screen\|screen-cast\|screencast" /usr/share/wireplumber/scripts/*.lua 2>/dev/null | head -10

echo
echo "===== 4. restart pipewire + start wireplumber (as k50) ====="
U systemctl --user daemon-reload
U systemctl --user enable --now wireplumber.service 2>&1 | tail -3
U systemctl --user restart pipewire.socket pipewire.service 2>&1 | tail -3
sleep 6
U systemctl --user --no-pager status wireplumber.service pipewire.service 2>&1 | egrep 'Active:|Main PID|Process:|Failed' | head -10

echo
echo "===== 5. verify: PW nodes (must be NO alsa/v4l2 device nodes) ====="
U pw-cli ls Node 2>&1 | egrep 'node.name|media.class' | paste - - | head -20
echo "-- wireplumber client present? --"
U pw-dump 2>/dev/null | python3 -c "
import json,sys
for o in json.load(sys.stdin):
    if o.get('type','').endswith('Client'):
        print('CLIENT', o.get('info',{}).get('props',{}).get('application.name'))
"

echo
echo "===== 6. audio must still be PulseAudio & working ====="
U pactl info 2>&1 | egrep 'Server Name|Server Version|Default Sink' 
U pactl list short sinks 2>&1 | head -5
ps -eo user,pid,comm | grep -i pulse | head -3

echo
echo "===== 7. desktop health check ====="
ps -eo pid,stat,cmd | egrep '[k]win_wayland|[p]lasmashell|[X]wayland' | head -5
cat /sys/class/drm/card0-DSI-1/dpms 2>/dev/null
systemctl is-active k50-dpms k50-bt-up sddm 2>&1 | paste -sd' '
echo DONE
