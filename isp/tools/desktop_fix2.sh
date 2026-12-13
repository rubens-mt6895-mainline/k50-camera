#!/bin/bash
E="XDG_RUNTIME_DIR=/run/user/1000 DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/1000/bus WAYLAND_DISPLAY=wayland-0 DISPLAY=:1"
XA=$(ls /run/user/1000/xauth_* | head -1)
U() { runuser -u k50 -- env $E XAUTHORITY=$XA "$@"; }
CFG=/home/k50/.config/plasma-org.kde.plasma.desktop-appletsrc

echo "===== A. FIRST plasmashell errors this boot (head of journal) ====="
U journalctl --user -u plasma-plasmashell -b --no-pager 2>&1 | head -25

echo
echo "===== B. appletsrc containments (lastScreen / plugin / wallpaper) ====="
ls -l $CFG
echo "-- containments --"
grep -a -n "^\[Containments\]\[[0-9]*\]$\|^plugin=\|^lastScreen=\|^wallpaper=\|^activityId=\|^formfactor=\|^location=\|^Items\|^itemCount=" $CFG | head -60
echo "-- wallpaper sections --"
grep -a -n "Wallpaper\|Image=\|SlidePaths\|FillMode\|Color=" $CFG | head -20

echo
echo "===== C. kscreen configs (any 1920x1080 / extra outputs?) ====="
ls -lt /home/k50/.local/share/kscreen/*/ 2>&1 | head -20
for f in /home/k50/.local/share/kscreen/*/outputs/*; do echo "-- $f"; head -20 "$f"; done 2>&1 | head -60

echo
echo "===== D. restart plasmashell ====="
U systemctl --user restart plasma-plasmashell
sleep 12
U systemctl --user is-active plasma-plasmashell
U journalctl --user -u plasma-plasmashell -b --no-pager 2>&1 | tail -12

echo
echo "===== E. screenshot after restart ====="
rm -f /root/shot_after_ps.png
timeout 60 ffmpeg -hide_banner -loglevel error -device /dev/dri/card0 -f kmsgrab -i - -frames:v 1 -vf 'hwdownload,format=bgra' -update 1 -y /root/shot_after_ps.png 2>&1 | tail -2
ls -l /root/shot_after_ps.png
for spec in "100:100" "700:100" "100:1600" "700:3000"; do
  x=${spec%%:*}; y=${spec##*:}
  echo "  pixel($x,$y) =$(ffmpeg -hide_banner -loglevel error -i /root/shot_after_ps.png -vf "crop=1:1:$x:$y" -f rawvideo -pix_fmt rgb24 - 2>/dev/null | od -An -tu1 | tr -s ' ')"
done
echo DONE
