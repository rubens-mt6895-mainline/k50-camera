#!/bin/bash
# show context around chosen 1016 invoke sites in /tmp/hal.dis
for a in "$@"; do
  echo "=== line $a ==="
  s=$((a-24)); e=$((a+10))
  sed -n "${s},${e}p" /tmp/hal.dis
done
