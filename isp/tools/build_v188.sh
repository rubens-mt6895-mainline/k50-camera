#!/bin/bash
set -e
cd /mnt/d/K50-Debian
aarch64-linux-gnu-gcc -O2 -static -Wall -Wl,-Ttext-segment=0x10000000 \
  -o out/ta_host.v188 src/ta_host_v100_presence.c -lm 2> /tmp/v188_build.log || {
    echo BUILD_FAILED; tail -20 /tmp/v188_build.log; exit 1; }
ls -l out/ta_host.v188
md5sum out/ta_host.v188
grep -c 'warning' /tmp/v188_build.log || true
