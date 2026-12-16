#!/usr/bin/env python3
"""v11: drive GF_CMD_IRQ (1016) exactly the way the retail HAL does.

Verified against the retail libgf_hal.so (gf_hal common irq path @0x437c8):

    buf = malloc(0x4ffa8); memset(buf, 0, 0x4ffa8);
    buf[0x4fd4c]            = 0;            /* strb wzr, [x24]        */
    *(u32 *)(buf + 0x4fd65) = 0x02000000;   /* stur w8, [x24, #25]    */
    *(u64 *)(buf + 0x4fd6d) = 0;            /* stur xzr, [x24, #29]   */
    *(u32 *)(buf + 0x4fd94) = 512;          /* str  w9, [x24, #72]    */
    *(u32 *)(buf + 0x4ff9c) = 1;            /* str  w8, [x24, #592]   */
    gf_hal_invoke_command(1016, buf, 0x4ffa8);

so step==1 is what the stock HAL writes before every IRQ poll (this is what
the trustlet's irq_pre_process tests), and the IRQ buffer is 0x4ffa8 bytes,
not 0x218.  TA_STOCK_IRQ=0 restores the old ad-hoc seeding.
"""
import sys

P = "/mnt/d/K50-Debian/refs/luis_goodix_ta_v2/goodix-ta/src/ta_host.c"
src = open(P, encoding="utf-8").read()

if "stock_irq_prep" in src:
    sys.exit("already patched")

HELPER = r'''
/* ---- v11: stock IRQ control block -------------------------------------- */
#define SZ_IRQ_BUF 0x4ffa8

/* Rebuild the caller-side IRQ control block the retail HAL passes down.
 * Everything the trustlet keeps between polls lives in this buffer, so it has
 * to be re-created from scratch on every 1016 (stock memsets it too). */
static int stock_irq_prep(uint8_t *irqbuf, size_t irqsize)
{
	const char *e = getenv("TA_STOCK_IRQ");

	if (e && *e == '0')
		return 0;
	if (irqsize < SZ_IRQ_BUF)
		return 0;
	memset(irqbuf, 0, SZ_IRQ_BUF);
	irqbuf[0x4fd4c] = 0;
	*(uint32_t *)(irqbuf + 0x4fd4c + 25) = 0x02000000u;
	*(uint64_t *)(irqbuf + 0x4fd4c + 29) = 0;
	*(uint32_t *)(irqbuf + 0x4fd4c + 72) = 512u;
	*(uint32_t *)(irqbuf + 0x4ff9c) = 1u;	/* step: "poll the chip" */
	*(uint32_t *)irqbuf = CMD_IRQ;
	return 1;
}

static void irq_dump(const char *tag, uint8_t *irqbuf, uint32_t st)
{
	if (!g_verbose)
		return;
	fprintf(stderr,
		"[irqraw %s] st=%u b60=0x%08x b64=0x%08x b70=0x%08x b74=0x%08x step=0x%08x\n",
		tag, st, *(uint32_t *)(irqbuf + 0x60), *(uint32_t *)(irqbuf + 0x64),
		*(uint32_t *)(irqbuf + 0x70), *(uint32_t *)(irqbuf + 0x74),
		*(uint32_t *)(irqbuf + 0x4ff9c));
}
'''

OLD_POLL = '''		*(volatile uint32_t *)(uintptr_t)0x982790UL = 2;
		*(uint32_t *)(irqbuf + 0x70) = 0;\t/* no seeded event */
		*(uint32_t *)irqbuf = CMD_IRQ;
		if (getenv("TA_STEP_ONE") && irqsize > 0x4ff9c + 4)
			*(uint32_t *)(irqbuf + 0x4ff9c) = 1;
		ta_invoke(req, irqbuf, irqsize);
		st = *(uint32_t *)req;'''

NEW_POLL = '''		*(volatile uint32_t *)(uintptr_t)0x982790UL = 2;
		if (stock_irq_prep(irqbuf, irqsize)) {
			ta_invoke(req, irqbuf, SZ_IRQ_BUF);
			st = *(uint32_t *)req;
			irq_dump("poll", irqbuf, st);
		} else {
			*(uint32_t *)(irqbuf + 0x70) = 0;\t/* no seeded event */
			*(uint32_t *)irqbuf = CMD_IRQ;
			if (getenv("TA_STEP_ONE") && irqsize > 0x4ff9c + 4)
				*(uint32_t *)(irqbuf + 0x4ff9c) = 1;
			ta_invoke(req, irqbuf, irqsize);
			st = *(uint32_t *)req;
		}'''

OLD_UP = '''	*(volatile uint32_t *)(uintptr_t)0x982790UL = 2;
	*(uint32_t *)(irqbuf + 0x70) = 0x4;
	*(uint32_t *)(irqbuf + 0x74) = 0;
	*(uint32_t *)irqbuf = CMD_IRQ;
	ta_invoke(req, irqbuf, irqsize);'''

NEW_UP = '''	*(volatile uint32_t *)(uintptr_t)0x982790UL = 2;
	if (stock_irq_prep(irqbuf, irqsize)) {
		*(uint32_t *)(irqbuf + 0x70) = 0x4;
		ta_invoke(req, irqbuf, SZ_IRQ_BUF);
	} else {
		*(uint32_t *)(irqbuf + 0x70) = 0x4;
		*(uint32_t *)(irqbuf + 0x74) = 0;
		*(uint32_t *)irqbuf = CMD_IRQ;
		ta_invoke(req, irqbuf, irqsize);
	}'''

anchor = "static int chip_finger_poll(uint8_t *req, uint8_t *irqbuf, size_t irqsize,"
if anchor not in src:
    sys.exit("anchor for helper not found")
src = src.replace(anchor, HELPER.strip("\n") + "\n\n" + anchor, 1)

for old, new, name in ((OLD_POLL, NEW_POLL, "poll"), (OLD_UP, NEW_UP, "up")):
    if src.count(old) != 1:
        sys.exit("anchor %s matched %d times" % (name, src.count(old)))
    src = src.replace(old, new, 1)

open(P, "w", encoding="utf-8").write(src)
print("patched v11 irq path")
