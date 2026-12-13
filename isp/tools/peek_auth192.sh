#!/bin/bash
L=/root/v192auth.log
echo "=== chain ==="
grep -aE 'asp_load_templates|add the finger|finger list@|IRQ status=|no match|authenticate success|finger_id=|matched=' "$L" 2>/dev/null | tail -25
echo "=== dbg ==="
grep -aE '\[dbg\]' "$L" 2>/dev/null | tail -5
echo "=== running ==="
pgrep -af 'ta_host.v192' || echo stopped
