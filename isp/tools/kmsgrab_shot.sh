#!/bin/bash
echo "===== install ffmpeg (for DRM scanout grab) ====="
if ! command -v ffmpeg >/dev/null 2>&1; then
  DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends ffmpeg 2>&1 | tail -5
fi
ffmpeg -hide_banner -version 2>&1 | head -2

echo
echo "===== kmsgrab: list devices/formats ====="
ffmpeg -hide_banner -h demuxer=kmsgrab 2>&1 | head -20

echo
echo "===== grab 1 frame from DRM scanout (card0) ====="
rm -f /root/shot1.png /root/shot1_raw.nut
timeout 60 ffmpeg -hide_banner -loglevel warning -device /dev/dri/card0 -f kmsgrab -i - \
  -frames:v 1 -vf 'hwdownload,format=bgra' -y /root/shot1.png 2>&1 | tail -8
ls -l /root/shot1.png 2>&1
file /root/shot1.png 2>&1

echo
echo "===== also try raw (no hwdownload) to see the modifier ====="
ffmpeg -hide_banner -loglevel info -device /dev/dri/card0 -f kmsgrab -i - -frames:v 1 -f null - 2>&1 | egrep -i 'format|modifier|size|stream|error|failed' | head -12
echo DONE
