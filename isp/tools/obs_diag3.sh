#!/bin/bash
XAR=$(ls /run/user/1000/xauth_* 2>/dev/null | head -1)
U() { runuser -u k50 -- env XDG_RUNTIME_DIR=/run/user/1000 DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/1000/bus WAYLAND_DISPLAY=wayland-0 DISPLAY=:1 XAUTHORITY=$XAR "$@"; }

echo "===== 1. portal processes ====="
pgrep -af "xdg-desktop-portal" | head -6
pgrep -af "kwin_wayland" | head -3
pgrep -af "pipewire" | head -6

echo
echo "===== 2. journal 22:10-22:22 (no touch-move noise) ====="
journalctl -b --since "22:09" --until "22:23" --no-pager 2>/dev/null | grep -aiE "portal|screencast|pipewire|kwin|obs" | grep -av "touch move" | tail -60

echo
echo "===== 3. current OBS log: pipewire lines ====="
LOG=$(ls -t /home/k50/.config/obs-studio/logs/*.txt 2>/dev/null | head -1); echo "$LOG"
grep -aE "pipewire|screencast|PipeWire|error|Stream" "$LOG" 2>/dev/null | tail -25

echo
echo "===== 4. pipewire node tree ====="
U pw-dump 2>/dev/null | python3 -c "
import json,sys
try: d=json.load(sys.stdin)
except Exception as e: print('dump err', e); raise SystemExit
for o in d:
    t=o.get('type','')
    if t.endswith('Node'):
        i=o.get('info',{}); p=i.get('props',{})
        print('NODE', p.get('node.name'), '|', p.get('media.class'), '| state=', i.get('state'), '|', p.get('node.description'))
    elif t.endswith('Client'):
        p=o.get('info',{}).get('props',{})
        print('CLIENT', p.get('application.name'), '|', p.get('pipewire.access'))
" 2>&1 | head -30

echo
echo "===== 5. pw-top (1 batch) ====="
U pw-top -b -n 1 2>&1 | head -18

echo
echo "===== 6. kwin screencast / screenshot journal lines ====="
journalctl -b --no-pager 2>/dev/null | grep -aiE "screencast|screen.?shot|ScreenCast" | tail -25

echo
echo "===== 7. portal-kde debug status ====="
U systemctl --user is-active xdg-desktop-portal.service xdg-desktop-portal-kde.service plasma-xdg-desktop-portal-kde.service 2>&1 | head -6
U systemctl --user list-units --all --no-pager 2>/dev/null | grep -aiE "portal|pipewire" | head -12
echo DONE
