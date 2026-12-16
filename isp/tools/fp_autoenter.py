#!/usr/bin/env python3
"""Inject the Enter key into the konsole pty that runs the interactive ta_host.

Luis's keyboard no longer reaches that window (probably the BT keyboard dropped),
so we write the newline straight into konsole's pty master instead: open
/proc/<konsole>/fd/<ptmx> and write b"\n".  Verified working at 00:13 -- a single
write advanced the host from "lift the finger FULLY, then press Enter" to
"preprocess_success_count=1" + "[auth] UP status=0 irq_type=0x00000004".

Prompt -> delay: give Luis time to place / lift the finger after reading the
prompt on screen.
"""
import os
import subprocess
import time

LOG = "/home/k50/fp_auth_manual.log"
DELAY_DOWN = 3.0   # after "put the ENROLLED finger ... then press Enter"
DELAY_UP = 2.5     # after "lift the finger FULLY, then press Enter"
BUDGET = 420.0


def find_ptm():
    try:
        pids = subprocess.check_output(["pgrep", "-x", "konsole"]).decode().split()
    except subprocess.CalledProcessError:
        return None
    for pid in pids:
        d = "/proc/%s/fd" % pid
        try:
            fds = os.listdir(d)
        except OSError:
            continue
        for fd in fds:
            try:
                if os.readlink(os.path.join(d, fd)) == "/dev/ptmx":
                    return os.path.join(d, fd)
            except OSError:
                continue
    return None


def tail1():
    try:
        with open(LOG, "rb") as f:
            f.seek(0, 2)
            size = f.tell()
            f.seek(max(0, size - 4096))
            lines = f.read().decode("utf-8", "replace").splitlines()
        return size, (lines[-1].strip() if lines else "")
    except OSError:
        return 0, ""


def prompt_count():
    try:
        with open(LOG, "rb") as f:
            return f.read().decode("utf-8", "replace").count("then press Enter")
    except OSError:
        return 0


def main():
    t0 = time.time()
    # Start at 0, NOT at the current count: a prompt already sitting in the log
    # (the host is blocked on it right now) must still get its Enter.  Observed
    # 00:19 -- starting at prompt_count() deadlocked press 1/8 forever.
    seen = 0
    print("[autoenter] start, prompts already in log: %d" % prompt_count(), flush=True)
    while time.time() - t0 < BUDGET:
        size, line = tail1()
        if "auth] done" in line or "MANUAL AUTH RESULT" in line:
            print("[autoenter] host finished", flush=True)
            return
        if "then press Enter" in line:
            n = prompt_count()
            if n != seen:
                delay = DELAY_DOWN if "put the ENROLLED finger" in line else DELAY_UP
                print("[autoenter] prompt #%d -> wait %.1fs then Enter | %s"
                      % (n, delay, line[:70]), flush=True)
                time.sleep(delay)
                ptm = find_ptm()
                if not ptm:
                    print("[autoenter] no konsole pty master; retry", flush=True)
                    time.sleep(1.0)
                    continue
                try:
                    with open(ptm, "wb", buffering=0) as f:
                        f.write(b"\n")
                    seen = n
                    print("[autoenter] Enter sent (prompt #%d)" % n, flush=True)
                except OSError as e:
                    print("[autoenter] write failed: %s" % e, flush=True)
                    time.sleep(0.5)
        time.sleep(0.25)
    print("[autoenter] budget exhausted", flush=True)


if __name__ == "__main__":
    main()
