#!/bin/bash
echo "=== tail milestones ==="
grep -aE 'finger list@|early SAVE|SAVE try|SAVE final|POST_ENROLL|v19[0-9] renamed|ready save so' /root/live.log | tail -20
echo "=== store ==="
ls -l /var/lib/goodixta | sed 's/  */ /g' | tail -12
echo "=== quality/dbg ==="
grep -aE 'image_quality|valid_area|\[dbg\]' /root/live.log | tail -6
