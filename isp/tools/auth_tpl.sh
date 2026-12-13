#!/bin/bash
set -u
L=/tmp/auth3.log
echo "=== 加载后的模板信息 ==="
grep -nE 'TemplateLen|sizeof|tpl=|template_num|finger_id=|add the finger|finger list@' $L | head -25
echo
echo "=== 每次 authenticate 的返回值链 ==="
grep -nE 'gf_algo_authenticate|asp_sample_asp|authenticate_enhance|g_reject_num' $L | head -25
echo
echo "=== 图像/传感器参数 ==="
grep -nE 'g_sensor|sensor_type|row =|col =|image_mode|MODE_' $L | head -15
