#!/usr/bin/env bash
# Wait until the K50 answers ping, then print its status.
set -u
DEVHOST=10.140.181.68
i=0
while [ $i -lt 30 ]; do
	i=$((i + 1))
	if ping -c1 -W2 "$DEVHOST" >/dev/null 2>&1; then
		echo "up after ${i} tries"
		exit 0
	fi
	sleep 5
done
echo "still down after ${i} tries"
exit 1
