#!/bin/bash
echo "===== 1. dmesg: GPU / DRM / panthor faults ====="
dmesg 2>/dev/null | grep -aiE "panthor|drm|gpu|fault|timeout|reset|hang|oom|killed process" | tail -40

echo
echo "===== 2. journal since 22:05 (kwin/plasma/portal/pipewire/obs) ====="
journalctl -b --since "22:05" --no-pager 2>/dev/null | grep -aiE "kwin|plasmashell|xdg-desktop|portal|pipewire|obs|screencast|drm|panthor|seat" | tail -80

echo
echo "===== 3. coredumps ====="
coredumpctl list --no-pager 2>/dev/null | tail -12

echo
echo "===== 4. KWin dbus tree ====="
XAR=$(ls /run/user/1000/xauth_* 2>/dev/null | head -1)
U() { runuser -u k50 -- env XDG_RUNTIME_DIR=/run/user/1000 DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/1000/bus WAYLAND_DISPLAY=wayland-0 DISPLAY=:1 XAUTHORITY=$XAR "$@"; }
U qdbus 2>&1 | grep -aiE "kwin|portal" | head -10
U qdbus org.kde.KWin 2>&1 | head -25
U qdbus org.kde.KWin /ScreenCast 2>&1 | head -12

echo
echo "===== 5. kwin_wayland cmdline + version ====="
tr '\0' ' ' < /proc/640/cmdline 2>/dev/null | head -c 400; echo
U kwin_wayland --version 2>&1 | head -3
echo "--- env of kwin ---"
tr '\0' '\n' < /proc/640/environ 2>/dev/null | grep -aiE "QT_LOGGING|KWIN|MESA|LIBGL" | head -10

echo
echo "===== 6. obs process/env now ====="
ps -o pid,etime,cmd -p 2023 2>/dev/null
tr '\0' '\n' < /proc/2023/environ 2>/dev/null | grep -aiE "MESA|LIBGL|QT_QPA|XDG_SESSION" | head -10
echo DONE
