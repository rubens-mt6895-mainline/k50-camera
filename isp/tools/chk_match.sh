#!/bin/bash
L=/root/v188_auth3.log
echo "=== match lines ==="
grep -aE 'authenticate success|finger_id=|no finger match|score' "$L" | tail -10
echo "=== 0x02 with frame ==="
grep -a -B2 -A6 'irq_type=0x00000002' "$L" | grep -aE 'irq_type=0x00000002|frame len=|EXIT|status=1006|status=1064|errno=1006|errno=1064' | tail -20
echo "=== running ==="
pgrep -af ta_host.v188 || echo stopped
