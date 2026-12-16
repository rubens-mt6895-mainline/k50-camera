#!/usr/bin/env python3
"""Generate the three enrollment cue tones (plain sine WAVs)."""
import math, struct, wave, os, sys

OUT = "/opt/goodixta/cues"
os.makedirs(OUT, exist_ok=True)
RATE = 44100


def tone(freq, ms, vol=0.30):
    n = int(RATE * ms / 1000)
    return [vol * math.sin(2 * math.pi * freq * i / RATE) for i in range(n)]


def gap(ms):
    return [0.0] * int(RATE * ms / 1000)


def write(name, samples):
    path = os.path.join(OUT, name)
    with wave.open(path, "w") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(RATE)
        w.writeframes(b"".join(struct.pack("<h", int(max(-1, min(1, s)) * 32767)) for s in samples))
    print(path)


write("press.wav", tone(660, 120) + gap(60) + tone(880, 160))
write("lift.wav", tone(440, 260))
write("done.wav", tone(660, 100) + gap(50) + tone(880, 100) + gap(50) + tone(1175, 200))
