#!/bin/bash
XAR=$(ls /run/user/1000/xauth_* 2>/dev/null | head -1)
U() { runuser -u k50 -- env XDG_RUNTIME_DIR=/run/user/1000 DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/1000/bus WAYLAND_DISPLAY=wayland-0 DISPLAY=:1 XAUTHORITY=$XAR "$@"; }

echo "===== 1. ffmpeg / kmsgrab support ====="
which ffmpeg || echo "ffmpeg MISSING"
ffmpeg -hide_banner -devices 2>/dev/null | grep -i kmsgrab
echo "-- kmsgrab options --"
ffmpeg -hide_banner -h demuxer=kmsgrab 2>&1 | head -30

echo
echo "===== 2. DRM cards/planes ====="
ls -l /dev/dri/
for c in /sys/class/drm/card*/device/uevent; do echo "== $c"; head -4 "$c" 2>/dev/null; done

echo
echo "===== 3. kmsgrab test: raw grab 3 s, count frames ====="
timeout 12 ffmpeg -hide_banner -loglevel warning -device /dev/dri/card0 -f kmsgrab -framerate 30 -i - -frames:v 20 -f null - 2>&1 | tail -8
echo "rc=$?"

echo
echo "===== 4. kmsgrab + hwdownload to h264 file (5 s) ====="
rm -f /tmp/kmsgrab_test.mkv
timeout 25 ffmpeg -hide_banner -loglevel warning -device /dev/dri/card0 -f kmsgrab -framerate 30 -i - -frames:v 60 \
  -vf 'hwdownload,format=bgr0' -c:v libx264 -preset ultrafast -qp 26 -y /tmp/kmsgrab_test.mkv 2>&1 | tail -10
ls -l /tmp/kmsgrab_test.mkv 2>&1
ffprobe -hide_banner -v error -show_entries stream=codec_name,width,height,nb_frames -of default=nw=1 /tmp/kmsgrab_test.mkv 2>&1 | head -8

echo
echo "===== 5. OBS scene: pipewire source settings / restore token ====="
grep -ao '"restore_token"[^,]*' /home/k50/.config/obs-studio/basic/scenes/*.json 2>/dev/null | head -5
python3 - <<'PY' 2>&1 | head -30
import json, glob
for f in glob.glob('/home/k50/.config/obs-studio/basic/scenes/*.json'):
    try: d = json.load(open(f))
    except Exception as e: print('ERR', f, e); continue
    for s in d.get('sources', []):
        if 'pipewire' in json.dumps(s.get('id','')):
            print(f.split('/')[-1], s.get('name'), s.get('id'))
            print('  settings:', json.dumps(s.get('settings', {}))[:300])
PY

echo
echo "===== 6. live pipewire nodes now ====="
U pw-dump 2>/dev/null | python3 -c "
import json,sys
d=json.load(sys.stdin)
for o in d:
    if o.get('type','').endswith('Node'):
        i=o.get('info',{}); p=i.get('props',{})
        print('NODE', p.get('node.name'), '|', p.get('media.class'), '| state=', i.get('state'))
    if o.get('type','').endswith('Client'):
        print('CLIENT', o.get('info',{}).get('props',{}).get('application.name'))
" 2>&1 | head -25
echo DONE
