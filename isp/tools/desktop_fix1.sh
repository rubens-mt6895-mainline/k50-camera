#!/bin/bash
E="XDG_RUNTIME_DIR=/run/user/1000 DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/1000/bus WAYLAND_DISPLAY=wayland-0 DISPLAY=:1"
XA=$(ls /run/user/1000/xauth_* | head -1)
U() { runuser -u k50 -- env $E XAUTHORITY=$XA "$@"; }
PS() { U qdbus org.kde.plasmashell /PlasmaShell org.kde.PlasmaShell.evaluateScript "$1" 2>&1; }

echo "===== A. plasmashell service state ====="
U systemctl --user status plasma-plasmashell --no-pager 2>&1 | head -14
echo "-- journal (plasma-plasmashell, this boot, last 30) --"
U journalctl --user -u plasma-plasmashell -b --no-pager 2>&1 | tail -30

echo
echo "===== B. plasma shell: panels + desktops ====="
PS 'var s=[]; for (var i=0;i<panels().length;i++){var p=panels()[i]; s.push("panel"+i+" screen="+p.screen+" hiding="+p.hiding+" location="+p.location+" geom="+p.geometry.width+"x"+p.geometry.height);} for (var j=0;j<desktops().length;j++){var d=desktops()[j]; s.push("desktop"+j+" screen="+d.screen+" geom="+d.geometry.width+"x"+d.geometry.height+" wallpaper="+d.wallpaper);} s.push("screens="+screenCount); print(s.join(" | "))'

echo
echo "===== C. force panel visible (hiding=none) ====="
PS 'panels()[0].hiding="none"; print("panel0 hiding now="+panels()[0].hiding)'

echo
echo "===== D. pixel probes of the white frame ====="
for spec in "100:100" "700:100" "100:1600" "700:1600" "300:3000"; do
  x=${spec%%:*}; y=${spec##*:}
  px=$(ffmpeg -hide_banner -loglevel error -i /root/shot_noobs_1.png -vf "crop=1:1:$x:$y" -f rawvideo -pix_fmt rgb24 - 2>/dev/null | od -An -tu1 | tr -s ' ')
  echo "  pixel($x,$y) =$px"
done

echo
echo "===== E. screenshot after forcing panel visible ====="
sleep 2
rm -f /root/shot_panel.png
timeout 60 ffmpeg -hide_banner -loglevel error -device /dev/dri/card0 -f kmsgrab -i - -frames:v 1 -vf 'hwdownload,format=bgra' -update 1 -y /root/shot_panel.png 2>&1 | tail -2
ls -l /root/shot_panel.png

echo
echo "===== F. KWin script: window list + screens ====="
cat > /tmp/kdump.js <<'EOF'
var out = [];
var cs = workspace.clientList();
out.push("clients=" + cs.length);
for (var i = 0; i < cs.length; i++) {
  var c = cs[i];
  var g = c.frameGeometry;
  out.push(i + ": " + c.resourceClass + " | '" + c.caption + "' | " + g.x + "," + g.y + " " + g.width + "x" + g.height +
           " | minimized=" + c.minimized + " | skipTaskbar=" + c.skipTaskbar + " | normalWindow=" + c.normalWindow +
           " | out=" + (c.output ? c.output.name : "?"));
}
try {
  var ss = workspace.screens;
  out.push("screens=" + ss.length);
  for (var j = 0; j < ss.length; j++) {
    var sg = ss[j].geometry;
    out.push("  screen" + j + " " + ss[j].name + " " + sg.x + "," + sg.y + " " + sg.width + "x" + sg.height);
  }
} catch (e) { out.push("screens err: " + e); }
print(out.join("\n"));
EOF
U qdbus org.kde.KWin /Scripting org.kde.kwin.Scripting.loadScript /tmp/kdump.js 2>&1
U qdbus org.kde.KWin /Scripting org.kde.kwin.Scripting.start 2>&1
sleep 3
echo "-- kwin log (script output) --"
U journalctl --user -b --no-pager 2>&1 | grep -a -A40 "clients=" | tail -45
echo DONE
