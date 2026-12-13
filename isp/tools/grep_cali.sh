#!/bin/bash
for f in /root/c35real.log /root/en24.log /root/asp_on3.log; do
  [ -f "$f" ] || continue
  echo "== $f"
  echo "  gf_cali lines: $(grep -ac 'gf_cali' $f)"
  grep -a 'gf_cali' $f | head -6
  echo "  acquired_info lines: $(grep -ac 'get_acquired_info' $f)"
  grep -aE 'get_acquired_info.*(quality|area)' $f | head -4
done
