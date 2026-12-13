#!/bin/bash
# inspect_fprintd_api.sh -- 看他们 fprintd.py 暴露的 D-Bus 方法/信号
set -u
R=/mnt/d/K50-Debian/refs/luis_goodix_ta/goodix-ta/src/goodix-fprintd.py
echo "=== dbus method decorators ==="
grep -n '@dbus.service.method\|@dbus.service.signal' $R | head -40
echo
echo "=== EnrollStatus / enroll path ==="
grep -n 'EnrollStatus\|def Enroll\|_enroll\|ENROLL' $R | head -40
echo
echo "=== Claim / Release / policy ==="
grep -n 'def Claim\|def Release\|def StartSession\|def StopSession' $R
echo
echo "=== main ==="
sed -n '840,900p' $R
