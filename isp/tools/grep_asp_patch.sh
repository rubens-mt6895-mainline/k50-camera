#!/bin/bash
cd /mnt/d/K50-Debian
grep -n "ASP (anti-spoof)" -B40 src/ta_host_v100_presence.c | sed -n 1,80p
