#!/bin/bash
# Wait for the phone to answer on :22, then run the v11 IRQ probe once.
# Kept as a file: inline quoting through pwsh -> wsl -> bash keeps eating $VAR.
LOG=/mnt/d/K50-Debian/out/v11_probe_auto.log
mkdir -p /mnt/d/K50-Debian/out
: > "$LOG"
for i in $(seq 1 240); do
	if timeout 3 bash -c 'echo > /dev/tcp/10.140.181.68/22' 2>/dev/null; then
		echo "=== SSH up at $(date '+%F %T') ===" >> "$LOG"
		bash /mnt/d/K50-Debian/tools/v11_probe.sh >> "$LOG" 2>&1
		echo "=== probe done $(date '+%T') ===" >> "$LOG"
		exit 0
	fi
	sleep 10
done
echo "timeout: device never came back" >> "$LOG"
