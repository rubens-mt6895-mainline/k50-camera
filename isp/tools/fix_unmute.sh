#!/bin/bash
set -u
F=/opt/goodixta/enroll_self.sh
python3 - "$F" <<'PY'
import io, sys
p = sys.argv[1]
s = io.open(p, encoding='utf-8').read()
old = '$VC wpctl set-volume @DEFAULT_AUDIO_SINK@ 0.40 >/dev/null 2>&1 || true'
new = ('$VC wpctl set-mute @DEFAULT_AUDIO_SINK@ 0 >/dev/null 2>&1; '
       '$VC wpctl set-volume @DEFAULT_AUDIO_SINK@ 0.40 >/dev/null 2>&1 || true')
n = s.count(old)
s = s.replace(old, new)
io.open(p, 'w', encoding='utf-8').write(s)
print('replaced', n)
PY
grep -n 'set-mute\|set-volume' "$F"
echo "=== cue test as k50 ==="
su k50 -c "env XDG_RUNTIME_DIR=/run/user/1000 DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/1000/bus pw-play /opt/goodixta/cues/press.wav"; echo "rc=$?"
su k50 -c "env XDG_RUNTIME_DIR=/run/user/1000 DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/1000/bus wpctl get-volume @DEFAULT_AUDIO_SINK@"
