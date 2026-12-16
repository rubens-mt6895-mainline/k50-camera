import struct, sys, shutil, hashlib

src = sys.argv[1]
dst = sys.argv[2]
shutil.copyfile(src, dst)

with open(dst, "r+b") as f:
    data = bytearray(f.read())
    off = 0x42b3a0 - 0x400000
    old = bytes(data[off:off+8])
    new = struct.pack("<II", 0x52800000, 0xd65f03c0)
    data[off:off+8] = new
    f.seek(0); f.write(data)
    print("patched @0x%x: %s -> %s" % (off, old.hex(), new.hex()))

b = open(dst,'rb').read()
print("size=%d md5=%s" % (len(b), hashlib.md5(b).hexdigest()))
