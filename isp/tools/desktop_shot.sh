#!/bin/bash
U() { runuser -u k50 -- env XDG_RUNTIME_DIR=/run/user/1000 DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/1000/bus WAYLAND_DISPLAY=wayland-0 DISPLAY=:1 XAUTHORITY=$(ls /run/user/1000/xauth_* | head -1) "$@"; }

echo "===== A. spectacle present? ====="
if ! command -v spectacle >/dev/null 2>&1; then
  echo "installing spectacle..."
  DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends spectacle 2>&1 | tail -6
fi
command -v spectacle

echo
echo "===== B. take a screenshot (fullscreen, background, no notify) ====="
rm -f /root/shot1.png /home/k50/shot1.png
U spectacle -b -n -f -o /root/shot1.png 2>&1 | tail -5
sleep 2
ls -l /root/shot1.png 2>&1
if [ ! -s /root/shot1.png ]; then
  echo "-- retry writing to /tmp --"
  U spectacle -b -n -f -o /tmp/shot1.png 2>&1 | tail -5
  ls -l /tmp/shot1.png 2>&1
  cp /tmp/shot1.png /root/shot1.png 2>/dev/null
fi
file /root/shot1.png 2>&1

echo
echo "===== C. OBS profile / canvas resolution ====="
ls /home/k50/.config/obs-studio/basic/profiles/ 2>&1
for f in /home/k50/.config/obs-studio/basic/profiles/*/basic.ini; do echo "-- $f"; grep -a 'BaseCX\|BaseCY\|OutputCX\|OutputCY\|Rescale\|ScaleType' "$f"; done

echo
echo "===== D. scene json: source transform ====="
python3 - <<'PY'
import json,glob
for f in glob.glob('/home/k50/.config/obs-studio/basic/scenes/*.json'):
    try: d=json.load(open(f))
    except Exception as e: print('ERR',f,e); continue
    print('==',f)
    for s in d.get('sources',[]):
        print('source:', s.get('name'), s.get('id'), 'settings keys:', list(s.get('settings',{}).keys()))
    for it in d.get('scene_items',[]):
        print('item:', it.get('name'), 'transform=', json.dumps(it.get('transform',{})))
        print('   private=', json.dumps(it.get('private_settings',{}))[:200])
PY

echo
echo "===== E. OBS window state (fullscreen?) via KWin queryWindowInfo ====="
U qdbus org.kde.KWin /KWin org.kde.KWin.queryWindowInfo 2>&1 | head -20
echo DONE
