#!/bin/bash
# build v176 (vendor order: ENROLL(1007) before the first 1016 poll)
set -e
cd /mnt/d/K50-Debian
aarch64-linux-gnu-gcc -O2 -static -Wall -Wl,-Ttext-segment=0x10000000 \
	-o out/ta_host.v176 src/ta_host_v100_presence.c -lm 2>out/v176.build.log || {
	tail -30 out/v176.build.log; exit 1; }
ls -l out/ta_host.v176
md5sum out/ta_host.v176
grep -c "" out/v176.build.log || true
