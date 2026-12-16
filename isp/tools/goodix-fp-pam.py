#!/usr/bin/env python3
# goodix-fp-pam -- pam_exec step that unlocks the K50 with the Goodix sensor.
#
# WHY THIS SHAPE (forensics, 2026-10-06):
#   * Only the operator-paced TA_PRESS capture has ever matched on this
#     device (session C2: 2/8 real presses).  Capturing when the finger
#     ARRIVES (GOODIX_FP_IOC_WAIT_FINGER edge, or the resident daemon loop)
#     yields either a GF_FDT_NAV base image (garbage finger_id 3435973835)
#     or a TOO_FAST (1094) reject -- 0 matches in every free-running run.
#   * Presence detection is unavailable: /sys/bus/spi/devices/spi0.0/finger,
#     gpio-136 in /sys/kernel/debug/gpio and GOODIX_FP_IOC_FINGER_STATE all
#     stayed constant while a finger was pressed, so the driver cannot tell
#     us "a finger is on the sensor".
#   * What DOES correlate: the capture status.  `final status=1094` means the
#     frame was empty/rejected (no finger), `final status=0` or `1064` means a
#     real finger image was taken.  So this wrapper uses the status to decide
#     whether the user is even trying to use the fingerprint, and bails out
#     quickly (cheap password fallback) when they are not.
#
# Flow: keep the trustlet resident in TA_PRESS mode and feed its Enter
# keystrokes on the proven rhythm -- prompt -> finger placed -> ~2.5 s ->
# capture (Enter) -> "lift finger" -> CYCLE -> lift (Enter) -> next press.
#
# PAM ORDER (2026-10-07): /etc/pam.d/common-auth runs pam_unix BEFORE this
# module, so a correct password unlocks instantly and this capture only ever
# runs when the password failed (empty field / wrong password / fingerprint
# attempt).  A user who wants the fingerprint just presses Enter with the
# password field empty -- pam_unix fails in milliseconds, then this module
# gets the sensor for up to FP_PAM_BUDGET seconds.
#
# RHYTHM (v2, 2026-10-14): the wrapper drives the rhythm itself and CUES the
# user with a beep, then keeps capturing until the match, the budget, or a few
# empty frames in a row.  Why:
#   * A capture only yields a real finger image when the finger is PLACED
#     during the poll (a finger already resting on the sensor is rejected as
#     TOO_FAST / status 1094 -- measured 2026-10-13: S1-S3, three attempts with
#     the thumb held down before the run, all 1094, finger_seen=False).
#   * A settled finger matches: operator-paced captures matched 1/6 (fp_ab4,
#     proven host, thumb) and 2/8 historically, while a fast "press 2 s / lift
#     1 s" rhythm produced 13/16 real images and 0/16 matches (T2a/T2b) --
#     i.e. the finger must be placed ~2 s BEFORE the capture and then held.
#   * One capture per PAM invocation (the old FP_PAM_SINGLE=1) therefore
#     failed ~7 times out of 8: the greeter cannot tell the user when to press.
# So: beep CUE_AHEAD seconds before feeding the newline that starts a capture;
# the user presses on the beep, the capture sees a settled finger.  FP_PAM_SINGLE=1
# now means "one PAM invocation, several cued tries"; set FP_PAM_SINGLE=0 for
# the legacy untimed multi-press cycle.
#
# Env knobs: FP_PAM_PRESSES, FP_PAM_BUDGET, FP_PAM_SETTLE, FP_PAM_CYCLE,
#            FP_PAM_FIRST_SETTLE, FP_PAM_PROBE_SETTLE, FP_PAM_PROBE_CYCLE,
#            FP_PAM_ABSENT_PRESSES, FP_PAM_SINGLE, FP_PAM_VERBOSE,
#            FP_PAM_KEEP, FP_PAM_CUE, FP_PAM_CUE_AHEAD, FP_PAM_CUE_USER,
#            FP_PAM_CUE_RUNTIME, FP_PAM_CUE_SOUND, FP_PAM_IDLE
import fcntl
import os
import subprocess
import sys
import time

GOODIX = "/opt/goodixta"
WHITELIST = "/etc/goodix-fp-pam.users"
# Which host binary to drive (diagnostics: point it at /root/ta_host.v101 etc).
HOST_BIN = os.environ.get("FP_PAM_HOST", "./bin/ta_host")
# Runtime files live in /run: it is root-only, so the PAM step (which runs as
# root) can always rewrite them.  /tmp was the original location and it is a
# trap -- it is world-writable + sticky, so a file that a k50-owned process
# created there can no longer be opened by the root helper (kernel
# fs.protected_regular => EACCES) and k50 could even pre-plant a symlink.
# Callers may override these for per-user diagnostics.
# Runtime files: /run holds state (volatile is fine, it is re-stamped every
# attempt).  The LOG/TAIL used to live in /run too -- that was a mistake: this
# device is rebooted by other sessions several times a day and tmpfs wipes the
# only evidence of what the lock screen actually did (2026-10-15 23:28: the
# user's failed unlock was unrecoverable for exactly that reason).  They now
# live in /var/log so every attempt can be read back after a reboot.
LOG = os.environ.get("FP_PAM_LOG", "/var/log/goodix-fp-pam.log")
TAIL = os.environ.get("FP_PAM_TAIL", "/var/log/goodix-fp-pam.tail")
STATE = os.environ.get("FP_PAM_STATE", "/run/goodix-fp.state")
LOCK = os.environ.get("FP_PAM_LOCK", "/run/goodix-fp-pam.lock")

PRESSES = int(os.environ.get("FP_PAM_PRESSES", "8"))
BUDGET = float(os.environ.get("FP_PAM_BUDGET", "50"))
# Prompt -> Enter when a finger has already been seen (comfortable rhythm).
SETTLE = float(os.environ.get("FP_PAM_SETTLE", "3.0"))
# "lift finger" -> Enter.
CYCLE = float(os.environ.get("FP_PAM_CYCLE", "1.2"))
# Grace before the very first capture: the lock screen has just shown the
# hint and the user has to get the finger onto the sensor.  In single-shot
# mode the finger is normally already placed when he presses Enter.
FIRST_SETTLE = float(os.environ.get("FP_PAM_FIRST_SETTLE", "3.5"))
# One capture per PAM invocation (see the header comment).
SINGLE = os.environ.get("FP_PAM_SINGLE", "1") == "1"
# After the frame status line, drain this long so that a "MATCH" line printed
# right behind it is still seen before we stop reading.
DRAIN = float(os.environ.get("FP_PAM_DRAIN", "0.8"))
# While no finger has been seen yet, answer prompts quickly so that an
# unlock attempt without a fingerprint falls through fast.
PROBE_SETTLE = float(os.environ.get("FP_PAM_PROBE_SETTLE", "0.3"))
# Shorter lift->next-press cycle while still probing (nothing on the sensor
# to settle, so there is no reason to wait a full CYCLE).
PROBE_CYCLE = float(os.environ.get("FP_PAM_PROBE_CYCLE", "1.0"))
# That many consecutive empty frames (status 1094) => the user is not using
# the fingerprint: give up and let pam_unix ask for the password.
ABSENT_N = int(os.environ.get("FP_PAM_ABSENT_PRESSES", "6"))
KEEP = os.environ.get("FP_PAM_KEEP") == "1"
VERBOSE = os.environ.get("FP_PAM_VERBOSE") == "1"
# v2 audible rhythm (see the header comment).
CUE = os.environ.get("FP_PAM_CUE", "1") == "1"
# How long after the "ding" the poll starts.  Measured 2026-10-15 23:46 (the
# first lock-screen run that actually reached the sensor): 6 of 8 captures came
# back 1094 == GF_ERROR_TOO_FAST, i.e. the finger had already settled long
# before the poll began (the cue fired 1.8 s + the user pressed ~2 s before it).
# The TA wants a *fresh* down-transition during the poll, so keep the ding close
# to the Enter: "press ON the ding" then becomes the usable instruction.
CUE_AHEAD = float(os.environ.get("FP_PAM_CUE_AHEAD", "1.2"))
CUE_USER = os.environ.get("FP_PAM_CUE_USER", "k50")
CUE_RUNTIME = os.environ.get("FP_PAM_CUE_RUNTIME", "/run/user/1000")
CUE_SOUND = os.environ.get("FP_PAM_CUE_SOUND",
                           "/usr/share/sounds/freedesktop/stereo/message.oga")
# Even while still probing (nothing on the sensor yet) the user needs a cue,
# otherwise the first probes are silent and he has no idea when to press.
CUE_MIN_WAIT = float(os.environ.get("FP_PAM_CUE_MIN_WAIT", "3.2"))
# Reset the sensor's power rail before each capture session (see power_cycle).
POWERCYCLE = os.environ.get("FP_PAM_POWERCYCLE", "1") == "1"
POWER_SYSFS = os.environ.get("FP_PAM_POWER_SYSFS",
                             "/sys/bus/spi/devices/spi0.0/powered")
# Give up after this long without any frame (the user stopped trying) so the
# greeter does not sit on a dead capture for the whole budget.
IDLE = float(os.environ.get("FP_PAM_IDLE", "12"))

# Capture statuses that mean "a real finger image was taken".
EMPTY_STATUS = "1094"

# The lock screen does NOT run this module as root.  Measured 2026-10-15 23:45:
# kscreenlocker_greet is `1000 k50 /lib/aarch64-linux-gnu/libexec/kscreenlocker_greet`,
# mode 0755 -- not setuid -- so PAM (and therefore pam_exec) runs inside a k50
# process.  That single fact explains the first real lock-screen attempt:
# 23:40:12 "pam_exec(kde:auth): /usr/local/bin/goodix-fp-pam failed: exit code 1"
# with *nothing* in /var/log/goodix-fp-pam.log (root:root 0644 -- appending as
# k50 is EACCES and the logging is deliberately best-effort).
# Everything the capture needs is reachable unprivileged: /dev/goodix_fp is
# 0666, /var/lib/goodixta is k50-owned, and ta_host works as k50 (verified:
# `init` + raw SPI read both succeed).  Only the root-only paths and the sysfs
# power rail need the special cases below.
EUID = os.geteuid()
NON_ROOT = EUID != 0
USER_HOME = os.path.expanduser("~") if NON_ROOT else "/root"


def _writable(path):
    """True when this euid may append to `path` (creates it if missing)."""
    try:
        with open(path, "a"):
            return True
    except OSError:
        return False


def _chmod_shared(path):
    """Make a log file world-appendable so root and k50 runs share one file."""
    try:
        os.chmod(path, 0o666)
    except OSError:
        pass


if not NON_ROOT:
    # Keep the shared logs appendable for the unprivileged greeter runs.
    _chmod_shared(LOG)
    _chmod_shared(TAIL)
else:
    # Fall back to the user's own writable locations when the canonical path is
    # not ours to write; never lose the evidence again.
    if not os.environ.get("FP_PAM_LOG") and not _writable(LOG):
        LOG = "/tmp/goodix-fp-pam.log"
    if not os.environ.get("FP_PAM_TAIL") and not _writable(TAIL):
        TAIL = "/tmp/goodix-fp-pam.tail"
    if not os.environ.get("FP_PAM_STATE") and not _writable(STATE):
        STATE = os.path.join(USER_HOME or "/tmp", ".goodix-fp.state")
    if not os.environ.get("FP_PAM_LOCK") and not _writable(LOCK):
        LOCK = os.path.join(USER_HOME or "/tmp", ".goodix-fp-pam.lock")


class _Sink:
    """No-op sink returned whenever a best-effort file cannot be opened."""

    def write(self, data):
        return len(data)

    def flush(self):
        pass

    def close(self):
        pass


def open_sink(path, mode="ab", perm=0o644):
    """Best-effort open that never raises and never follows a symlink.

    Diagnostics (log, frame tail, state stamp) and the advisory lock must not
    be able to change the PAM verdict: on any failure we hand back a no-op
    sink instead of crashing the unlock path.  2026-10-07 forensics: the old
    /tmp paths could not even be created by the root-run helper once a k50
    process owned them.
    """
    flags = os.O_WRONLY | os.O_CREAT | os.O_NOFOLLOW
    flags |= os.O_APPEND if "a" in mode else os.O_TRUNC
    try:
        fd = os.open(path, flags, perm)
    except OSError:
        return _Sink()
    try:
        return os.fdopen(fd, mode)
    except (OSError, ValueError):
        try:
            os.close(fd)
        except OSError:
            pass
        return _Sink()


def write_file(path, text):
    """Best-effort whole-file write (state stamp); never raises."""
    fh = open_sink(path, "wb")
    try:
        fh.write(text.encode())
    except OSError:
        pass
    finally:
        fh.close()


def log(msg):
    line = "%s [pam] %s\n" % (time.strftime("%H:%M:%S"), msg)
    fh = open_sink(LOG, "a")
    try:
        fh.write(line)
    except OSError:
        pass
    finally:
        fh.close()
    if VERBOSE:
        sys.stderr.write(line)
        sys.stderr.flush()


RUNUSER = os.environ.get("FP_PAM_RUNUSER", "/usr/sbin/runuser")
PLAYER = os.environ.get("FP_PAM_PLAYER", "/usr/bin/paplay")
CUE_WAIT = float(os.environ.get("FP_PAM_CUE_WAIT", "2.5"))
# paplay volume is 0..65536; the lock screen usually has the volume knob far
# below max, so push the cue itself to full scale.
CUE_VOLUME = int(os.environ.get("FP_PAM_CUE_VOLUME", "65536"))


def _run_cue(cmd, env):
    """Run one cue command; return (rc, stderr-tail).  Never raises."""
    try:
        proc = subprocess.Popen(cmd, stdin=subprocess.DEVNULL,
                                stdout=subprocess.DEVNULL,
                                stderr=subprocess.PIPE, env=env)
    except OSError as exc:
        return -1, str(exc)
    try:
        _, err = proc.communicate(timeout=CUE_WAIT)
    except subprocess.TimeoutExpired:
        proc.kill()
        _, err = proc.communicate()
        return -9, "timeout"
    return proc.returncode, (err or b"").decode("utf-8", "replace").strip()[:200]


def cue():
    """Best-effort "press now" beep, played in the user's own session.

    Absolute paths are mandatory.  pam_exec runs with the greeter's minimal
    PATH (measured: PATH *unset*, XDG_RUNTIME_DIR *unset*), where neither
    `runuser` (/usr/sbin) nor `paplay` (/usr/bin) is resolvable -- the first
    production run (2026-10-15 22:40) logged
    "cue failed: [Errno 2] No such file or directory: 'runuser'" on every
    attempt, so the user heard nothing and the cue-driven rhythm was dead.

    Two shots with an explicit fallback chain, because a silent cue is worse
    than useless (the user cannot know when to press):
      1. as the session user through runuser, XDG_RUNTIME_DIR + session bus;
      2. as root straight at that session's PulseAudio socket (PULSE_SERVER).
    paplay's own stderr is logged: "rc=1 with an empty stderr" says only
    "could not reach a sound server", and the reason matters.
    """
    if not CUE or not os.path.isdir(CUE_RUNTIME):
        log("cue skipped (CUE=%s runtime=%s exists=%s)"
            % (CUE, CUE_RUNTIME, os.path.isdir(CUE_RUNTIME)))
        return
    env = dict(os.environ)
    env["XDG_RUNTIME_DIR"] = CUE_RUNTIME
    env.setdefault("DBUS_SESSION_BUS_ADDRESS", "unix:path=%s/bus" % CUE_RUNTIME)
    root_env = dict(env)
    root_env["PULSE_SERVER"] = "unix:%s/pulse/native" % CUE_RUNTIME
    play = [PLAYER, "--volume=%d" % CUE_VOLUME, CUE_SOUND]

    # Two "ding"s in a row: one soft blip is easy to miss with the screen off.
    for shot in (1, 2):
        if NON_ROOT:
            # The greeter already runs as k50, so play straight away: runuser
            # would need root, and there is no user to switch to.
            rc, err = _run_cue(play, env)
            log("cue(%d) direct rc=%d %s" % (shot, rc, err))
            continue
        # The "--" is load-bearing: without it runuser parses paplay's own
        # --volume as ITS option and dies with
        # "runuser: unrecognized option '--volume=65536'" (measured
        # 2026-10-15 23:32, which is exactly why the cue stayed silent).
        rc, err = _run_cue([RUNUSER, "-u", CUE_USER, "--"] + play, env)
        if rc == 0:
            log("cue(%d) runuser rc=0" % shot)
            continue
        rc2, err2 = _run_cue(play, root_env)
        log("cue(%d) runuser rc=%d %s -> root/PULSE_SERVER rc=%d %s"
            % (shot, rc, err, rc2, err2))


def whitelisted(user):
    if not user:
        return False
    try:
        with open(WHITELIST) as fh:
            for raw in fh:
                if raw.strip() == user:
                    return True
    except OSError:
        return False
    return False


def power_cycle():
    """Regulator off -> 200 ms -> on, the vendor's own sensor reset recipe.

    Why this is needed before every capture session (2026-10-14): after a few
    minutes of hammering, the Milan sensor's DAC calibration goes invalid and
    the trustlet answers GF_ERROR_NEED_RESET (1107) /
    "dac value is error!" on gf_milan_check_sensor_dac_validity -- from then on
    EVERY capture is an empty 1094 "TOO_FAST" no matter how the user presses
    (measured: 65 x errno=1107 in one 10-press run, 0 real frames).  The
    driver exposes the cure through sysfs: write 0 then 1 to `powered`.
    """
    if not POWERCYCLE:
        return
    try:
        with open(POWER_SYSFS, "w") as fh:
            fh.write("0")
        time.sleep(0.25)
        with open(POWER_SYSFS, "w") as fh:
            fh.write("1")
        time.sleep(0.30)
        log("sensor power-cycled%s" % (" (as uid %d)" % EUID if NON_ROOT else ""))
    except OSError as exc:
        # As the greeter (k50) the sysfs attribute is root-only; the udev rule
        # 99-goodix-fp-power.rules chmods it 0666 so this normally succeeds even
        # unprivileged.  Failing it is not fatal: one unlock attempt is far too
        # short to hit the DAC-invalid state the power cycle cures.
        log("power cycle failed%s: %s"
            % (" (non-root)" if NON_ROOT else "", exc))


def run(user):
    cmd = [HOST_BIN, "ta/goodixfp.ta", "auth", str(PRESSES)]
    env = dict(os.environ)
    env.update({
        "TA_PRESS": "1",
        # v110: TA_MIN_TPL is an ENROLL knob (enrolling_min_templates) --
        # it does nothing for auth except make the loader print a
        # misleading "enrolling_min_templates: 26 -> 10" line and, worse,
        # leave the *verify-time* algo config patched.  Drop it.
        "TA_LOG_LEVEL": os.environ.get("FP_PAM_TA_LOG_LEVEL", "3"),
    })
    # v110: pass the three knobs that actually change the auth outcome
    # through to the host, so an operator (or another session) can steer
    # a live run without editing this file:
    #   FP_PAM_NOFING   -> TA_NOFING_MODE   (irq | pre | both)
    #   FP_PAM_POLL_MS  -> TA_POLL_MS       (poll interval, >=100)
    #   FP_PAM_GID      -> TA_GID           (force a group id)
    #   FP_PAM_HOSTENV  -> verbatim extra "K=V K=V" pairs
    for dst, src in (("TA_NOFING_MODE", "FP_PAM_NOFING"),
                     ("TA_POLL_MS", "FP_PAM_POLL_MS"),
                     ("TA_GID", "FP_PAM_GID"),
                     ("TA_MATCH_THR", "FP_PAM_MATCH_THR"),
                     ("TA_DEBUG_SCORE", "FP_PAM_DEBUG_SCORE")):
        v = os.environ.get(src)
        if v:
            env[dst] = v
    extra = os.environ.get("FP_PAM_HOSTENV")
    if extra:
        for kv in extra.split():
            k, _, v = kv.partition("=")
            if k:
                env[k] = v
    env.pop("FP_VERIFY", None)

    t0 = time.time()
    log("start user=%s presses=%d budget=%ss single=%s (put the finger on the "
        "sensor; rhythm: press ~2s, lift, repeat)"
        % (user, PRESSES, BUDGET, SINGLE))
    # Once per attempt: enough to reconstruct why a cue was silent or a
    # capture never happened, without dumping the whole greeter environment.
    log("env uid=%s PATH=%s XDG_RUNTIME_DIR=%s bus=%s"
        % (os.getuid(), os.environ.get("PATH"),
           os.environ.get("XDG_RUNTIME_DIR"),
           os.environ.get("DBUS_SESSION_BUS_ADDRESS")))
    tail = open_sink(TAIL, "wb")
    if not KEEP:
        write_file(STATE, "0 0\n")            # invalidate stale stamps
    power_cycle()

    proc = subprocess.Popen(cmd, cwd=GOODIX, env=env, stdin=subprocess.PIPE,
                            stdout=subprocess.PIPE,
                            stderr=subprocess.STDOUT, bufsize=0)
    os.set_blocking(proc.stdout.fileno(), False)

    matched = 0
    presses = 0
    absent = 0
    seen_finger = False
    shot_at = 0.0
    last_frame_at = time.time()
    buf = b""
    try:
        while True:
            if time.time() - t0 > BUDGET:
                log("budget %.0fs reached (matched=%d)" % (BUDGET, matched))
                break
            chunk = proc.stdout.read(4096)
            if not chunk:
                if proc.poll() is not None and not buf:
                    break
                time.sleep(0.03)
                # fall through: the stop conditions at the end of the loop
                # must still be evaluated while the capture is quiet
                chunk = b""
            buf += chunk
            tail.write(chunk)
            tail.flush()
            while b"\n" in buf:
                line, buf = buf.split(b"\n", 1)
                text = line.decode("utf-8", "replace")
                if VERBOSE and ("press " in text or "then press Enter" in text
                                or "frame=" in text or "MATCH" in text
                                or "IRQ status" in text
                                or "arm result" in text
                                or "[dbg]" in text
                                or "store-derived" in text
                                or "gap force" in text):
                    sys.stderr.write("  | %s\n" % text.strip())
                    sys.stderr.flush()
                if "MATCH! finger recognised" in text:
                    matched += 1
                    log("MATCH (%d) at %.1fs" % (matched, time.time() - t0))
                elif "final status=" in text:
                    status = text.rsplit("final status=", 1)[1].split()[0]
                    if shot_at == 0.0:
                        shot_at = time.time()
                    last_frame_at = time.time()
                    if status == EMPTY_STATUS:
                        absent += 1
                    else:
                        seen_finger = True
                        absent = 0
                        if VERBOSE:
                            log("finger image taken (status=%s)" % status)
                elif "lift the finger FULLY" in text:
                    presses += 1
                    # v2: keep cycling in BOTH modes.  One capture per PAM
                    # invocation was the old SINGLE contract, but a single
                    # untimed shot is rejected 7 times out of 8, so every PAM
                    # attempt now gets several cued tries while the user keeps
                    # pressing and lifting.
                    time.sleep(CYCLE if seen_finger else PROBE_CYCLE)
                    try:
                        proc.stdin.write(b"\n")
                        proc.stdin.flush()
                    except (OSError, ValueError):
                        pass
                elif "then press Enter" in text:
                    if presses == 0:
                        wait = FIRST_SETTLE
                    elif seen_finger:
                        wait = SETTLE
                    else:
                        wait = PROBE_SETTLE
                    # Beep CUE_AHEAD before the capture so the finger is
                    # placed (fresh transition) and then settles for the rest
                    # of `wait` before the poll starts.  The probe phase is
                    # stretched to CUE_MIN_WAIT so its beeps are usable too.
                    if CUE:
                        wait = max(wait, CUE_MIN_WAIT)
                    if wait > CUE_AHEAD + 0.2:
                        time.sleep(wait - CUE_AHEAD)
                        cue()
                        time.sleep(CUE_AHEAD)
                    else:
                        time.sleep(wait)
                    try:
                        proc.stdin.write(b"\n")
                        proc.stdin.flush()
                    except (OSError, ValueError):
                        pass
            if matched:
                break
            if (time.time() - last_frame_at) > IDLE:
                log("no capture for %.0fs -- giving up" % IDLE)
                break
            if not seen_finger and absent >= ABSENT_N:
                log("no finger after %d empty frames -- falling through to "
                    "the password" % absent)
                break
    except KeyboardInterrupt:
        pass
    finally:
        tail.close()
        # Ask the host to leave by closing its stdin (fgets -> EOF), then
        # escalate quickly: PAM is holding the user at the lock screen, so
        # every extra second here is a second he waits.
        try:
            proc.stdin.close()
        except (OSError, ValueError):
            pass
        try:
            proc.wait(timeout=0.6)
        except Exception:
            try:
                proc.terminate()
                proc.wait(timeout=0.4)
            except Exception:
                try:
                    proc.kill()
                    proc.wait(timeout=1)
                except Exception:
                    pass

    if matched:
        write_file(STATE, "%d %d\n" % (int(time.time()), matched))
        log("RESULT match user=%s matched=%d presses=%d elapsed=%.1fs"
            % (user, matched, presses, time.time() - t0))
        return 0
    log("RESULT no-match user=%s presses=%d finger_seen=%s elapsed=%.1fs"
        % (user, presses, seen_finger, time.time() - t0))
    return 1


def main():
    user = os.environ.get("PAM_USER", "")
    if not whitelisted(user):
        log("skip: user %r not in %s" % (user, WHITELIST))
        return 1

    # One capture at a time: a second PAM attempt while the first is still
    # waiting for a finger would just fight over the sensor.
    lf = open_sink(LOCK, "ab")
    if isinstance(lf, _Sink):
        # Cannot even open the lock: a lock is advisory here, so run anyway
        # rather than failing a legitimate unlock attempt.
        log("warning: cannot use lock %s -- continuing unlocked" % LOCK)
    else:
        try:
            fcntl.flock(lf, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except OSError:
            log("skip: another capture is already in flight")
            lf.close()
            return 1

    try:
        return run(user)
    finally:
        try:
            lf.close()
        except OSError:
            pass


if __name__ == "__main__":
    sys.exit(main())
