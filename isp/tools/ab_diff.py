#!/usr/bin/env python3
"""ab_diff.py — Compare good vs bad boot logs from boot_ab.sh output.
Usage: python3 ab_diff.py /root/ab_result.log <dmesg_good> <dmesg_bad>
Or:    python3 ab_diff.py --dirs  (auto-find ab_*_{good,bad} dirs on device)

Reads dmesg logs and extracts key metrics for comparison:
- PLL status (RUBENS-PLL lines)
- IOMMU fault/map counts
- Sensor register values
- SOF/TG counters
- Frame completion stats (irq_type distribution)
- FBC register states
- DMA error patterns
"""
import re, sys, os
from collections import Counter

def parse_dmesg(path):
    """Extract key metrics from a dmesg log."""
    m = {}
    m['pll'] = []
    m['irq_types'] = Counter()
    m['qd'] = []
    m['fbcfix'] = 0
    m['iommu_faults'] = []
    m['iommu_maps'] = 0
    m['tg'] = []
    m['errors'] = []
    m['sof_count'] = 0
    m['fdone_count'] = 0

    with open(path) as f:
        for line in f:
            line = line.strip()
            # PLL dumps
            if 'RUBENS-PLL' in line:
                m['pll'].append(line)
            # irq_type distribution
            it = re.search(r'irq_type (\d+)', line)
            if it:
                m['irq_types'][int(it.group(1))] += 1
                if int(it.group(1)) in (8, 9):
                    m['fdone_count'] += 1
                if int(it.group(1)) in (1, 2, 3):
                    m['sof_count'] += 1
            # QD stats
            if 'RUBENS-QD' in line:
                m['qd'].append(line)
            # FBC fix
            if 'K50-FBCFIX' in line:
                m['fbcfix'] += 1
            # IOMMU
            if 'iommu' in line.lower() and 'fault' in line.lower():
                m['iommu_faults'].append(line)
            if 'iommu' in line.lower() and 'map' in line.lower():
                m['iommu_maps'] += 1
            # TG status
            if 'RUBENS-TG' in line or 'RUBENS-TGSTART' in line:
                m['tg'].append(line)
            # Errors
            if 'error' in line.lower() or 'fail' in line.lower() or 'oops' in line.lower():
                m['errors'].append(line[:120])

    return m

def compare(good_path, bad_path):
    """Compare two dmesg logs and print differences."""
    g = parse_dmesg(good_path)
    b = parse_dmesg(bad_path)

    print("=" * 60)
    print("GOOD vs BAD BOOT COMPARISON")
    print("=" * 60)

    # IRQ types
    print(f"\n--- IRQ TYPE DISTRIBUTION ---")
    all_types = sorted(set(list(g['irq_types'].keys()) + list(b['irq_types'].keys())))
    print(f"{'type':>6} {'good':>8} {'bad':>8}")
    for t in all_types:
        gn = g['irq_types'].get(t, 0)
        bn = b['irq_types'].get(t, 0)
        marker = " <<<" if gn != bn else ""
        print(f"{t:>6} {gn:>8} {bn:>8}{marker}")

    # PLL
    print(f"\n--- PLL STATUS ---")
    if g['pll']:
        print("GOOD boot PLL:")
        for l in g['pll'][:8]: print(f"  {l}")
    else:
        print("GOOD boot: no PLL dump")
    if b['pll']:
        print("BAD boot PLL:")
        for l in b['pll'][:8]: print(f"  {l}")
    else:
        print("BAD boot: no PLL dump")

    # QD last line
    print(f"\n--- LAST QD ---")
    if g['qd']: print(f"GOOD: {g['qd'][-1][-100:]}")
    if b['qd']: print(f"BAD:  {b['qd'][-1][-100:]}")

    # FBCFIX
    print(f"\n--- FBCFIX COUNTS ---")
    print(f"GOOD: {g['fbcfix']}  BAD: {b['fbcfix']}")

    # IOMMU
    print(f"\n--- IOMMU ---")
    print(f"GOOD: {len(g['iommu_faults'])} faults, {g['iommu_maps']} maps")
    print(f"BAD:  {len(b['iommu_faults'])} faults, {b['iommu_maps']} maps")
    if g['iommu_faults'] != b['iommu_faults']:
        print("  DIFFERENT fault patterns!")
        for l in b['iommu_faults'][:3]:
            print(f"  BAD: {l[:100]}")

    # Errors
    print(f"\n--- ERRORS (unique) ---")
    g_errs = set(l[:80] for l in g['errors'])
    b_errs = set(l[:80] for l in b['errors'])
    only_bad = b_errs - g_errs
    if only_bad:
        print(f"Only in BAD boot ({len(only_bad)}):")
        for e in list(only_bad)[:5]:
            print(f"  {e}")
    else:
        print("No unique errors in BAD boot")

    print(f"\n--- SUMMARY ---")
    print(f"IRQ types differ: {g['irq_types'] != b['irq_types']}")
    print(f"PLL dump present: good={bool(g['pll'])} bad={bool(b['pll'])}")
    print(f"FBC fix differ: {g['fbcfix'] != b['fbcfix']}")

if __name__ == '__main__':
    if len(sys.argv) == 3:
        compare(sys.argv[1], sys.argv[2])
    else:
        print("Usage: ab_diff.py <good_dmesg> <bad_dmesg>")
        sys.exit(1)
