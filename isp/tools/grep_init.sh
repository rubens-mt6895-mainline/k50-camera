#!/bin/bash
grep -n 'enroll] INIT status' /mnt/d/K50-Debian/src/ta_host_v100_presence.c | head
echo "--- seed calls ---"
grep -n 'seed_finger_slots' /mnt/d/K50-Debian/src/ta_host_v100_presence.c
echo "--- 5595-5615 ---"
sed -n '5590,5620p' /mnt/d/K50-Debian/src/ta_host_v100_presence.c
