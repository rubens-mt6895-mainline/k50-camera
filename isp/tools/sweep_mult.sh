#!/bin/bash
# Sweep 0x0307 (VT PLL multiplier) via direct i2c while streaming, and measure
# the SOF rate for each value.
#
# Why direct i2c: boot_cam.sh loads the sensor with a bare `ins imx582`, so the
# driver's p_sensor_mult parameter never reaches the module and every earlier
# "the multiplier is locked" reading was really just the table value 0xB4.
# A direct i2c write during streaming was measured to land (0x99 -> reads 0x99),
# so this is the only path that actually tests the multiplier.
#
# Line time scales as 1/mult, so a larger value must raise the SOF rate or the
# multiplier is not the lever.
set -u
I2C="i2ctransfer -y -f 10"
ADDR=0x10
WIN=${WIN:-8}          # seconds to observe per value

wr() { $I2C w3@$ADDR 0x03 0x07 "$1" 2>&1; }
rd() { $I2C w2@$ADDR 0x03 0x07 r1 2>/dev/null | tr -d '\n'; }

sof_count() { dmesg | grep -c "RUBENS-RAWEN" 2>/dev/null; }

echo "start streaming in the background first (v4l2cap on /dev/video4),"
echo "then run this script.  Each value is written, verified and observed for ${WIN}s."
echo

for M in 0xB4 0xC8 0xE1 0xF0 0xFF; do
	echo "===== 0x0307 <- $M ====="
	wr "$M"
	sleep 1
	GOT=$(rd)
	echo "  readback: $GOT"
	if [ "$GOT" != "$M" ] && [ "$GOT" != "$(echo $M | sed 's/0x//' | tr 'A-F' 'a-f')" ]; then
		echo "  WRITE REJECTED (readback differs) - sensor clamps this value"
	fi
	# SOF rate over the window
	A=$(dmesg | grep -c "RUBENS-SEG" 2>/dev/null)
	sleep "$WIN"
	B=$(dmesg | grep -c "RUBENS-SEG" 2>/dev/null)
	echo "  RUBENS-SEG lines in ${WIN}s: $((B - A))"
	echo
done

echo "restore 0xB4"
wr 0xB4
echo "done.  Interpretation: if the SOF/SEG rate rises with the multiplier, the"
echo "multiplier is the lever and the ceiling is 255 (0xFF).  If it does not move,"
echo "the sensor is using another divider (compare tools/dump_pll.sh output with"
echo "the mode table: 0x0301=05 0x0303=02 0x0305=02 0x0306=00 0x0310=01)."
