#!/bin/bash
U() { runuser -u k50 -- env XDG_RUNTIME_DIR=/run/user/1000 DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/1000/bus WAYLAND_DISPLAY=wayland-0 DISPLAY=:1 XAUTHORITY=$(ls /run/user/1000/xauth_* | head -1) "$@"; }

echo "===== 1. session processes ====="
ps -eo pid,ppid,stat,etime,cmd | egrep '[k]win_wayland|[p]lasmashell|[X]wayland|[k]ded5|[k]smserver|[o]bs ' | head -10

echo
echo "===== 2. failed user units ====="
U systemctl --user list-units --state=failed --no-pager 2>&1 | head -10

echo
echo "===== 3. kwin/drm/EGL journal since 22:20 ====="
journalctl -b --since "22:20" --no-pager 2>/dev/null | egrep -i 'kwin|plasmashell|drm:|EGL|tiles|segmentation|abort|crash' | grep -v "touch move" | tail -30

echo
echo "===== 4. DPMS / output state ====="
cat /sys/class/drm/card0-DSI-1/dpms 2>/dev/null
cat /sys/class/drm/card0-DSI-1/status 2>/dev/null
cat /run/k50-dpms.state 2>/dev/null
echo "-- k50-dpms log tail --"
journalctl -u k50-dpms -n 6 --no-pager 2>/dev/null | tail -5

echo
echo "===== 5. kwin compositing D-Bus ====="
U qdbus org.kde.KWin /Compositor 2>&1 | head -20
U qdbus org.kde.KWin /Compositor org.kde.kwin.Compositing.active 2>&1 | head -3
U qdbus org.kde.KWin /Compositor org.kde.kwin.Compositing.compositingType 2>&1 | head -3

echo
echo "===== 6. kscreen current config ====="
U kscreen-doctor -o 2>&1 | head -25

echo
echo "===== 7. obs capture state (is it still streaming) ====="
U pw-dump 2>/dev/null | python3 -c "
import json,sys
d=json.load(sys.stdin)
nodes={}
for o in d:
    if o.get('type','').endswith('Node'):
        i=o.get('info',{}); p=i.get('props',{})
        if 'Video' in p.get('media.class','') or p.get('node.name')=='kwin_wayland':
            nodes[o.get('id')]=(p.get('node.name'), p.get('media.class'), i.get('state'))
print(nodes)
for o in d:
    if o.get('type','').endswith('Link'):
        i=o.get('info',{})
        print('LINK', i.get('output-node-id'),'->',i.get('input-node-id'))
"
echo DONE
