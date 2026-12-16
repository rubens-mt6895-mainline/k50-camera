import sys
src = 'refs/goodixfp.ta'
dst = 'out/goodixfp_ta_idfix.ta'
data = bytearray(open(src, 'rb').read())
# file offset = vaddr - 0x400000 for this TA image
def off(v): return v - 0x400000
o = off(0x45004c)
old = data[o:o+4]
print('old @0x45004c:', old.hex())
assert old == bytes.fromhex('81070054'), 'unexpected instruction'
data[o:o+4] = bytes.fromhex('1f2003d5')  # nop  (was b.ne <error path>)
open(dst, 'wb').write(data)
print('wrote', dst)
