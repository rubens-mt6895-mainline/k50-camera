#!/bin/bash
cd /mnt/d/K50-Debian
echo "=== ts open handler ==="
grep -n 'flags=0x%x\|flags=0x241\|\[ts\] open' src/ta_host_v100_presence.c | head
echo "=== secure object / persistent handlers ==="
grep -n 'get_persistent_object_size\|save_persistent_object\|secure_object' src/ta_host_v100_presence.c | head -20
