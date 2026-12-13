#!/bin/bash
# OBS on K50: probe which GL/EGL backend can initialize (run as root on the device)
export DEBIAN_FRONTEND=noninteractive
XAR=$(ls /run/user/1000/xauth_* 2>/dev/null | head -1)
RUN() { runuser -u k50 -- env XDG_RUNTIME_DIR=/run/user/1000 DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/1000/bus "$@"; }

echo "===== install mesa-utils for eglinfo/es2_info ====="
apt-get install -y --no-install-recommends mesa-utils mesa-utils-extra >/tmp/apt_mesa.log 2>&1
echo "apt exit=$?"
tail -3 /tmp/apt_mesa.log

echo
echo "===== es2_info (k50, wayland) ====="
RUN env WAYLAND_DISPLAY=wayland-0 es2_info 2>&1 | grep -iE "EGL_VERSION|EGL_VENDOR|EGL_CLIENT_APIS|GL_VERSION|GL_RENDERER|GL_VENDOR|surfaceless|config" | head -14

echo
echo "===== eglinfo (k50, wayland) ====="
RUN env WAYLAND_DISPLAY=wayland-0 eglinfo 2>&1 | grep -iE "^(EGL|OpenGL|Device|Wayland|Platform)|client apis|vendor string|version string|renderer string|surface type|renderable|config caveat|native" | head -50

echo
echo "===== OBS backend matrix ====="
run_obs() {
  local label="$1"; shift
  local log="/tmp/obs_${label}.log"
  pkill -x obs 2>/dev/null; sleep 1
  setsid runuser -u k50 -- env XDG_RUNTIME_DIR=/run/user/1000 DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/1000/bus "$@" /usr/bin/obs </dev/null >"$log" 2>&1 &
  sleep 12
  echo "---- $label ----"
  grep -aE "EGL|OpenGL|error:|Failed|Initialized|MESA|libEGL|DRI" "$log" | head -14
  pkill -x obs 2>/dev/null; sleep 1
}

run_obs wayland WAYLAND_DISPLAY=wayland-0 XDG_SESSION_TYPE=wayland LIBGL_DEBUG=verbose
run_obs wayland_sw WAYLAND_DISPLAY=wayland-0 XDG_SESSION_TYPE=wayland LIBGL_ALWAYS_SOFTWARE=1 LIBGL_DEBUG=verbose
run_obs wayland_qt WAYLAND_DISPLAY=wayland-0 XDG_SESSION_TYPE=wayland QT_QPA_PLATFORM=wayland LIBGL_DEBUG=verbose
run_obs x11 DISPLAY=:1 XAUTHORITY=$XAR XDG_SESSION_TYPE=x11 LIBGL_DEBUG=verbose

echo
echo "===== newest obs own log tail ====="
ls -t /home/k50/.config/obs-studio/logs/*.txt 2>/dev/null | head -1
tail -25 "$(ls -t /home/k50/.config/obs-studio/logs/*.txt 2>/dev/null | head -1)" 2>/dev/null
echo DONE
