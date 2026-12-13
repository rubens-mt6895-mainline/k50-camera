#!/bin/bash
echo "=== ENROLL / IRQ / frame lines ==="
grep -aE 'ENROLL status=|irq_type=|frame len=|tplcheck|POST_ENROLL' /root/c35real.log | head -40
echo "=== counts ==="
echo "ENROLL: $(grep -ac 'ENROLL status=' /root/c35real.log)"
echo "irq02: $(grep -ac 'irq_type=0x00000002' /root/c35real.log)"
echo "frames: $(grep -ac 'frame len=' /root/c35real.log)"
echo "quality: $(grep -ac 'image_quality' /root/c35real.log)"
echo "=== tail ==="
tail -8 /root/c35real.log
