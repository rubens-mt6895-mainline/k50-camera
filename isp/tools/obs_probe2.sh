#!/bin/bash
# Second OBS/EGL probe: Mesa EGL debug trace + eglinfo config table (run as root)
XAR=$(ls /run/user/1000/xauth_* 2>/dev/null | head -1)
RUN() { runuser -u k50 -- env XDG_RUNTIME_DIR=/run/user/1000 DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/1000/bus "$@"; }

echo "===== eglinfo: Wayland platform config table ====="
RUN env WAYLAND_DISPLAY=wayland-0 eglinfo 2>&1 | sed -n '/Wayland platform/,/Device platform/p' | head -60

echo
echo "===== EGL_LOG_LEVEL=debug + OBS (wayland) ====="
pkill -x obs 2>/dev/null; sleep 1
setsid runuser -u k50 -- env XDG_RUNTIME_DIR=/run/user/1000 DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/1000/bus \
  WAYLAND_DISPLAY=wayland-0 EGL_LOG_LEVEL=debug LIBGL_DEBUG=verbose MESA_DEBUG=1 \
  /usr/bin/obs </dev/null >/tmp/obs_egldbg.log 2>&1 &
sleep 12
pkill -x obs 2>/dev/null; sleep 1
grep -aiE "egl(ChooseConfig|CreateContext|BindAPI|Initialize|GetPlatformDisplay|MakeCurrent)|EGL_|renderable|OpenGL|l[oa]aded|error|failed" /tmp/obs_egldbg.log | head -70

echo
echo "===== kwin / mesa GL capability lines ====="
journalctl -b --no-pager 2>/dev/null | grep -aiE "OpenGL (renderer|version|vendor|core profile|ES profile)|Mali|panthor|EGL device" | tail -24

echo
echo "===== glxinfo/es2 presence ====="
which es2_info eglinfo glxinfo 2>/dev/null
echo DONE
