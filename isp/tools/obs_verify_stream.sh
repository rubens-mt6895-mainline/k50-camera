#!/bin/bash
U() { runuser -u k50 -- env XDG_RUNTIME_DIR=/run/user/1000 DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/1000/bus WAYLAND_DISPLAY=wayland-0 DISPLAY=:1 XAUTHORITY=$(ls /run/user/1000/xauth_* | head -1) "$@"; }

echo "===== 1. OBS log: the successful session ====="
LOG="/home/k50/.config/obs-studio/logs/$(ls -t /home/k50/.config/obs-studio/logs/ | head -1)"
echo "file: $LOG"
grep -an 'pipewire\|streaming\|Size\|Framerate\|Format\|record\|Encoder\|error' "$LOG" | tail -35

echo
echo "===== 2. frames really flowing? (pw-top via pty) ====="
U script -qec 'timeout 4 pw-top' /dev/null 2>&1 | head -25

echo
echo "===== 3. who owns the link + node state ====="
U pw-dump 2>/dev/null | python3 -c "
import json,sys
d=json.load(sys.stdin)
nodes={}
for o in d:
    if o.get('type','').endswith('Node'):
        i=o.get('info',{}); p=i.get('props',{})
        nodes[o.get('id')]=(p.get('node.name'), p.get('media.class'), i.get('state'), p.get('client.id'))
for k,v in nodes.items(): print('NODE', k, v)
for o in d:
    if o.get('type','').endswith('Link'):
        i=o.get('info',{}); p=i.get('info',{}).get('props',{})
        print('LINK', i.get('output-node-id'), '->', i.get('input-node-id'), '| client.id=', p.get('client.id'), p.get('link.output.node'), '->', p.get('link.input.node'))
"

echo
echo "===== 4. wireplumber alive & persistent ====="
U systemctl --user is-active wireplumber pipewire 2>&1 | paste -sd' '
U systemctl --user is-enabled wireplumber 2>&1
ls -l /etc/systemd/user/pipewire.service.wants/ 2>&1

echo
echo "===== 5. obs-websocket config (for automated record test) ====="
cat /home/k50/.config/obs-studio/plugin_config/obs-websocket/config.json 2>&1 | head -20

echo
echo "===== 6. recording output dir ====="
ls -la /home/k50/Videos/ 2>&1 | head -8
echo DONE
