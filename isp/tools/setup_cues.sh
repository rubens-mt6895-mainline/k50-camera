#!/bin/bash
# Build the press/lift audible cues on the device and install the log watcher.
set -u
DEV=root@10.140.181.68
KEY=/home/luis/.ssh/k50_key
OPTS="-o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=10 -o BatchMode=yes"

ssh -i "$KEY" $OPTS "$DEV" 'set -e
mkdir -p /opt/goodixta/cues
python3 - <<PYEOF
import math, struct, wave

def tone(path, freqs, amp=0.85, rate=44100):
    frames = bytearray()
    for f, ms, gap_ms in freqs:
        n = int(rate * ms / 1000.0)
        for i in range(n):
            v = int(amp * 32767 * math.sin(2 * math.pi * f * i / rate))
            frames += struct.pack("<h", v)
        g = int(rate * gap_ms / 1000.0)
        frames += b"\x00\x00" * g
    w = wave.open(path, "wb")
    w.setnchannels(1); w.setsampwidth(2); w.setframerate(rate)
    w.writeframes(bytes(frames)); w.close()

# press: two rising beeps (clear, urgent)
tone("/opt/goodixta/cues/press.wav", [(1046, 130, 60), (1318, 200, 0)])
# lift: one low short beep
tone("/opt/goodixta/cues/lift.wav", [(392, 150, 0)])
# done: three fast rising beeps
tone("/opt/goodixta/cues/done.wav", [(880, 100, 40), (1108, 100, 40), (1318, 220, 0)])
PYEOF
chmod 644 /opt/goodixta/cues/*.wav
ls -l /opt/goodixta/cues/

echo "--- volume tools ---"
for c in wpctl pactl amixer; do if command -v "$c" >/dev/null 2>&1; then echo "have $c"; fi; done
su k50 -c "XDG_RUNTIME_DIR=/run/user/1000 pactl get-sink-volume @DEFAULT_SINK@ 2>/dev/null | head -2" || true

echo "--- test beep (press cue) ---"
su k50 -c "XDG_RUNTIME_DIR=/run/user/1000 pw-play /opt/goodixta/cues/press.wav" 2>&1 | tail -2 || \
  su k50 -c "XDG_RUNTIME_DIR=/run/user/1000 aplay -q /opt/goodixta/cues/press.wav" 2>&1 | tail -2
echo "beep sent"'
