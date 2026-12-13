#!/bin/bash
# Diagnose OBS PipeWire screen capture on K50: session health, KWin screencast outputs, portal, OBS log
XAR=$(ls /run/user/1000/xauth_* 2>/dev/null | head -1)
U() { runuser -u k50 -- env XDG_RUNTIME_DIR=/run/user/1000 DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/1000/bus WAYLAND_DISPLAY=wayland-0 DISPLAY=:1 XAUTHORITY=$XAR "$@"; }

echo "===== A. session health ====="
loginctl list-sessions --no-legend 2>/dev/null
for p in kwin_wayland plasmashell obs pipewire xdg-desktop-portal xdg-desktop-portal-kde; do
  printf '%-26s %s\n' "$p" "$(pgrep -x "$p" | tr '\n' ' ')"
done
echo "-- failed user units --"
U systemctl --user --failed --no-pager 2>/dev/null | head -12
echo "-- dpms --"; cat /sys/class/drm/card0-DSI-1/dpms 2>/dev/null

echo
echo "===== B. KWin ScreenCast outputs / streams ====="
U python3 - <<'PY' 2>&1 | head -40
import dbus
try:
    b = dbus.SessionBus()
    o = b.get_object('org.kde.KWin', '/org/kde/KWin/ScreenCast')
    p = dbus.Interface(o, 'org.freedesktop.DBus.Properties')
    for prop in ('Screens', 'Streams', 'Properties'):
        try:
            print(prop, '=', p.Get('org.kde.KWin.ScreenCast', prop))
        except Exception as e:
            print(prop, 'ERR', e)
except Exception as e:
    print('kwin screencast ERR', e)
PY

echo
echo "===== C. portal + pipewire versions ====="
U python3 - <<'PY' 2>&1 | head -20
import dbus
b = dbus.SessionBus()
o = b.get_object('org.freedesktop.portal.Desktop', '/org/freedesktop/portal/desktop')
p = dbus.Interface(o, 'org.freedesktop.DBus.Properties')
for iface in ('org.freedesktop.portal.ScreenCast', 'org.freedesktop.portal.Screenshot'):
    for prop in ('version',):
        try: print(iface, prop, p.Get(iface, prop))
        except Exception as e: print(iface, 'ERR', e)
PY
dpkg -l 2>/dev/null | awk '$2 ~ /^(pipewire|libpipewire|xdg-desktop-portal|kwin-wayland|plasma-workspace)/ {print $2, $3}' | head -20

echo
echo "===== D. kscreen outputs ====="
U kscreen-doctor -o 2>&1 | head -30
ls /home/k50/.local/share/kscreen/ 2>/dev/null

echo
echo "===== E. last OBS log: pipewire/screencast lines ====="
LOG=$(ls -t /home/k50/.config/obs-studio/logs/*.txt 2>/dev/null | head -1); echo "$LOG"
grep -aiE "pipewire|portal|screencast|screen capture|capture|dmabuf|error|fail" "$LOG" 2>/dev/null | tail -40

echo
echo "===== F. journal: kwin crash / portal / pipewire ====="
journalctl -b --no-pager 2>/dev/null | grep -aiE "kwin.*(crash|segfault|assert|backtrace|Fatal)|LogindSession|xdg-desktop-portal|pipewire|screencast|ScreenCast" | tail -45
echo DONE
