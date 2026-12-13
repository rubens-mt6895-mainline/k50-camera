#!/usr/bin/env bash
cd /mnt/d/K50-Debian/refs/stock_hal
echo "=== all prop-looking strings mentioning touch/fod/fp"; strings -a mfp-daemon | grep -iE "persist\.|ro\.|vendor\." | sort -u | head -40
echo "=== strings near SYS_NODE"; strings -a -t x mfp-daemon | grep -iE "SYS_NODE_EVENT|touch_event_path|fod_" | head -20
