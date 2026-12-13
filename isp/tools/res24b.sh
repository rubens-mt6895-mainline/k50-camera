#!/bin/bash
L=/tmp/auth_v2.log
echo "=== frames ==="
grep -aoE 'frame len=[0-9]+' "$L" | sort | uniq -c
echo "=== feat/dbg all ==="
grep -a '\[dbg\]' "$L" | tail -20
echo "=== recognition / algo lines ==="
grep -aiE 'recogn|match|template|tpl|feature' "$L" | grep -av 'duplicate_finger' | tail -25
