#!/usr/bin/env python3
"""v12: make `presence` edge-driven, like the retail HAL.

The retail HAL never polls GF_CMD_IRQ(1016): its 15-minute capture shows six
of them, every one preceded by a hardware interrupt.  Each un-pressed poll we
sent so far drove the trustlet's state machine through the "no event" branch,
straight into gf_milan_switch_mode() -> gf_hw_set_mode() -> the DAC validity
check that fails with 1107.  So: wait for the kernel's GPIO edge first, and
only then hand the trustlet one 1016.

TA_IRQ_EDGE=1 turns it on (default off, so every earlier script keeps its
old behaviour).
"""
import io
import re

PATH = "/mnt/d/K50-Debian/refs/luis_goodix_ta_v2/goodix-ta/src/ta_host.c"

ANCHOR = "\t\tfor (t0 = time(NULL); time(NULL) - t0 < secs; ) {\n"
GATE = """\t\t\t/* v12: stock is edge driven.  Block on the GPIO line and only
\t\t\t * send 1016 once the chip actually pulled it; an un-pressed
\t\t\t * 1016 walks the trustlet's no-event branch into a
\t\t\t * switch_mode -> DAC check -> 1107. */
\t\t\tif (getenv("TA_IRQ_EDGE")) {
\t\t\t\tuint32_t wt = 500;
\t\t\t\tlong wr = ioctl(g_spifd, GOODIX_FP_IOC_WAIT_FINGER, &wt);

\t\t\t\tif (wr != 0) {
\t\t\t\t\tif (getenv("TA_IRQ_EDGE_VERBOSE"))
\t\t\t\t\t\tfprintf(stderr, "[edge] idle %u ms\\n", wt);
\t\t\t\t\tcontinue;
\t\t\t\t}
\t\t\t\tfprintf(stderr, "[edge] irq latched (state=%u)\\n", wt);
\t\t\t}
"""


def main():
    src = io.open(PATH, encoding="utf-8").read()
    if "TA_IRQ_EDGE" in src:
        print("already patched")
        return
    if src.count(ANCHOR) != 1:
        raise SystemExit("anchor not unique: %d" % src.count(ANCHOR))
    src = src.replace(ANCHOR, ANCHOR + GATE, 1)
    io.open(PATH, "w", encoding="utf-8", newline="\n").write(src)
    print("patched")


if __name__ == "__main__":
    main()
