#!/bin/bash
# K50 OBS: make the GL 3.3 override permanent for OBS, start PipeWire for the screencast portal, launch OBS
echo "===== 1. desktop entry override ====="
mkdir -p /usr/local/share/applications
if [ -f /usr/share/applications/com.obsproject.Studio.desktop ]; then
  cp /usr/share/applications/com.obsproject.Studio.desktop /usr/local/share/applications/com.obsproject.Studio.desktop
  grep -n '^Exec' /usr/local/share/applications/com.obsproject.Studio.desktop
  sed -i 's|^Exec=\(obs.*\)$|Exec=env MESA_GL_VERSION_OVERRIDE=3.3 MESA_GLSL_VERSION_OVERRIDE=330 \1|' \
    /usr/local/share/applications/com.obsproject.Studio.desktop
  grep -n '^Exec' /usr/local/share/applications/com.obsproject.Studio.desktop
else
  echo "WARN: packaged desktop file not found"
fi

cat > /usr/local/bin/obs-gl <<'EOF'
#!/bin/sh
# OBS on Mali-G610 (panthor): driver reports desktop GL 3.1, OBS 29 requires 3.3.
# The Mesa version override is what lets eglCreateContext succeed on the real GPU.
export MESA_GL_VERSION_OVERRIDE=3.3
export MESA_GLSL_VERSION_OVERRIDE=330
exec /usr/bin/obs "$@"
EOF
chmod 755 /usr/local/bin/obs-gl
echo "obs-gl: $(ls -l /usr/local/bin/obs-gl)"

echo
echo "===== 2. pipewire for k50 (screencast backend only) ====="
runuser -u k50 -- env XDG_RUNTIME_DIR=/run/user/1000 DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/1000/bus \
  systemctl --user start pipewire.socket pipewire.service 2>&1 | head -3
sleep 4
runuser -u k50 -- env XDG_RUNTIME_DIR=/run/user/1000 DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/1000/bus \
  systemctl --user is-active pipewire.socket pipewire.service
ls -l /run/user/1000/pipewire-0 2>&1
pgrep -a pipewire | head -4

echo
echo "===== 3. launch OBS with the override (left running) ====="
pkill -x obs 2>/dev/null; sleep 1
setsid runuser -u k50 -- env XDG_RUNTIME_DIR=/run/user/1000 DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/1000/bus \
  WAYLAND_DISPLAY=wayland-0 XDG_SESSION_TYPE=wayland \
  MESA_GL_VERSION_OVERRIDE=3.3 MESA_GLSL_VERSION_OVERRIDE=330 \
  /usr/bin/obs </dev/null >/tmp/obs_run.log 2>&1 &
sleep 20
echo "obs pid: $(pgrep -x obs | tr '\n' ' ')"
echo "--- stdout tail ---"
tail -14 /tmp/obs_run.log
echo "--- obs own log tail ---"
LOG=$(ls -t /home/k50/.config/obs-studio/logs/*.txt 2>/dev/null | head -1); echo "$LOG"
tail -32 "$LOG" 2>/dev/null
echo DONE
