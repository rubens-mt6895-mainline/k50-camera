#!/bin/bash
echo "=== check1/check2/data_process ==="
grep -aE 'image_check1|image_check2|bad quality|quality = |data_process_check' /root/idfix3.log | sed 's/\[ta\/3\] \[GF_TA\]//' | head -20
echo "=== acquired ==="
grep -aE 'get_acquired_info' /root/idfix3.log | sed 's/\[ta\/3\] \[GF_TA\]//' | head -10
echo "=== algo errors ==="
grep -aE '\[E\]' /root/idfix3.log | sed 's/\[ta\/3\] //' | sort | uniq -c | sort -rn | head -10
