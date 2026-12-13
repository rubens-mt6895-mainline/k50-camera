#!/bin/bash
# Truncate the mangled doc back to the last good line, then append a clean §6.
set -eu
D=/mnt/d/K50-Debian/docs/LUIS_GOODIX_TA_20261103.md
head -129 "$D" > /tmp/d6
cp /tmp/d6 "$D"
if [ -s /mnt/d/K50-Debian/tools/doc_s6.md ]; then
	cat /mnt/d/K50-Debian/tools/doc_s6.md >> "$D"
fi
wc -l "$D"
tail -4 "$D"
