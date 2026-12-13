#!/bin/bash
echo "=== who asked for reboot (prev boot) ==="
journalctl -b -1 --no-pager 2>/dev/null | grep -aiE 'System is rebooting|shutdown\[|reboot.target|scheduled reboot|logind.*(reboot|power)|systemd-shutdown|Requested transaction' | tail -12
echo "=== last 8 lines before shutdown ==="
journalctl -b -1 --no-pager 2>/dev/null | tail -8
