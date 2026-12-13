#!/bin/bash
echo "=== error lines ==="
grep -aE '\[E\]|errno=|exit\. err' /root/cali3.log | sed 's/\[ta\/3\] //' | sort | uniq -c | sort -rn | head -20
echo "=== preprocess ctx ==="
grep -aE 'preprocess|cali_common|calibration_type' /root/cali3.log | sed 's/\[ta\/3\] //' | sort | uniq -c | sort -rn | head -12
