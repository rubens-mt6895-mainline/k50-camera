#!/bin/bash
set -e
echo "--- archive ---"
ls -l /root/fp-work-1108.tgz 2>/dev/null || echo "NO ARCHIVE ON DEVICE"
echo "--- top dirs of archive ---"
tar tzf /root/fp-work-1108.tgz 2>/dev/null | awk -F/ '{print $1"/"$2}' | sort -u | head -20
