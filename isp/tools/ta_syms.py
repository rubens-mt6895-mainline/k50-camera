#!/usr/bin/env python3
"""Map TA file offsets / VAs to ELF symbols, for the Goodix trustlet.

Usage: python ta_syms.py <ta_file> [va_or_fileoff:kind ...]
Prints LOAD segments, then for each address the enclosing symbol
(from .symtab / .dynsym, whichever is richer).
"""
import struct
import sys


def load(path):
    with open(path, 'rb') as f:
        return f.read()


def parse(buf):
    assert buf[:4] == b'\x7fELF', 'not an ELF'
    e_shoff, = struct.unpack_from('<Q', buf, 0x28)
    e_shentsize, e_shnum, e_shstrndx = struct.unpack_from('<HHH', buf, 0x3a)
    e_phoff, = struct.unpack_from('<Q', buf, 0x20)
    e_phentsize, e_phnum = struct.unpack_from('<HH', buf, 0x36)

    phdrs = []
    for i in range(e_phnum):
        off = e_phoff + i * e_phentsize
        p_type, p_flags, p_offset, p_vaddr, p_paddr, p_filesz, p_memsz, p_align = \
            struct.unpack_from('<IIQQQQQQ', buf, off)
        phdrs.append(dict(type=p_type, flags=p_flags, offset=p_offset,
                          vaddr=p_vaddr, filesz=p_filesz, memsz=p_memsz))

    secs = []
    for i in range(e_shnum):
        off = e_shoff + i * e_shentsize
        sh_name, sh_type, sh_flags, sh_addr, sh_offset, sh_size, sh_link, sh_info, \
            sh_addralign, sh_entsize = struct.unpack_from('<IIQQQQIIQQ', buf, off)
        secs.append(dict(name_off=sh_name, type=sh_type, addr=sh_addr,
                         offset=sh_offset, size=sh_size, link=sh_link,
                         entsize=sh_entsize))
    shstr = secs[e_shstrndx]
    base = shstr['offset']
    for s in secs:
        end = buf.index(b'\x00', base + s['name_off'])
        s['name'] = buf[base + s['name_off']:end].decode('utf-8', 'replace')
    return phdrs, secs


def symbols(buf, secs):
    """Return (addr,size,name) for FUNC/OBJECT symbols of every symtab found."""
    out = []
    for sec in secs:
        if sec['type'] != 2:  # SHT_SYMTAB
            continue
        if sec['entsize'] == 0:
            continue
        strtab = secs[sec['link']]
        n = sec['size'] // sec['entsize']
        for k in range(n):
            off = sec['offset'] + k * sec['entsize']
            st_name, st_info, st_other, st_shndx, st_value, st_size = \
                struct.unpack_from('<IBBHQQ', buf, off)
            if st_name == 0 or st_value == 0:
                continue
            nm_off = strtab['offset'] + st_name
            nm_end = buf.index(b'\x00', nm_off)
            nm = buf[nm_off:nm_end].decode('utf-8', 'replace')
            out.append((st_value, st_size, nm, sec['name'], st_shndx))
    return out


def off_to_va(phdrs, off):
    for p in phdrs:
        if p['type'] == 1 and p['offset'] <= off < p['offset'] + p['filesz']:
            return p['vaddr'] + (off - p['offset'])
    return None


def va_to_off(phdrs, va):
    for p in phdrs:
        if p['type'] == 1 and p['vaddr'] <= va < p['vaddr'] + p['filesz']:
            return p['offset'] + (va - p['vaddr'])
    return None


def enclosing(syms, va):
    best = None
    for addr, size, nm, sec, shndx in syms:
        if size and addr <= va < addr + size:
            if best is None or addr > best[0]:
                best = (addr, size, nm, sec, shndx)
    return best


def main():
    path = sys.argv[1]
    buf = load(path)
    phdrs, secs = parse(buf)
    print('== file: %s (%d bytes)' % (path, len(buf)))
    print('== LOAD segments (off -> vaddr, filesz/memsz):')
    for p in phdrs:
        if p['type'] == 1:
            print('   file %#010x size %#010x -> va %#010x memsz %#010x flags %d' %
                  (p['offset'], p['filesz'], p['vaddr'], p['memsz'], p['flags']))
    syms = symbols(buf, secs)
    print('== symbols: %d' % len(syms))
    # address queries: exxa (file offset) or vaxx (va), default va
    for arg in sys.argv[2:]:
        kind, val = arg[0], arg[1:]
        a = int(val, 16)
        if kind == 'e':
            off = a
            va = off_to_va(phdrs, off)
        else:
            va = a
            off = va_to_off(phdrs, va)
        enc = enclosing(syms, va) if va is not None else None
        print('-- %s %#x -> file %s va %s' %
              (kind, a, hex(off) if off is not None else '?',
               hex(va) if va is not None else '?'))
        if enc:
            print('   fn %s @%#x size %#x (%s, shndx %d)  +%#x' %
                  (enc[2], enc[0], enc[1], enc[3], enc[4], va - enc[0]))
        else:
            print('   (no enclosing symbol)')


if __name__ == '__main__':
    main()
