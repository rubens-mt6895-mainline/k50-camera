#!/usr/bin/env python3
"""Summarise every kmsg log into one table row.
Columns: composes (RUBENS-KCQ compose count), first/steady desc_size+descs,
distinct IMGO bases seen in CQ content, heartbeat count, hardware IMGO readback
distinct count (newer build), FRAME_DONE count, final QD counters.
Usage: boot_stats.py [glob] [--md]"""
import re, sys, glob, os

def one(path):
    try: txt = open(path, errors='replace').read()
    except Exception: return None
    comp = re.findall(r'RUBENS-KCQ compose:.*?desc_size=(\d+) descs=(\d+)', txt)
    first = comp[0] if comp else ('-','-')
    steady = comp[-1] if comp else ('-','-')
    bases = re.findall(r'RUBENS-KCQ compose: imgo=(0x[0-9a-f]+)', txt)
    qd = re.findall(r'RUBENS-QD[^\n]*', txt)
    hb_imgo = [x for line in qd for x in re.findall(r'imgo=(0x[0-9a-f]+)', line)]
    last = qd[-1] if qd else ''
    def g(k):
        m = re.search(k + r'=(\d+)', last); return m.group(1) if m else '-'
    n9 = len(re.findall(r'irq_type[ :=]+9', txt))
    n2 = len(re.findall(r'irq_type[ :=]+2', txt))
    fd = re.findall(r'RUBENS-FD camsys_frame_done seq=(\d+)', txt)
    tag = os.path.basename(path)
    tag = tag[5:-4] if tag.startswith('kmsg_') else tag
    return dict(tag=tag, comp=len(comp), fds='%s/%s' % first, sds='%s/%s' % steady,
                bases=len(set(bases)), hb=len(qd), hbimgo=len(set(hb_imgo)),
                fd0=len(fd), fd=g('fdone'), cqfin=g('cqfin'), deqm=g('deqm'), n9=n9, n2=n2)

files = sorted(glob.glob('logs/kmsg_*.log'))
rows = [r for r in (one(f) for f in files) if r]
md = '--md' in sys.argv
if md:
    print('| tag | comp | first dsz/d | steady dsz/d | imgo bases | hb | hb imgo | FD lines | fdone | cqfin | deqm | n9 | n2 |')
    print('|---|---|---|---|---|---|---|---|---|---|---|---|---|')
    for r in rows:
        print('| {tag} | {comp} | {fds} | {sds} | {bases} | {hb} | {hbimgo} | {fd0} | {fd} | {cqfin} | {deqm} | {n9} | {n2} |'.format(**r))
else:
    hdr = ('tag','comp','dsz/d#1','dsz/d*','bases','hb','hbimgo','FD','fdone','cqfin','deqm','n9','n2')
    print('%-26s %4s %9s %9s %5s %4s %6s %4s %6s %6s %6s %5s %5s' % hdr)
    for r in rows:
        print('%-26s %4d %9s %9s %5d %4d %6d %4d %6s %6s %6s %5d %5d' % (
            r['tag'], r['comp'], r['fds'], r['sds'], r['bases'], r['hb'], r['hbimgo'],
            r['fd0'], r['fd'], r['cqfin'], r['deqm'], r['n9'], r['n2']))
