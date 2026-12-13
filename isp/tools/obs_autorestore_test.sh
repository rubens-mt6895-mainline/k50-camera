#!/bin/bash
# 让 OBS 用已存 RestoreToken 自动恢复「桌面采集」，看它是否 paused，再手工补链接看能否出帧
XAR=$(ls /run/user/1000/xauth_* | head -1)
U() { runuser -u k50 -- env XDG_RUNTIME_DIR=/run/user/1000 DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/1000/bus WAYLAND_DISPLAY=wayland-0 DISPLAY=:1 XAUTHORITY=$XAR "$@"; }

PWSTATE() {
  U pw-dump 2>/dev/null | python3 -c "
import json,sys
d=json.load(sys.stdin)
nodes={}; links=[]
for o in d:
    t=o.get('type','')
    if t.endswith('Node'):
        i=o.get('info',{}); p=i.get('props',{})
        nodes[o.get('id')]=(p.get('node.name'), p.get('media.class'), i.get('state'), p.get('client.id'))
    if t.endswith('Link'):
        i=o.get('info',{})
        links.append((i.get('output-node-id'), i.get('input-node-id')))
for k,v in nodes.items(): print('NODE %-4s %-14s %-20s state=%-10s client=%s' % (k, v[0], v[1], v[2], v[3]))
for l in links: print('LINK %s -> %s  (%s -> %s)' % (l[0], l[1], nodes.get(l[0],('?',))[0], nodes.get(l[1],('?',))[0]))
"
}

echo "===== 1. current OBS processes ====="
ps -eo pid,user,etime,cmd | grep -i "[o]bs" | head -5

echo
echo "===== 2. relaunch OBS (GL override) ====="
pkill -x obs 2>/dev/null; sleep 3
LOG0=$(ls -t /home/k50/.config/obs-studio/logs/ 2>/dev/null | head -1)
setsid runuser -u k50 -- env XDG_RUNTIME_DIR=/run/user/1000 DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/1000/bus \
  WAYLAND_DISPLAY=wayland-0 DISPLAY=:1 XAUTHORITY=$XAR \
  MESA_GL_VERSION_OVERRIDE=3.3 MESA_GLSL_VERSION_OVERRIDE=330 \
  obs </dev/null >/tmp/obs_auto.log 2>&1 &
echo "launched, waiting 15 s for possible token auto-restore..."
sleep 15
ps -eo pid,user,etime,cmd | grep -i "[o]bs" | head -3

echo
echo "===== 3. newest OBS log ====="
LOG1=$(ls -t /home/k50/.config/obs-studio/logs/ | head -1)
echo "log file: $LOG1"
if [ "$LOG1" != "$LOG0" ]; then tail -45 "/home/k50/.config/obs-studio/logs/$LOG1"; else tail -45 "/home/k50/.config/obs-studio/logs/$LOG1"; fi

echo
echo "===== 4. pipewire nodes/links after OBS start ====="
PWSTATE

echo
echo "===== 5. try to link producer -> consumer manually ====="
U pw-dump 2>/dev/null | python3 -c "
import json,sys
d=json.load(sys.stdin)
out=[]; inn=[]
for o in d:
    if o.get('type','').endswith('Node'):
        p=o.get('info',{}).get('props',{})
        cls=p.get('media.class',''); nm=p.get('node.name','')
        if cls=='Stream/Output/Video' and nm=='kwin_wayland': out.append((o.get('id'),nm))
        if cls=='Stream/Input/Video': inn.append((o.get('id'),nm))
print('%s %s' % (out[0][1] if out else 'NONE', inn[0][1] if inn else 'NONE'))
" > /tmp/pwpair
read POUT PIN < /tmp/pwpair
echo "producer=$POUT consumer=$PIN"
if [ "$POUT" != "NONE" ] && [ "$PIN" != "NONE" ]; then
  U pw-link "$POUT:out_0" "$PIN:in_0" 2>&1 || echo "pw-link failed rc=$?"
  sleep 5
  echo "-- after link --"
  PWSTATE
else
  echo "no producer/consumer pair found (capture may not be running)"
fi

echo
echo "===== 6. OBS log tail after linking ====="
tail -20 "/home/k50/.config/obs-studio/logs/$(ls -t /home/k50/.config/obs-studio/logs/ | head -1)"
echo DONE
