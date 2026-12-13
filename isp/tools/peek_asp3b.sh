#!/bin/bash
L=/root/asp_on3.log
echo "--- finalize/save ---"
grep -aE 'finger list@|early SAVE|SAVE final|pre-SAVE list|finger node dump' "$L" | tail -12
echo "--- store ---"
ls -l /var/lib/goodixta/ | sed 's/  */ /g'
echo "--- process ---"
pgrep -af 'ta_host.v190' | head -3 || echo none
