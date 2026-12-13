#!/bin/bash
# Launch the fingerprint tap test in a konsole window on the k50 desktop.
XA=$(ls /run/user/1000/xauth_* 2>/dev/null | head -1)
if [ -z "$XA" ]; then echo "ERROR: no xauthority file"; exit 1; fi
setsid runuser -u k50 -- env PYTHONUNBUFFERED=1 \
    XDG_RUNTIME_DIR=/run/user/1000 WAYLAND_DISPLAY=wayland-0 DISPLAY=:1 \
    XAUTHORITY="$XA" DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/1000/bus \
    konsole --workdir /home/k50 -p tabtitle="finger tap test (K50)" \
    -e bash /home/k50/fp_tap_test.sh >/dev/null 2>&1 &
sleep 4
if pgrep -x konsole >/dev/null; then echo "konsole launched OK"; else echo "konsole NOT launched"; fi
