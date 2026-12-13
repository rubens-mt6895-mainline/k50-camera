#!/bin/bash
L=/root/v189_auth.log
echo "=== after 23:49 ==="
grep -aE 'cheap dac reload|authenticate success|no finger match|matched=|status=1006|status=1064' "$L" | tail -12
echo "=== 0x02 frames ==="
grep -aE 'irq_type=0x00000002' "$L" | tail -4
echo "running: $(pgrep -c ta_host.v189 2>/dev/null || echo 0)"
