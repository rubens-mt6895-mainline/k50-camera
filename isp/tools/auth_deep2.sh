#!/bin/bash
set -u
L=/tmp/auth3.log
echo "attempts: $(grep -c '=== ATTEMPT' $L)"
echo "--- press/frame evidence ---"
grep -nE '\[pg\]|PRESS|mean=|frame|FRAME|irq_type' $L | tail -25
echo "--- last attempt markers ---"
grep -nE '=== ATTEMPT|=== EXIT|matched=|status=' $L | tail -12
