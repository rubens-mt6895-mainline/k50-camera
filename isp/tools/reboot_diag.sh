#!/bin/bash
echo "=== store ==="
ls -l /var/lib/goodixta/ | grep -E 'finger|auth_token'
echo "=== previous boot tail ==="
journalctl -b -1 -n 25 --no-pager 2>/dev/null | tail -25
echo "=== oops/panic search (prev boot) ==="
journalctl -b -1 --no-pager 2>/dev/null | grep -aiE 'panic|Oops|BUG:|watchdog|goodix|reboot' | tail -15
