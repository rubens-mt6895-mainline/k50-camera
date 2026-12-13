#!/usr/bin/env bash
# Snapshot the trustlet's chip mode/state during a plain presence run (no press needed).
set -u
LOG=/tmp/mode.log
chown -R k50:k50 /var/lib/goodixta
cd /opt/goodixta
timeout 25 env TA_LOG_LEVEL=5 GOODIXTA_PRESENCE=chip ./bin/ta_host ./ta/goodixfp.ta presence 4 >$LOG 2>&1
echo "=== modes ==="
grep -h "gf_hw_set_mode\|g_milan_chip_handle.mode\|set_next_chip_state" $LOG | sed 's/.*talog: //;s/.*\]\[/[/' | sort | uniq -c | sort -rn | head -20
echo "=== irq pre ==="
grep -h "irq_pre_process\|gf_hw_get_irq_type\|gf_hw_clear_irq" $LOG | sed 's/.*talog: //' | head -12
echo "=== init_finished ==="
grep -h "gf_milan" $LOG | sed 's/.*talog: //' | tail -20
chown -R k50:k50 /var/lib/goodixta 2>/dev/null
