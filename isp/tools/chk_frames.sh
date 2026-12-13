#!/bin/bash
echo "=== auth frame sizes ==="
grep -aoE 'frame len=[0-9]+' /root/v189_auth.log | sort | uniq -c | sort -rn | head
echo "=== enroll frame sizes (23:35 run) ==="
grep -aoE 'frame len=[0-9]+' /root/v187_re10.log 2>/dev/null | sort | uniq -c | sort -rn | head
echo "=== verdict lines ==="
grep -aE 'no match on this press|verdict:' /root/v189_auth.log | tail -6
