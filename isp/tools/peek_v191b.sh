#!/bin/bash
L=/root/v191.log
echo "=== rename + save lines ==="
grep -aE 'v191 renamed|rename miss|early SAVE|SAVE try|SAVE final|finger list@|ready save so' "$L" | tail -20
echo "=== finger_id mentions ==="
grep -aE 'finger_id=[0-9]+|find slot|generate finger|set_finger_status' "$L" | tail -15
