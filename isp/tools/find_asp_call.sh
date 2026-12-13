#!/bin/bash
cd /mtb 2>/dev/null
cd /mnt/d/K50-Debian
objdump -d --start-address=0x41a260 --stop-address=0x41a8f8 refs/goodixfp.ta 2>/dev/null | grep -n -B6 -A10 '436d58'
