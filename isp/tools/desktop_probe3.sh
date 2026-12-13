#!/bin/bash
E="XDG_RUNTIME_DIR=/run/user/1000 DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/1000/bus WAYLAND_DISPLAY=wayland-0 DISPLAY=:1"
XA=$(ls /run/user/1000/xauth_* | head -1)
U() { runuser -u k50 -- env $E XAUTHORITY=$XA "$@"; }

echo "===== A. KWin logical screens ====="
cat > /tmp/kscr.js <<'EOF'
var out = [];
out.push("numScreens=" + workspace.numScreens);
for (var i = 0; i < workspace.numScreens; i++) {
  var g = workspace.clientArea(2, i, -1);
  out.push("screen" + i + " workArea=" + g.x + "," + g.y + " " + g.width + "x" + g.height);
}
print(out.join("\n"));
EOF
U qdbus org.kde.KWin /Scripting org.kde.kwin.Scripting.loadScript /tmp/kscr.js >/dev/null 2>&1
U qdbus org.kde.KWin /Scripting org.kde.kwin.Scripting.start 2>&1
sleep 2
U journalctl --user -b --no-pager 2>&1 | grep -a "numScreens=\|workArea=" | tail -6

echo
echo "===== B. appletsrc: containments + lastScreen ====="
grep -a -n "^\[Containments\]\[[0-9]*\]$\|^lastScreen=\|^plugin=\|^wallpaper=\|^formfactor=\|^location=\|^desktoptitle=" /home/k50/.config/plasma-org.kde.plasma.desktop-appletsrc | head -50

echo
echo "===== C. plasma shell: panels ====="
U qdbus org.kde.plasmashell /PlasmaShell org.kde.PlasmaShell.evaluateScript 'var s=[]; s.push("panels="+panels().length); for (var i=0;i<panels().length;i++){ s.push("panel"+i+" screen="+panels()[i].screen+" hiding="+panels()[i].hiding+" location="+panels()[i].location); } s.push("desktops="+desktops().length); for (var j=0;j<desktops().length;j++){ s.push("desktop"+j+" screen="+desktops()[j].screen); } print(s.join(" | "))' 2>&1

echo
echo "===== D. is OBS running? konsole? ====="
pgrep -ax obs; pgrep -ax konsole; echo "(end)"

echo
echo "===== E. fresh screenshot to /root/shot_now.png ====="
rm -f /root/shot_now.png
timeout 60 ffmpeg -hide_banner -loglevel error -device /dev/dri/card0 -f kmsgrab -i - -frames:v 1 -vf 'hwdownload,format=rgb24' -update 1 -y /root/shot_now.png 2>&1 | tail -2
ls -l /root/shot_now.png
echo DONE
