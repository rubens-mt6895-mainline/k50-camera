#!/bin/bash
# Third OBS probe: try zink (Vulkan-backed GL) and GL version override, plus presence checks
XAR=$(ls /run/user/1000/xauth_* 2>/dev/null | head -1)
RUN() { runuser -u k50 -- env XDG_RUNTIME_DIR=/run/user/1000 DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/1000/bus "$@"; }

echo "===== presence: zink / vulkan ====="
ls -l /usr/lib/aarch64-linux-gnu/dri/ 2>/dev/null | grep -E "zink|panthor|panfrost|swrast|kms" 
ls -l /usr/share/vulkan/icd.d/ 2>/dev/null
dpkg -l | grep -E "mesa-vulkan|libvulkan|mesa-va" | awk '{print $2, $3}'

echo
echo "===== eglinfo with zink ====="
RUN env WAYLAND_DISPLAY=wayland-0 MESA_LOADER_DRIVER_OVERRIDE=zink eglinfo 2>&1 | grep -aE "driver name|eglInitialize|OpenGL|renderer|version string" | head -20

echo
echo "===== eglinfo with zink + GL override ====="
RUN env WAYLAND_DISPLAY=wayland-0 MESA_LOADER_DRIVER_OVERRIDE=zink MESA_GL_VERSION_OVERRIDE=4.5 MESA_GLSL_VERSION_OVERRIDE=450 eglinfo 2>&1 | grep -aE "driver name|eglInitialize|OpenGL|renderer" | head -20

try_obs() {
  local label="$1"; shift
  local log="/tmp/obs3_${label}.log"
  pkill -x obs 2>/dev/null; sleep 1
  setsid runuser -u k50 -- env XDG_RUNTIME_DIR=/run/user/1000 DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/1000/bus \
    WAYLAND_DISPLAY=wayland-0 XDG_SESSION_TYPE=wayland "$@" /usr/bin/obs </dev/null >"$log" 2>&1 &
  sleep 13
  echo "---- $label ----"
  grep -aE "Initializing OpenGL|Using EGL|Initialized EGL|Loading up OpenGL|OpenGL loaded|error:|Failed|adapter" "$log" | head -8
  pkill -x obs 2>/dev/null; sleep 1
}

echo
echo "===== OBS variant: zink ====="
try_obs zink MESA_LOADER_DRIVER_OVERRIDE=zink

echo
echo "===== OBS variant: panthor + GL 3.3 override ====="
try_obs gl33 MESA_GL_VERSION_OVERRIDE=3.3 MESA_GLSL_VERSION_OVERRIDE=330

echo
echo "===== OBS variant: zink + GL 4.5 override ====="
try_obs zink45 MESA_LOADER_DRIVER_OVERRIDE=zink MESA_GL_VERSION_OVERRIDE=4.5 MESA_GLSL_VERSION_OVERRIDE=450
echo DONE
