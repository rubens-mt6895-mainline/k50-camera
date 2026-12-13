#!/bin/bash
L=/root/v192b.log
echo "=== pre-SAVE / dump ==="
grep -aE 'pre-SAVE list|finger node dump|v191 renamed|early SAVE|ASP switch before SAVE|ready save so' "$L" | tail -15
echo "=== around finalize ==="
grep -an 'tplcheck prev=2 tpl=3' "$L" | tail -2
echo "=== node dump block ==="
awk '/finger node dump/{f=1} f{print; c++} c>10{exit}' "$L"
