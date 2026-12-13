set -u
cd /mnt/d/K50-Debian/refs/luis_goodix_ta_v2/goodix-ta
cp -n src/ta_host.c src/ta_host.c.pre_v6 2>/dev/null
python3 /mnt/d/K50-Debian/tools/patch_v6_bigbuf.py
aarch64-linux-gnu-gcc -O2 -static -Wall -Wno-unused-parameter -Wl,-Ttext-segment=0x10000000 -o bin/ta_host.v6 src/ta_host.c -lm 2> /mnt/d/K50-Debian/out/v6.build.log
rc=$?
echo "build rc=$rc"
tail -5 /mnt/d/K50-Debian/out/v6.build.log
ls -l bin/ta_host.v6 2>/dev/null && md5sum bin/ta_host.v6
