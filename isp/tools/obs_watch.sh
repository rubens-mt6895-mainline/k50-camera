#!/bin/bash
# 采样：OBS 屏幕采集期间 PipeWire 节点/链接状态 + OBS 日志尾，每 2 秒一行，共 150 次（5 分钟）
U() { runuser -u k50 -- env XDG_RUNTIME_DIR=/run/user/1000 DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/1000/bus WAYLAND_DISPLAY=wayland-0 DISPLAY=:1 XAUTHORITY=$(ls /run/user/1000/xauth_* | head -1) "$@"; }
LOG=/root/obs_watch.log
: > "$LOG"
echo "# start $(date +%H:%M:%S) pid=$$" >> "$LOG"
for i in $(seq 1 150); do
  TS=$(date +%H:%M:%S)
  STATE=$(U pw-dump 2>/dev/null | python3 -c "
import json,sys
try: d=json.load(sys.stdin)
except Exception: print('dump-parse-error'); raise SystemExit
nodes={}
for o in d:
    t=o.get('type','')
    if t.endswith('Node'):
        i=o.get('info',{}); p=i.get('props',{})
        nodes[o.get('id')]=(p.get('node.name','?'), p.get('media.class','?'), i.get('state','?'))
parts=[]
for k in sorted(nodes): parts.append('%s=%s[%s:%s]' % (k, nodes[k][0], nodes[k][2], nodes[k][1]))
links=[]
for o in d:
    if o.get('type','').endswith('Link'):
        i=o.get('info',{})
        links.append('%s->%s' % (i.get('output-node-id'), i.get('input-node-id')))
print(' '.join(parts) + ' | LINKS: ' + (','.join(links) if links else 'none'))
" 2>/dev/null)
  NEWEST=$(ls -t /home/k50/.config/obs-studio/logs/ 2>/dev/null | head -1)
  OBSLINE=$(tail -1 "/home/k50/.config/obs-studio/logs/$NEWEST" 2>/dev/null | cut -c1-120)
  ERR=$(journalctl -b --since "$(date -d '20 seconds ago' +%H:%M:%S)" 2>/dev/null | egrep -i 'EGL_BAD_CONFIG|tiles configuration' | wc -l)
  echo "$TS | $STATE | egl_err_20s=$ERR | obs: $OBSLINE" >> "$LOG"
  sleep 2
done
echo "# end $(date +%H:%M:%S)" >> "$LOG"
