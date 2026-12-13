#!/bin/bash
set -e
cd /mnt/d/K50-Debian/refs/stock_hal
aarch64-linux-gnu-objdump -d libgf_hal.so > /tmp/hal.dis 2>/dev/null || true
echo "=== plt entry for gf_ca_invoke_command ==="
grep -n "gf_ca_invoke_command@plt\|<gf_ca_invoke_command" /tmp/hal.dis | head -5
echo
echo "=== all bl to invoke_command ==="
grep -c "bl.*gf_ca_invoke_command" /tmp/hal.dis || true
echo
echo "=== immediates near calls (cmd ids) ==="
awk '
/bl.*gf_ca_invoke_command/ {
  for (i = 1; i <= 12; i++) { if (i in buf) print addr" | "buf[i] }
  print "---"
}
{ buf[NR%12] = $0 }
' /tmp/hal.dis | grep -E "mov[[:space:]]+w[0-9]+, #(9[0-9][0-9]|10[0-9][0-9])|---" | head -60
