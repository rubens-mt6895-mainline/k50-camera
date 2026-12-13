#!/bin/bash
E="XDG_RUNTIME_DIR=/run/user/1000 DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/1000/bus WAYLAND_DISPLAY=wayland-0 DISPLAY=:1"
XA=$(ls /run/user/1000/xauth_* | head -1)
U() { runuser -u k50 -- env $E XAUTHORITY=$XA "$@"; }
PROF=/home/k50/.config/obs-studio/basic/profiles/Untitled/basic.ini
SCENE=/home/k50/.config/obs-studio/basic/scenes/Untitled.json
TS=$(date +%H%M%S)

echo "===== A. scene JSON structure (before) ====="
python3 - "$SCENE" <<'PY'
import json,sys
d=json.load(open(sys.argv[1]))
for s in d.get('sources',[]):
    if s.get('id')=='scene':
        st=s.get('settings',{})
        print("scene settings keys:", list(st.keys()))
        print("items:", json.dumps(st.get('items'), ensure_ascii=False, indent=1)[:1200])
        print("custom_size:", st.get('custom_size'), "id_counter:", st.get('id_counter'))
PY

echo
echo "===== B. rewrite canvas (Base 3200x1440, Output 1600x720) + source transform ====="
cp -n "$PROF" "$PROF.bak-$TS" 2>/dev/null; cp -n "$SCENE" "$SCENE.bak-$TS" 2>/dev/null
python3 - "$PROF" "$SCENE" <<'PY'
import json,re,sys
prof, scene = sys.argv[1], sys.argv[2]

txt=open(prof).read()
def setkv(t,k,v):
    if re.search(r'(?m)^%s=' % k, t):
        return re.sub(r'(?m)^%s=.*$' % k, '%s=%s' % (k,v), t)
    return t.rstrip('\n')+'\n%s=%s\n' % (k,v)
for k,v in [('BaseCX','3200'),('BaseCY','1440'),('OutputCX','1600'),('OutputCY','720')]:
    txt=setkv(txt,k,v)
open(prof,'w').write(txt)
print("basic.ini now:")
for line in open(prof):
    if re.match(r'^(BaseC|OutputC|Rescale|ScaleType|RecFormat2|RecEncoder)', line): print("  ", line.rstrip())

d=json.load(open(scene))
changed=False
for s in d.get('sources',[]):
    if s.get('id')=='scene':
        st=s.setdefault('settings',{})
        for it in st.get('items',[]) or []:
            print("item before:", json.dumps(it, ensure_ascii=False)[:400])
            # normalise: fill the canvas exactly, no rotation
            if 'pos' in it or 'scale' in it or 'rot' in it:
                it['pos']={"x":0.0,"y":0.0}
                it['scale']={"x":1.0,"y":1.0}
                it['rot']=0.0
                it['alignment']=5
                it['bounds']={"x":0.0,"y":0.0}
                it['bounds_type']=0
                it['bounds_align']=0
                changed=True
            print("item after :", json.dumps(it, ensure_ascii=False)[:400])
        st['custom_size']=False
if changed:
    json.dump(d, open(scene,'w'), ensure_ascii=False)
    print("scene items updated")
else:
    print("!! no transform keys found in items; scene left unchanged")
PY

echo
echo "===== C. relaunch OBS (GL override, detached) ====="
pkill -x obs 2>/dev/null; sleep 2
setsid nohup runuser -u k50 -- env $E XAUTHORITY=$XA MESA_GL_VERSION_OVERRIDE=3.3 MESA_GLSL_VERSION_OVERRIDE=330 /usr/bin/obs </dev/null >/tmp/obs_now.log 2>&1 &
sleep 25
pgrep -ax obs || echo "!! obs not running"

echo
echo "===== D. OBS log tail ====="
L=$(ls -t /home/k50/.config/obs-studio/logs/ | head -1); echo "log: $L"
grep -a -n "Size:\|streaming\|Startup complete\|error\|Failed" "/home/k50/.config/obs-studio/logs/$L" | tail -20

echo
echo "===== E. pipewire node states ====="
U pw-dump 2>/dev/null | python3 -c "
import json,sys
d=json.load(sys.stdin)
for o in d:
    if o.get('type')=='PipeWire:Interface:Node':
        p=o.get('info',{}).get('props',{})
        n=p.get('node.name','')
        if n in ('kwin_wayland','obs') or 'kwin' in n or n=='obs':
            print(n, '| state=', o.get('info',{}).get('state'), '| media=', p.get('media.class'), '| size=', p.get('spa:video/format.size') or p.get('format.size') or '-', '| fmt=', p.get('spa:video/format.format') or '-')
"

echo
echo "===== F. desktop screenshot with OBS running ====="
rm -f /root/shot_obs_on.png
timeout 60 ffmpeg -hide_banner -loglevel error -device /dev/dri/card0 -f kmsgrab -i - -frames:v 1 -vf 'hwdownload,format=bgra,transpose=2' -update 1 -y /root/shot_obs_on.png 2>&1 | tail -2
ls -l /root/shot_obs_on.png
echo DONE
