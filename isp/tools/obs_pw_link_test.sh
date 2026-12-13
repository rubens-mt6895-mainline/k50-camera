#!/bin/bash
# Step 1: can a manual link make the leftover screencast nodes stream?
U() { runuser -u k50 -- env XDG_RUNTIME_DIR=/run/user/1000 DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/1000/bus WAYLAND_DISPLAY=wayland-0 DISPLAY=:1 XAUTHORITY=$(ls /run/user/1000/xauth_* | head -1) "$@"; }
have() { command -v "$1" >/dev/null 2>&1; }

echo "===== 0. loaded pipewire modules (raw) ====="
U pw-cli ls Module 2>&1 | head -60

echo
echo "===== 1. ports + node states BEFORE link ====="
U pw-link -o
U pw-link -i
U pw-dump 2>/dev/null | python3 -c "
import json,sys
for o in json.load(sys.stdin):
    if o.get('type','').endswith('Node'):
        i=o.get('info',{}); p=i.get('props',{})
        print('NODE id=%s name=%s state=%s' % (o.get('id'), p.get('node.name'), i.get('state')))
"

echo
echo "===== 2. create manual link kwin_wayland:out_0 -> obs:in_0 ====="
U pw-link kwin_wayland:out_0 obs:in_0 2>&1
sleep 3
echo "-- links now --"
U pw-link -l 2>&1 | head -20
echo "-- node states after link --"
U pw-dump 2>/dev/null | python3 -c "
import json,sys
for o in json.load(sys.stdin):
    if o.get('type','').endswith('Node'):
        i=o.get('info',{}); p=i.get('props',{})
        print('NODE id=%s name=%s state=%s' % (o.get('id'), p.get('node.name'), i.get('state')))
"
echo "-- pw-top batch (2 iters) --"
if have pw-top; then U pw-top -b -n 2 2>&1 | head -25; else echo "pw-top MISSING"; fi
echo "-- unlink --"
U pw-link -d kwin_wayland:out_0 obs:in_0 2>&1
U pw-link -l 2>&1 | head -10
echo DONE
