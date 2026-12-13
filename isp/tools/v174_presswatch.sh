#!/bin/bash
# October build (presswatch): free-running 1016 wake->capture loop, one line per frame.
# Used here only to answer "does this sensor still see a finger at all".
set -u
DEV=root@10.140.181.68
SSHOPTS="-i $HOME/.ssh/k50_key -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=8 -o BatchMode=yes"
SECS=${1:-40}

scp $SSHOPTS -O -q /mnt/d/K50-Debian/out/ta_host.v174 "$DEV:/tmp/ta_host.v174" || exit 1

ssh $SSHOPTS $DEV "bash -s -- $SECS" <<'EOF'
set -u
SECS=$1
chmod +x /tmp/ta_host.v174
cd /opt/goodixta || exit 1
before=$(awk '$0 ~ /spi0\.0/ {print $2}' /proc/interrupts | head -1)
echo ">>> PRESS NOW <<<"
timeout $((SECS+20)) env TA_LOG_LEVEL=3 /tmp/ta_host.v174 ./ta/goodixfp.ta presswatch $SECS > /tmp/pw.log 2>&1
after=$(awk '$0 ~ /spi0\.0/ {print $2}' /proc/interrupts | head -1)
echo "== frames =="
grep -E "FRAME|frame" /tmp/pw.log | head -80
echo "== summary =="
grep -E "done:|presses=|PG_" /tmp/pw.log | head -10
echo "== errors =="
grep -iE "1107|failed|error" /tmp/pw.log | head -8
echo "== irq =="
echo "spi0.0: $before -> $after"
echo "== tail =="
tail -5 /tmp/pw.log
EOF
