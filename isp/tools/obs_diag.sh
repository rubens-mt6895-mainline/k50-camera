#!/bin/bash
# OBS on K50: why does EGL context creation fail? (run as root on the device)
K() { runuser -u k50 -- env XDG_RUNTIME_DIR=/run/user/1000 DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/1000/bus "$@"; }

echo "== obs launch log (full) =="
cat /tmp/obs-launch.log 2>/dev/null
echo
echo "== pipewire unit files visible to k50 user manager =="
K systemctl --user list-unit-files --no-pager 2>&1 | grep -i pipewire
echo
echo "== groups / dri nodes =="
id k50
ls -l /dev/dri/
runuser -u k50 -- sh -c 'test -r /dev/dri/renderD128 && echo render-ok || echo render-DENIED'
runuser -u k50 -- sh -c 'test -r /dev/dri/card1 && echo card1-ok || echo card1-DENIED'
runuser -u k50 -- sh -c 'test -r /dev/dri/card0 && echo card0-ok || echo card0-DENIED'
echo
echo "== kwin gpu/opengl logs =="
K journalctl --user -b --no-pager 2>/dev/null | grep -iE "panthor|opengl|egl|gbm|gpu" | head -12
echo
echo "== obs ldd (gl/egl/gbm) =="
ldd /usr/bin/obs | grep -iE "libEGL|libGL|libgbm"
echo
echo "== mesa packages =="
dpkg -l | grep -E '^ii  (libgl1-mesa-dri|libegl-mesa0|libgbm1|libglx-mesa0|libglapi-mesa)' | awk '{print $2, $3}'
echo
echo "== kwin env (gbm/mesa/egl) =="
KPID=$(pgrep -x kwin_wayland | head -1)
echo "kwin pid=$KPID"
tr '\0' '\n' < /proc/$KPID/environ 2>/dev/null | grep -iE "GBM|EGL|MESA|LIBGL|KWIN|QT_" | head
echo
echo "== current obs profile / config keys written by obs =="
grep -E "BaseCX|BaseCY|OutputCX|OutputCY|RecFormat2|RecEncoder|FPSCommon" /home/k50/.config/obs-studio/basic/profiles/Untitled/basic.ini 2>/dev/null
echo DONE
