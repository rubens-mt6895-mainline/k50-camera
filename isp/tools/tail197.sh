#!/bin/bash
echo "=== tail 25 ==="
tail -25 /root/v197dry.log
echo "=== crash lines ==="
grep -aE 'FAULT|SIGSEGV|Segmentation' /root/v197dry.log | head -5
