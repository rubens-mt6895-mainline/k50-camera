#!/bin/bash
cd /tmp
echo "=== context around poll-1 rejection (lines 770-860) ==="
sed -n '770,860p' v176p.log
echo "=== all distinct [ta] error signatures ==="
grep -o 'errno=[0-9]*' v176p.log | sort | uniq -c
