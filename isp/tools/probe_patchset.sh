#!/bin/bash
# Probe the TA patch sites applied by each candidate ta_host binary.
# gdb break at ta_init (after TA load + patch), dump runtime words at the patch sites.
# NOTE: /tmp is noexec on k50-linux -> probe binary must live under /opt/goodixta.
cd /opt/goodixta || exit 1
for b in "$@"; do
  echo "##### binary: $b (md5 $(md5sum bin/$b | cut -c1-32))"
  cp -f "bin/$b" probe_bin
  chmod 755 probe_bin
  timeout 120 gdb -batch -x /tmp/gdbprobe.txt --args ./probe_bin ta/goodixfp.ta enroll 1 2>&1 \
    | grep -E '\[loader\]|PATCH SITE|stub site|1047->0|by_id entry|cbz|caller of|^0x[0-9a-f]{5,8}:|END DUMP|Error|Breakpoint 1' \
    | head -60
  rm -f probe_bin
  echo
done
echo ALLDONE
