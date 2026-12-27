"""image.py START.o KERNEL(Mach-O preload image, high half) MEGABYTES OUT: one flat multiboot image for 1 MB that starts the kernel the way engine-run does."""

import struct, sys


def macho(b):
    (n,) = struct.unpack_from("<I", b, 16)
    at = 32
    segs, entry, sects = [], None, []
    for _ in range(n):
        cmd, size = struct.unpack_from("<II", b, at)
        if cmd == 0x19:
            name = b[at + 8 : at + 24].rstrip(b"\0")
            va, vs, off, fs = struct.unpack_from("<QQQQ", b, at + 24)
            (k,) = struct.unpack_from("<I", b, at + 64)
            segs.append((name, va, vs, b[off : off + fs]))
            for i in range(k):
                a, s, o = struct.unpack_from("<QQI", b, at + 72 + 80 * i + 32)
                sects.append(b[o : o + s])
        if cmd == 0x5:
            (entry,) = struct.unpack_from("<Q", b, at + 16 + 16 * 8)
        at += size
    return segs, entry, sects


start = bytearray(macho(open(sys.argv[1], "rb").read())[2][0])
segs, entry, _ = macho(open(sys.argv[2], "rb").read())
ram = int(sys.argv[3]) << 20
for what, value in ((0x1122334455667788, ram), (0x1234567812345678, entry)):
    start = start.replace(struct.pack("<Q", what), struct.pack("<Q", value))
assert len(start) < 0x1000
mem = {}  # physical page -> bytes


def page(pa):
    return mem.setdefault(pa, bytearray(4096))


struct.pack_into("<QQQHI", page(0x101000), 0, 0, 0x00AF9A000000FFFF, 0x00CF92000000FFFF, 23, 0x101000)
nxt = 0x102000


def frame():
    global nxt
    nxt += 4096
    page(nxt - 4096)
    return nxt - 4096


root = frame()


def put(t, i, v):
    struct.pack_into("<Q", page(t), i * 8, v)


def get(t, i):
    return struct.unpack_from("<Q", page(t), i * 8)[0]


def table(va, last):
    t = root
    for level in (3, 2, 1):
        if level == last:
            return t
        i = va >> (12 + 9 * level) & 511
        if not get(t, i) & 1:
            put(t, i, frame() | 3)
        t = get(t, i) & ~0xFFF
    return t


put(table(0, 1), 0, 0x83)  # the first 2 MB one to one, for the way here
for g in range((ram + (1 << 30) - 1) >> 30):
    put(table(0xFFFF880000000000, 2), g, g << 30 | 0x83)
at = 2 << 20
for name, va, size, data in segs:
    if name == b"__LINKEDIT":
        continue
    for o in range(0, size, 4096):
        put(table(va + o, 0), va + o >> 12 & 511, at | 3)
        page(at)[:] = data[o : o + 4096].ljust(4096, b"\0")
        at += 4096
end = max(mem) + 4096
struct.pack_into("<I", start, 8, -(0x1BADB002 + 0x10002) & 0xFFFFFFFF)
struct.pack_into("<II", start, 20, end, end)
out = bytearray(end - 0x100000)
out[: len(start)] = start
for pa, d in mem.items():
    out[pa - 0x100000 : pa - 0x100000 + 4096] = d
open(sys.argv[4], "wb").write(out)
