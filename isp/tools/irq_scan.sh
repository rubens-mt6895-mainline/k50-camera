#!/bin/bash
# Device-side: scan past logs for finger-down IRQ (0x02) vs image-ready (0x80).
for f in /tmp/en8*.log /tmp/en9*.log /tmp/pw*.log /tmp/st_*.log /tmp/prest.log /var/log/goodix-fprintd-enroll.log; do
	[ -f "$f" ] || continue
	n2=$(grep -ac 'irq_type=0x00000002' "$f")
	n80=$(grep -ac 'irq_type=0x00000080' "$f")
	n4=$(grep -ac 'irq_type=0x00000004' "$f")
	hand=$(grep -aci 'finger' "$f")
	printf '%-44s 0x02=%-4s 0x80=%-4s 0x04=%-4s fingerish=%s\n' "$f" "$n2" "$n80" "$n4" "$hand"
done
