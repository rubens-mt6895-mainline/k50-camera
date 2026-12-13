#!/bin/bash
L=/root/authlive.log
echo "=== algo verdicts ==="
grep -aE 'gf_fingerlist_authenticate|gf_algo_authenticate|errno=1006|errno=1064|score|match' "$L" | tail -20
echo "=== status counts ==="
grep -aoE 'IRQ status=[0-9]+' "$L" | sort | uniq -c | sort -rn | head
echo "=== press blocks ==="
grep -ac 'put the ENROLLED finger' "$L"
