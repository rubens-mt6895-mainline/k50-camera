#!/bin/bash
# fp_touch_launch.sh -- open the guided two-phase finger test in a konsole window
# on the running Plasma/Wayland session (seat0, user k50).
#
# v2 (2026-10-09): do NOT pkill every konsole -- the user may have his own
# windows open.  We only ever add one window; the test script itself cleans up
# the ta_host processes it starts.
set -u

SCRIPT=${1:-/home/k50/fp_touch_test.sh}
TITLE=${2:-"K50 指纹测试"}

XA=$(ls /run/user/1000/xauth_* 2>/dev/null | head -1)
[ -n "$XA" ] || { echo "no xauth file for k50 -- is the session up?"; exit 1; }
[ -f "$SCRIPT" ] || { echo "missing $SCRIPT"; exit 1; }

setsid runuser -u k50 -- env PYTHONUNBUFFERED=1 \
	LANG=C.UTF-8 LC_ALL=C.UTF-8 \
	XDG_RUNTIME_DIR=/run/user/1000 WAYLAND_DISPLAY=wayland-0 DISPLAY=:1 \
	XAUTHORITY="$XA" DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/1000/bus \
	konsole --workdir /home/k50 -p tabtitle="$TITLE" \
	-e bash "$SCRIPT" >/dev/null 2>&1 &

sleep 2
if pgrep -x konsole >/dev/null 2>&1; then
	echo "launched: $SCRIPT (konsole pids: $(pgrep -x konsole | tr '\n' ' '))"
else
	echo "FAILED: no konsole process after launch"
	exit 1
fi
