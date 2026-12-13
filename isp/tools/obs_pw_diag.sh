#!/bin/bash
U() { runuser -u k50 -- env XDG_RUNTIME_DIR=/run/user/1000 DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/1000/bus WAYLAND_DISPLAY=wayland-0 DISPLAY=:1 XAUTHORITY=$(ls /run/user/1000/xauth_* | head -1) "$@"; }

echo "===== A. pipewire-related packages ====="
dpkg -l 2>/dev/null | egrep -i 'wireplumber|pipewire|xdg-desktop-portal' | awk '{print $1, $2, $3}'

echo
echo "===== B. any session-manager module present? ====="
ls /usr/lib/aarch64-linux-gnu/pipewire-0.3/ 2>/dev/null | head -40
echo "-- grep session-manager in configs --"
grep -rn "session-manager\|session.manager\|wireplumber\|media-session" /usr/share/pipewire/ /etc/pipewire/ 2>/dev/null | head -20
echo "-- executables --"
ls -l /usr/bin/pipewire* /usr/bin/wireplumber* /usr/bin/pipewire-media-session 2>&1 | head -20

echo
echo "===== C. live pipewire state + links ====="
U systemctl --user status pipewire.socket pipewire.service --no-pager 2>&1 | egrep 'Active:|Loaded:|Main PID|├|└' | head -20
echo "-- nodes/links --"
U pw-link -l 2>&1 | head -30
echo "-- pw-cli info of kwin node --"
U pw-dump 2>/dev/null | python3 -c "
import json,sys
d=json.load(sys.stdin)
for o in d:
    t=o.get('type','')
    if t.endswith('Node'):
        i=o.get('info',{}); p=i.get('props',{})
        print('NODE id=%s %s class=%s state=%s' % (o.get('id'), p.get('node.name'), p.get('media.class'), i.get('state')))
        for k in ('node.virtual','node.pause-on-idle','node.driver','api.portal','stream.is-live','media.role','node.link-group','session.id','client.id'):
            if k in p: print('    %s=%s' % (k, p[k]))
    if t.endswith('Link'):
        print('LINK', o.get('id'), o.get('info',{}).get('output-node-id'), '->', o.get('info',{}).get('input-node-id'))
" 2>&1 | head -40

echo
echo "===== D. xdg-desktop-portal journal (any screencast errors) ====="
journalctl -b _COMM=xdg-desktop-portal --no-pager 2>/dev/null | tail -20
journalctl -b _COMM=xdg-desktop-portal-kde --no-pager 2>/dev/null | tail -25

echo
echo "===== E. full OBS log of the failed attempt ====="
f="/home/k50/.config/obs-studio/logs/2026-10-11 22-11-16.txt"
ls -l "$f" 2>&1
grep -an -i 'pipewire\|egl\|error\|fail\|stream\|monitor\|capture' "$f" 2>/dev/null | head -60

echo
echo "===== F. kwin screencast-related journal 22:09-22:25 (deduped) ====="
journalctl -b --since "22:09" --until "22:25" 2>/dev/null | egrep -i 'screencast|screen.?cast|pipewire|zwp_|zkde|drm:|EGL|tiles' | grep -v "touch move" | sort | uniq -c | sort -rn | head -30
echo DONE
