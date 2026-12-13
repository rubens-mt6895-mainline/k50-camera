#!/bin/bash
shot() {
  rm -f "$1"
  timeout 60 ffmpeg -hide_banner -loglevel error -device /dev/dri/card0 -f kmsgrab -i - \
    -frames:v 1 -vf 'hwdownload,format=bgra' -update 1 -y "$1" 2>&1 | tail -2
  ls -l "$1" 2>&1
}

echo "===== OBS window geometry config ====="
grep -a -i -A4 "BasicWindow\|geometry\|pos\|size" /home/k50/.config/obs-studio/user.ini 2>&1 | head -30
echo "--- global.ini window-ish keys ---"
grep -a -i "Window\|geometry" /home/k50/.config/obs-studio/global.ini 2>&1 | head -10

echo
echo "===== kill OBS ====="
pkill -x obs; sleep 3
pgrep -ax obs || echo "obs not running"

echo
echo "===== screenshot WITHOUT OBS (immediately) ====="
shot /root/shot_noobs_1.png
sleep 4
echo "===== screenshot WITHOUT OBS (+4s, tests repaint) ====="
shot /root/shot_noobs_2.png

echo
echo "===== compare the two frames (is content identical?) ====="
md5sum /root/shot_noobs_1.png /root/shot_noobs_2.png

echo DONE
