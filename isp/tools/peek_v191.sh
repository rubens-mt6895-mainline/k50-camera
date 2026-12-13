#!/bin/bash
echo "presses: $(grep -acE 'PRESS detected' /root/v191.log)"
grep -aE 'tplcheck|v191 renamed|early SAVE|SAVE final|POST_ENROLL' /root/v191.log | tail -10
echo "--- store ---"
ls -l /var/lib/goodixta/ | sed 's/  */ /g' | grep -aE 'asp_template|finger_0_[0-9]' || true
