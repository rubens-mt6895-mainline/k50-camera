#!/bin/bash
L=/root/v189_auth.log
echo "=== fingerlist load ==="
grep -aE 'add the finger|finger list@|finger_id=|sync data to backup' "$L" | head -10
echo "=== verdict context ==="
grep -a -n 'IRQ status=1064' "$L" | head -3
echo "---"
awk '/IRQ status=1064/{c=NR} c && NR>=c && NR<=c+14' "$L" | grep -aE 'score|reject|match|tpl|feature|quality|1[0-9]{3}' | head -20
echo "=== counts ==="
echo "1064: $(grep -ac 'IRQ status=1064' $L)  1006: $(grep -ac 'IRQ status=1006' $L)  1107: $(grep -ac '1107' $L)"
