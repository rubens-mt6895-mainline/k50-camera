#!/bin/bash
# Restore the store from the newest backup, hand it back to k50, and align the
# cue volume in enroll_self.sh.
set -u
S=/var/lib/goodixta
B=$(ls -dt /root/fpstore.bak.* 2>/dev/null | head -1)
if [ -n "${B:-}" ]; then
    echo "=== restoring from $B ==="
    cp -a "$B"/. "$S"/
fi
chown -R k50:k50 "$S"
chmod 700 "$S"; chmod 600 "$S"/* 2>/dev/null
echo "=== store now ==="; ls -l "$S"

F=/opt/goodixta/enroll_self.sh
sed -i 's/wpctl set-volume @DEFAULT_AUDIO_SINK@ 0.25/wpctl set-volume @DEFAULT_AUDIO_SINK@ 0.40/' "$F"
grep -n 'set-volume' "$F"
echo "=== volume ==="
su k50 -c "env XDG_RUNTIME_DIR=/run/user/1000 DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/1000/bus wpctl get-volume @DEFAULT_AUDIO_SINK@"
