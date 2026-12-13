#!/bin/bash
cd /mnt/d/K50-Debian/out/backup-20261108 || exit 1
tar tzf fp-work-1108.tgz | awk -F/ '{print $1"/"$2}' | sort -u | head -20
echo "--- counts ---"
echo "goodixta-store: $(tar tzf fp-work-1108.tgz | grep -c '^var/lib/goodixta/')"
echo "opt-bin:        $(tar tzf fp-work-1108.tgz | grep -c '^opt/goodixta/')"
