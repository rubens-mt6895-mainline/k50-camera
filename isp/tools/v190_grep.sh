#!/bin/bash
L=/root/v190_load.log
echo "=== update/init module ==="
grep -aE 'update_template_feature|init_new_module|ready save so|save_persistent_object\[asp|asp_template_score' "$L" | head -20
echo "=== fingerlist add / auth ==="
grep -aE 'gf_fingerlist_add|authenticate|match|no finger' "$L" | head -20
echo "=== tail 25 ==="
tail -25 "$L"
