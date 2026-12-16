#!/usr/bin/env python3
"""v9: diagnose/repair the analog DAC right after INIT_FINISHED.

The v8 run showed SCREEN_ON failing with
  [gf_milan][gf_hw_set_mode] before set FTD UP, check sensor dac invalid
  gf_milan_check_sensor_dac_validity -> errno=1107
i.e. the chip refuses to enter MODE_KEY, which is why nothing ever reports a
finger.  The stock CA reprograms the DAC from OTP inside INIT; we want to see
whether our INIT leaves the sensor registers at their power-on defaults.

DAC_AFTER_INIT=1 dumps the expected (TA context) vs actual (sensor) halfwords
right after INIT_FINISHED; DAC_REPROG=1 additionally calls
milan_update_dac_value() and dumps again.
"""
import sys

SRC = "src/ta_host.c"
src = open(SRC, encoding="utf-8").read()
orig = src

anchor = ("\tst = invoke_cmd(req, cmdbuf, cbsize, CMD_INIT_FINISHED,\n"
          "\t\t\tSZ_INIT_FINISHED, ROUTE_MAIN);\n")
add = anchor + (
    "\tif (getenv(\"DAC_AFTER_INIT\") || getenv(\"DAC_REPROG\")) {\n"
    "\t\tdump_dac_state(\"after-init\");\n"
    "\t\tif (getenv(\"DAC_REPROG\")) {\n"
    "\t\t\treprogram_dac();\n"
    "\t\t\tdump_dac_state(\"after-reprog\");\n"
    "\t\t}\n"
    "\t}\n")
if anchor not in src:
    sys.exit("anchor not found")
src = src.replace(anchor, add, 1)

if src == orig:
    sys.exit("nothing changed")
open(SRC, "w", encoding="utf-8").write(src)
print("patched v9")
