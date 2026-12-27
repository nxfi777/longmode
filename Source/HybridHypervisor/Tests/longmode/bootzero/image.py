"""image.py START.o PROGRAM(Mach-O, linked at 0x101000) OUT: one flat multiboot image for 1 MB."""

import struct, sys


def macho(b):
    (n,) = struct.unpack_from("<I", b, 16)
    at = 32
    segs, entry, sects = [], None, []
    for _ in range(n):
        cmd, size = struct.unpack_from("<II", b, at)
        if cmd == 0x19:
            va, vs, off, fs = struct.unpack_from("<QQQQ", b, at + 24)
            (k,) = struct.unpack_from("<I", b, at + 64)
            segs.append((va, vs, b[off : off + fs]))
            for i in range(k):
                a, s, o = struct.unpack_from("<QQI", b, at + 72 + 80 * i + 32)
                sects.append(b[o : o + s])
        if cmd == 0x5:
            (entry,) = struct.unpack_from("<Q", b, at + 16 + 16 * 8)
        at += size
    return segs, entry, sects


start = bytearray(macho(open(sys.argv[1], "rb").read())[2][0])
segs, entry, _ = macho(open(sys.argv[2], "rb").read())
end = max(va + len(d) for va, vs, d in segs)
bss = max(va + vs for va, vs, d in segs)
struct.pack_into("<I", start, 8, -(0x1BADB002 + 0x10002) & 0xFFFFFFFF)
struct.pack_into("<II", start, 20, end, bss)
i = start.index(struct.pack("<I", 0x12345678))
struct.pack_into("<I", start, i, entry)
assert len(start) < 0x1000
out = bytearray(end - 0x100000)
out[: len(start)] = start
for va, vs, d in segs:
    out[va - 0x100000 : va - 0x100000 + len(d)] = d
open(sys.argv[3], "wb").write(out)
