#!/bin/bash
cd /mnt/d/K50-Debian/re/src
f=$(ls gf_algo/ | grep -i asp_load_templates_features | head -1)
echo "file=$f"
cat "gf_algo/$f"
