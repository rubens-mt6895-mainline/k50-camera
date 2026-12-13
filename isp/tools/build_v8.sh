set -eu
cd /mnt/d/K50-Debian/refs/luis_goodix_ta_v2/goodix-ta
cp -n src/ta_host.c src/ta_host.c.pre_v8
python3 /mnt/d/K50-Debian/tools/patch_v8_step.py
aarch64-linux-gnu-gcc -O2 -static -Wall -Wno-unused-parameter -Wl,-Ttext-segment=0x10000000 -o bin/ta_host.v8 src/ta_host.c -lm 2>&1 | grep -E "error|Error" | head -5
ls -l bin/ta_host.v8; md5sum bin/ta_host.v8
