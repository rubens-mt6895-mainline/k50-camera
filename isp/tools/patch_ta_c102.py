import sys
src = r'out/goodixfp_ta_c35.ta'
dst = r'out/goodixfp_ta_c102.ta'
data = bytearray(open(src, 'rb').read())
off = 0x198fc
old = data[off:off+4]
new = bytes.fromhex('cf0cc0f2')   # 0xF2C00CCF = movk x15, #0x66, lsl #32  (col = 102)
print('old', old.hex(), 'new', new.hex())
assert old == bytes.fromhex('6f04c0f2'), 'unexpected bytes'
data[off:off+4] = new
open(dst, 'wb').write(data)
print('wrote', dst)
