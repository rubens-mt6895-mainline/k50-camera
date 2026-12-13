#!/bin/bash
# Fix the silent cue: drop the useless `su` (the script already runs as k50) and
# pin the sink volume to a level that is audible but not loud.
set -u
F=/opt/goodixta/enroll_self.sh
cp -a "$F" "$F.bak.$(date +%s)"

python3 - "$F" <<'PY'
import io, sys
p = sys.argv[1]
s = io.open(p, encoding='utf-8').read()

old_beep = 'beep() { [ -r "$CUES/$1.wav" ] && su -s /bin/sh "$(id -un)" -c "$VC pw-play $CUES/$1.wav" >/dev/null 2>&1 || true; }'
new_beep = ('beep() { [ -r "$CUES/$1.wav" ] || return 0; '
            '$VC pw-play "$CUES/$1.wav" >/dev/null 2>&1 || '
            'aplay -q -D default "$CUES/$1.wav" >/dev/null 2>&1 || true; }')
assert old_beep in s, 'main beep() not found'
s = s.replace(old_beep, new_beep)

old_w = 'beep() { su -s /bin/sh "$(id -un)" -c "$VC pw-play /opt/goodixta/cues/$1.wav" >/dev/null 2>&1 || true; }'
new_w = ('beep() { [ -r "/opt/goodixta/cues/$1.wav" ] || return 0; '
         '$VC pw-play "/opt/goodixta/cues/$1.wav" >/dev/null 2>&1 || '
         'aplay -q -D default "/opt/goodixta/cues/$1.wav" >/dev/null 2>&1 || true; }')
assert old_w in s, 'watcher beep() not found'
s = s.replace(old_w, new_w)

anchor = 'VC="env XDG_RUNTIME_DIR=/run/user/1000 DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/1000/bus"'
assert anchor in s
s = s.replace(anchor, anchor + '\n$VC wpctl set-volume @DEFAULT_AUDIO_SINK@ 0.40 >/dev/null 2>&1 || true', 1)

io.open(p, 'w', encoding='utf-8').write(s)
print('patched', p)
PY

echo "--- beep lines ---"
grep -n 'beep()\|wpctl set-volume' "$F"
echo "--- smoke test (one press cue) ---"
timeout 20 bash -c 'VC="env XDG_RUNTIME_DIR=/run/user/1000 DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/1000/bus"; $VC pw-play /opt/goodixta/cues/press.wav; echo "pw-play rc=$?"'
