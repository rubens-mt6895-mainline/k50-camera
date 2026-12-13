#!/bin/bash
echo "=== numeric quality/area ==="
grep -aoE 'image_quality\(threshold\)=[-0-9]+\([0-9]+\)' /root/cali3.log | head -20
grep -aoE 'valid_area\(threshold\)=[-0-9]+\([0-9]+\)' /root/cali3.log | head -20
echo "=== key points ==="
grep -aoE 'key_point_num=[0-9]+' /root/cali3.log | head -20
echo "=== acquired sequence ==="
grep -aE 'get_acquired_info|data_process_image_check' /root/cali3.log | sed 's/\[ta\/3\] //' | sed 's/\[GF_TA\]//' | head -24
