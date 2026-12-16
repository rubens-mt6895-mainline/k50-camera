#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
fp_cued_auth.py -- screen-free interactive fingerprint auth driver for K50.

Why this exists
---------------
The ta_host `auth N` interactive path needs a human to (a) place the finger on the
sensor, (b) press Enter, (c) lift the finger, (d) press Enter.  The non-interactive
path captures frames on its own schedule, uncorrelated with the finger, so it never
reaches a real comparison (run4: 19 captures, 6 NOT_MATCH comparisons, 0 matches).

Luis' K50 keyboard is unreliable and the konsole window does not render the host's
output (pipe buffering), so the prompts cannot be seen.  Instead this driver owns a
pty: it spawns ta_host with stdin+stdout+stderr on the pty slave, watches the output
for the two prompts, and signals Luis with
  * two rising beeps (1500 Hz x2) + a kdialog popup  "① put the finger down"
  * one low beep   (900 Hz)     + a kdialog popup      "② lift the finger"
then writes the carriage return into the pty master for him.

Usage:  python3 /root/fp_cued_auth.py [n_presses]     (default 8)

Env knobs: FP_PLACE_WAIT (default 4.0 s), FP_LIFT_WAIT (default 3.0 s),
           FP_LOG (default /home/k50/fp_cued_auth.log)
"""
import os
import pty
import select
import subprocess
import sys
import time

NP = int(sys.argv[1]) if len(sys.argv) > 1 else 8
PLACE_WAIT = float(os.environ.get("FP_PLACE_WAIT", "3.0"))
LIFT_WAIT = float(os.environ.get("FP_LIFT_WAIT", "3.0"))
TA_LOG_LEVEL = os.environ.get("FP_TA_LOG_LEVEL", "3")
LOG = os.environ.get("FP_LOG", "/home/k50/fp_cued_auth.log")
CUE_PLACE = "/root/cue_place.wav"
CUE_LIFT = "/root/cue_lift.wav"
PLACE_REPEAT = int(os.environ.get("FP_PLACE_REPEAT", "3"))
LIFT_REPEAT = int(os.environ.get("FP_LIFT_REPEAT", "2"))
FIRST_WAIT = float(os.environ.get("FP_FIRST_WAIT", "12.0"))

_xa = subprocess.run("ls /run/user/1000/xauth_* 2>/dev/null | head -1",
                     shell=True, capture_output=True, text=True).stdout.strip()
K50_ENV = ["XDG_RUNTIME_DIR=/run/user/1000", "WAYLAND_DISPLAY=wayland-0",
           "DISPLAY=:1", "XAUTHORITY=" + _xa,
           "DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/1000/bus"]


def popup(msg, secs=7):
    subprocess.Popen(["runuser", "-u", "k50", "--", "env"] + K50_ENV +
                     ["kdialog", "--title", "指纹", "--passivepopup", msg, str(secs)],
                     stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


def beep(path, times=1):
    for _ in range(max(1, times)):
        subprocess.Popen(["aplay", "-q", path], stdout=subprocess.DEVNULL,
                         stderr=subprocess.DEVNULL)
        time.sleep(0.24)


def main():
    master, slave = pty.openpty()
    env = dict(os.environ, TA_PRESS="1", GOODIXTA_QUIET="1",
               TA_LOG_LEVEL=TA_LOG_LEVEL)
    logf = open(LOG, "wb", buffering=0)
    proc = subprocess.Popen(["/opt/goodixta/bin/ta_host", "ta/goodixfp.ta", "auth", str(NP)],
                            cwd="/opt/goodixta", stdin=slave, stdout=slave, stderr=slave,
                            env=env)
    os.close(slave)

    buf = b""
    seen_place = 0
    seen_lift = 0
    popup("准备开始指纹测试：共 %d 次\n弹窗/3声高音 = 轻贴传感器\n弹窗/2声低音 = 抬起手指" % NP, 14)

    def handle():
        nonlocal buf, seen_place, seen_lift
        txt = buf.decode("utf-8", "replace")
        n_place = txt.count("put the ENROLLED finger on the sensor")
        n_lift = txt.count("lift the finger FULLY")
        while seen_place < n_place:
            seen_place += 1
            print("[cue] #%d PLACE (beep x%d + popup)" % (seen_place, PLACE_REPEAT), flush=True)
            beep(CUE_PLACE, PLACE_REPEAT)
            popup("第 %d/%d 次：① 轻贴传感器\n盖满、停住别动\n（别按到电源键）" % (seen_place, NP), 8)
            time.sleep(PLACE_WAIT if seen_place > 1 else max(PLACE_WAIT, FIRST_WAIT))
            os.write(master, b"\n")
            print("[cue] #%d PLACE -> Enter" % seen_place, flush=True)
        while seen_lift < n_lift:
            seen_lift += 1
            print("[cue] #%d LIFT (beep x%d + popup)" % (seen_lift, LIFT_REPEAT), flush=True)
            beep(CUE_LIFT, LIFT_REPEAT)
            popup("第 %d/%d 次：② 完全抬起手指" % (seen_lift, NP))
            time.sleep(LIFT_WAIT)
            os.write(master, b"\n")
            print("[cue] #%d LIFT -> Enter" % seen_lift, flush=True)

    deadline = time.time() + 600
    while time.time() < deadline:
        r, _, _ = select.select([master], [], [], 0.25)
        if r:
            try:
                data = os.read(master, 65536)
            except OSError:
                break
            if not data:
                break
            logf.write(data)
            buf += data
        handle()
        if proc.poll() is not None:
            time.sleep(0.6)
            try:
                while True:
                    d = os.read(master, 65536)
                    if not d:
                        break
                    logf.write(d)
                    buf += d
            except OSError:
                pass
            break

    txt = buf.decode("utf-8", "replace")
    hits = [l for l in txt.splitlines()
            if "MATCH!" in l or "get user id" in l or "done (matched" in l]
    print("[cued] result lines:", flush=True)
    for h in hits:
        print("   " + h, flush=True)
    ok = any("MATCH!" in l for l in hits)
    popup("指纹测试结束：%s" % ("命中 ✓" if ok else "本次未命中"), 10)
    print("[cued] MATCH_FOUND=%s log=%s" % (ok, LOG), flush=True)


if __name__ == "__main__":
    main()
