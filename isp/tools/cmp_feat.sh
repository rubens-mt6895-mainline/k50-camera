#!/bin/bash
echo "=== enroll log: feat/mat lines ==="
grep -aE '\[dbg\]|mat=|minutiae|w=|h=' /tmp/en24.log | tail -12
echo "=== enroll: quality/threshold lines ==="
grep -aiE 'quality|area_thr|threshold' /tmp/en24.log | tail -8
echo "=== auth: template load lines ==="
grep -aE 'template|temp_info|sizeof' /tmp/auth_v2.log | tail -10
