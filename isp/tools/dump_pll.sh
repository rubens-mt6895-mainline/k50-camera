#!/bin/bash
# Dump every IMX582 register that determines the frame rate, and compare each
# value with the mode table.  Run this while the camera is streaming.
#
# Why this matters: the PLL register group in our 4000x3000 mode table is
# byte-identical to the vendor's (0x0301/0303/0305/0306/0307/030B/030D/030E/
# 030F/0310), and MCLK is confirmed 24 MHz (DT picks CLK_TOP_UNIVPLL_192M_D8,
# factor 1/1).  With the same input and the same registers the sensor must
# produce the same pixel clock, yet the measured line time is about twice the
# vendor's.  Either something rewrites these at runtime or the measurement is
# being misinterpreted - this script distinguishes the two.
set -u
I2C="i2ctransfer -y -f 10"
ADDR=0x10

rd() { $I2C w2@$ADDR 0x$1 0x$2 r1 2>/dev/null | tr -d '\n'; }
rd16() {
	local hi lo
	hi=$(rd $1 $2); hi=${hi#0x}
	lo=$(rd $1 $((0x$2 + 1))); lo=${lo#0x}
	printf "%s%s" "$hi" "$lo"
}

echo "=== INCK (must be 0x18 = 24 MHz) ==="
printf "0x0136 = %s   expected 0x18\n" "$(rd 01 36)"
printf "0x0137 = %s   expected 0x00\n" "$(rd 01 37)"

echo
echo "=== VTPLL group (all must match the mode table) ==="
printf "0x0301 = %s   table 0x05\n" "$(rd 03 01)"
printf "0x0303 = %s   table 0x02\n" "$(rd 03 03)"
printf "0x0305 = %s   table 0x02\n" "$(rd 03 05)"
printf "0x0306 = %s   table 0x00\n" "$(rd 03 06)"
printf "0x0307 = %s   table 0xB4\n" "$(rd 03 07)"
printf "0x030B = %s   table 0x01\n" "$(rd 03 0b)"
printf "0x030D = %s   table 0x18\n" "$(rd 03 0d)"
printf "0x030E = %s   table 0x05\n" "$(rd 03 0e)"
printf "0x030F = %s   table 0x5A\n" "$(rd 03 0f)"
printf "0x0310 = %s   table 0x01\n" "$(rd 03 10)"

echo
echo "=== geometry (HTS/VTS decide the frame period for a given line time) ==="
HTS=$(rd16 03 42); VTS=$(rd16 03 40)
printf "HTS 0x0342/43 = 0x%s = %d   table 0x1EC0 = 7872\n" "$HTS" "$(printf "%d" 0x$HTS 2>/dev/null || echo 0)"
printf "VTS 0x0340/41 = 0x%s = %d   table 0x0E4A = 3658\n" "$VTS" "$(printf "%d" 0x$VTS 2>/dev/null || echo 0)"

echo
echo "=== frame length limits (driver-side) ==="
printf "0x0100 mode select = %s (0=standby 1=streaming)\n" "$(rd 01 00)"

echo
echo "=== interpretation ==="
echo "line_time = HTS / pixel_clock,  frame = VTS * line_time"
echo "  vendor: HTS 7872, VTS 3658, 30 fps -> line 9.1 us, pixel ~865 MHz"
echo "  ours  : measured ~20.5 us/line  -> pixel ~384 MHz"
echo "If every register above matches, the PLL is not delivering 865 MHz even"
echo "though it is programmed to: look at the sensor clock enable/standby"
echo "sequencing (0x0100 transitions) rather than at the values."
