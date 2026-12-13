#!/bin/bash
set -eu
cd /mnt/d/K50-Debian
aarch64-linux-gnu-gcc -O2 -static -Wall -Wl,-Ttext-segment=0x10000000 \
  -o out/ta_host.v192 src/ta_host_v100_presence.c -lm 2> /tmp/v190_build.log || {
    echo "BUILD FAILED"; grep -E 'error' /tmp/v190_build.log | head -20; exit 1; }
ls -l out/ta_host.v192
md5sum out/ta_host.v192
grep -cE 'warning' /tmp/v190_build.log || true
