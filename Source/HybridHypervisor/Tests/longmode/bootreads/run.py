#!/usr/bin/env python3
"""bootreads/run.py [PART,PART...]: the list of what a machine reads while it starts (block/file-posix.c), at its edges.

The emulator itself runs without a machine (-M none) and with one drive whose every 64 KB hold a byte of their own; the reads come through its monitor
and are compared. Checked: what is noted and how it is put together (against a model), that it is written after 45 s or 65,536 requests and otherwise
not at all, that a slow start is noted for longer (up to 180 s: PART slow_limit, not run by itself), that the next start brings those ranges into memory, damaged and foreign lists (nothing of them is
fetched), places that can't be written, and an end, or the drive's removal, while it fetches."""

import ctypes, os, pathlib, random, shutil, socket, struct, subprocess, sys, tempfile, threading, time

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[1] / "common"))
from paths import qemu

QEMU = str(qemu())
parts = sys.argv[1].split(",") if len(sys.argv) > 1 else None
MAGIC = 0x3230534452544256
REGION = 65536
MB = 1 << 20
libc = ctypes.CDLL(None, use_errno=True)
libc.mmap.restype = ctypes.c_void_p
libc.mmap.argtypes = [ctypes.c_void_p, ctypes.c_size_t, ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_longlong]
for f in ("mincore", "munmap", "msync"):
    getattr(libc, f).argtypes = [ctypes.c_void_p, ctypes.c_size_t] + {"mincore": [ctypes.c_char_p], "msync": [ctypes.c_int]}.get(f, [])
work = tempfile.mkdtemp(prefix="bootreads-", dir=os.environ.get("TMP_ON"))
fails = []
checks = 0
byte = lambda i: (i * 37 + 11) & 0xFF


def check(ok, what):
    global checks
    checks += 1
    if not ok:
        fails.append(what)
        print("FAIL", what, flush=True)


def machine(name, mb):
    d = f"{work}/{name}"
    os.makedirs(d + "/Disks")
    os.makedirs(d + "/State")
    f = d + "/Disks/d.img"
    with open(f, "wb") as o:
        for i in range(mb * MB // REGION):
            o.write(bytes([byte(i)]) * REGION)
        o.flush()
        os.fsync(o.fileno())
    return d


def cached(path, drop=False):  # which 16 KB pages are in memory
    size = os.path.getsize(path)
    fd = os.open(path, os.O_RDONLY)
    m = libc.mmap(None, size, 1, 1, fd, 0)
    v = ctypes.create_string_buffer((size + 16383) // 16384)
    if drop:
        libc.msync(m, size, 2)
    libc.mincore(m, size, v)
    libc.munmap(m, size)
    os.close(fd)
    return [b & 1 for b in v.raw]


def opened(pid):  # the files a process has open
    fds = ctypes.create_string_buffer(8 * 4096)
    n = libc.proc_pidinfo(pid, 1, ctypes.c_uint64(0), fds, len(fds))
    paths = []
    for i in range(n // 8):
        fd, kind = struct.unpack_from("<iI", fds, i * 8)
        info = ctypes.create_string_buffer(1200)
        if kind == 1 and libc.proc_pidfdinfo(pid, fd, 2, info, len(info)) == len(info):
            paths.append(os.path.realpath(info.raw[176:].split(b"\0")[0].decode()))
    return paths


class Emulator:  # commands go through a socket; what they print goes to a file (QEMU makes its own console non-blocking, and what a full pipe can't take is lost)
    number = 0

    def __init__(self, d, extra="", env={}, wait=True):
        e = {k: v for k, v in os.environ.items() if not k.startswith("VAG_")}
        e.update(env)
        Emulator.number += 1
        self.sock = f"/tmp/br{os.getpid()}.{Emulator.number}"
        self.said = open(f"{work}/said{Emulator.number}", "w+b")
        self.p = subprocess.Popen(
            [
                QEMU,
                "-M",
                "none",
                "-nodefaults",
                "-nographic",
                "-monitor",
                f"unix:{self.sock},server=on,wait=off",
                "-drive",
                f"if=none,id=d,format=raw,file={d}/Disks/d.img{extra}",
            ],
            stdin=subprocess.DEVNULL,
            stdout=self.said,
            stderr=subprocess.STDOUT,
            env=e,
        )
        self.c = socket.socket(socket.AF_UNIX)
        t = time.monotonic()
        while self.c.connect_ex(self.sock) and time.monotonic() - t < 60 and self.p.poll() is None:
            self.c.close()
            self.c = socket.socket(socket.AF_UNIX)
            time.sleep(0.01)
        self.got = b""
        self.t = threading.Thread(target=self.take, daemon=True)
        self.t.start()
        while wait and b"(qemu)" not in self.got and time.monotonic() - t < 60 and self.p.poll() is None:
            time.sleep(0.005)
        self.t0 = time.monotonic()  # the drive was opened before this

    def take(self):
        while True:
            try:
                b = self.c.recv(1 << 16)
            except OSError:
                return
            if not b:
                return
            self.got = (self.got + b)[-1000:]

    def do(self, lines):
        self.c.sendall("".join(l + "\n" for l in lines).encode())

    def read(self, ranges):
        self.do(
            f'qemu-io d "read {o} {n}"' if o // REGION != (o + n - 1) // REGION else f'qemu-io d "read -P {byte(o // REGION)} {o} {n}"'
            for o, n in ranges
        )

    def answered(self, n):  # waits for the answers
        t = time.monotonic()
        while time.monotonic() - t < 200 and self.p.poll() is None and open(self.said.name, "rb").read().count(b" bytes at offset ") < n:
            time.sleep(0.3)

    def end(self, what, wait=60):
        t = time.monotonic()
        try:
            self.do(["quit"])
        except OSError:
            pass
        try:
            code = self.p.wait(wait)
        except subprocess.TimeoutExpired:
            self.p.kill()
            code = "did not end"
        self.took = time.monotonic() - t
        self.c.close()
        self.said.seek(0)
        text = self.said.read().decode(errors="replace")
        self.said.close()
        os.path.exists(self.sock) and os.remove(self.sock)
        check(code == 0, f"{what}: ended with {code}: {text[-300:]}")
        bad = [l for l in text.splitlines() if "failed" in l or "error" in l.lower()]
        check(not bad, f"{what}: {len(bad)} bad lines: {bad[:2]}")
        return text.count(" bytes at offset ")


def model(reads):
    out = []
    for i in range(0, len(reads), 2048):
        first = len(out)
        for o, n in sorted(reads[i : i + 2048], key=lambda r: r[0]):
            if len(out) > first and o <= out[-1][0] + out[-1][1] + 65536:
                out[-1][1] = max(out[-1][1], o + n - out[-1][0])
            else:
                out.append([o, n])
    return [tuple(x) for x in out]


def parse(path, requests=None):
    b = open(path, "rb").read()
    m, n, r = struct.unpack_from("<QQQ", b)
    check(m == MAGIC and len(b) == 24 + 16 * n, f"{path}: head {m:x} {n} {r}, {len(b)} bytes")
    check(requests is None or r == requests, f"{path}: from {r} requests, not {requests}")
    return [struct.unpack_from("<QQ", b, 24 + 16 * i) for i in range(n)]


def write(path, ranges, magic=MAGIC, count=None, requests=0):
    open(path, "wb").write(
        struct.pack("<QQQ", magic, len(ranges) if count is None else count, requests) + b"".join(struct.pack("<QQ", *r) for r in ranges)
    )


def some(rng, mb, n):
    return [(o := rng.randrange(mb * MB // 512 - 256) * 512, rng.choice((512, 4096, 16384, 65536))) for _ in range(n)]


LIST = "/State/d.img.boot-reads"


def noted_by_time():  # and an end before the time leaves the old list alone
    d = machine("time", 32)
    rng = random.Random(1)
    r = some(rng, 32, 700)
    e = Emulator(d)
    e.read(r[:350])
    time.sleep(2)
    e.read(r[350:])
    time.sleep(44.5 - (time.monotonic() - e.t0))
    check(not os.path.exists(d + LIST), "written before the time")
    time.sleep(max(0, 45.2 - (time.monotonic() - e.t0)))
    e.read([(0, 512)])
    time.sleep(1)
    n = e.end("noted by time")
    check(n == 701, f"{n} of 701 reads answered")
    if not os.path.exists(d + LIST):
        return check(False, "no list after 45 s")
    check(parse(d + LIST, 700) == model(r), "the list after 45 s isn't what was read")
    before = open(d + LIST, "rb").read()
    check(not os.path.exists(d + LIST + ".new"), "the temporary file is still there")
    e = Emulator(d)
    e.read(some(rng, 32, 50))
    e.end("short run")
    check(open(d + LIST, "rb").read() == before, "a short run changed the list")


def noted_by_count():
    d = machine("count", 32)
    rng = random.Random(2)
    r = some(rng, 32, 65536)
    r[-2048:] = some(rng, 15, 2047) + [(31 * MB, 512)]
    over = [(23 * MB, 512)]  # the last request that counts, and the first that doesn't, lie where nothing else of their group does
    for attempt in range(
        4
    ):  # 65,536 requests through the monitor take most of the 45 s; on a busy Mac the time is over first, and then this says nothing
        open(d + LIST + ".new", "w").write("left over from a crash")
        e = Emulator(d)
        e.read(r)
        e.read(over)
        t = time.monotonic()
        while not os.path.exists(d + LIST) and time.monotonic() - t < 100:
            time.sleep(0.1)
        slow = time.monotonic() - e.t0 > 44
        time.sleep(0.5)
        e.read([(8192, 512)] * 3)
        n = e.end("noted by count", 200)
        check(n == 65540, f"{n} of 65540 reads answered")
        if not slow:
            break
        print("  too slow to see the rule for the number of requests, once more", flush=True)
        os.path.exists(d + LIST) and os.remove(d + LIST)
    if slow:
        check(False, "the Mac is too busy to see the rule for the number of requests")
    elif os.path.exists(d + LIST):
        check(parse(d + LIST, 65536) == model(r), "the list after 65,536 requests isn't what was read")
    else:
        check(False, "no list after 65,536 requests")
    # The same with nowhere to write it: the folder can't be written, or a folder has the name
    for what in ("closed", "folder"):
        os.remove(d + LIST) if os.path.isfile(d + LIST) else None
        if what == "closed":
            os.chmod(d + "/State", 0o500)
        else:
            os.mkdir(d + LIST)
            open(d + LIST + "/x", "w").write("x")
        e = Emulator(d)
        e.read(r)
        e.read([(4096, 512)] * 2)
        e.answered(65538)
        time.sleep(1)
        n = e.end(f"nowhere to write ({what})", 200)
        check(n == 65538, f"{what}: {n} of 65538 reads answered")
        os.chmod(d + "/State", 0o700)
        check(
            os.listdir(d + "/State") == ([] if what == "closed" else ["d.img.boot-reads"]),
            f"{what}: left behind {os.listdir(d + '/State')}",
        )


def slow_start():  # one that gets less far in 45 s than the last one is noted until it has as many requests, less an eighth; and the numbers of a damaged list do no harm
    d = machine("slow", 32)
    rng = random.Random(6)
    r = some(rng, 32, 1750)
    write(d + LIST, [(0, 512)], requests=2000)
    before = open(d + LIST, "rb").read()
    e = Emulator(d)
    e.read(r[:900])
    time.sleep(46 - (time.monotonic() - e.t0))
    e.read(r[900:1749])
    e.answered(1749)
    time.sleep(1)
    check(open(d + LIST, "rb").read() == before, "a slow start wrote its list before it had got as far as the last one")
    e.read(r[1749:] + [(20 * MB, 512)] * 2)
    e.answered(1752)
    time.sleep(1)
    n = e.end("slow start")
    check(n == 1752, f"{n} of 1752 reads answered")
    check(parse(d + LIST, 1750) == model(r), "a slow start's list isn't what it read until it had got as far as the last one")


def slow_limit():  # and 180 s at most, whatever the old list says
    d = machine("limit", 32)
    rng = random.Random(7)
    r = some(rng, 32, 600)
    write(d + LIST, [(0, 512)], requests=(1 << 64) - 1)
    before = open(d + LIST, "rb").read()
    e = Emulator(d)
    e.read(r[:300])
    time.sleep(100)
    e.read(r[300:])
    time.sleep(179 - (time.monotonic() - e.t0))
    check(open(d + LIST, "rb").read() == before, "written before the longest time was over")
    time.sleep(181 - (time.monotonic() - e.t0))
    e.read([(0, 512)] * 2)
    e.answered(602)
    time.sleep(1)
    e.end("longest time")
    check(parse(d + LIST, 600) == model(r), "the list after the longest time isn't what was read")


def off():
    d = machine("off", 4)
    rng = random.Random(3)
    for what, extra, env in (("switched off", "", {"VAG_BOOT_READS": "0"}), ("read only", ",readonly=on", {})):
        write(d + LIST, [(0, 4 * MB)])
        before = open(d + LIST, "rb").read()
        cached(d + "/Disks/d.img", True)
        e = Emulator(d, extra, env)
        time.sleep(1)
        check(sum(cached(d + "/Disks/d.img")) < 64, f"{what}: fetched all the same")
        e.read(some(rng, 4, 65537))
        e.end(what)
        check(open(d + LIST, "rb").read() == before, f"{what}: the list changed")
    shutil.rmtree(d + "/State")
    e = Emulator(d)
    e.read(some(rng, 4, 65537))
    e.end("no State folder")
    check(os.listdir(d) == ["Disks"], f"no State folder: {os.listdir(d)}")


def fetched():
    d = machine("fetch", 192)
    f = d + "/Disks/d.img"
    rng = random.Random(4)
    size = 192 * MB
    whole = [(o * REGION, REGION) for o in range(size // REGION)]

    def one(what, ranges, want, **k):
        write(d + LIST, ranges, **k)
        check(not any(cached(f, True)), f"{what}: the file is still in memory")
        e = Emulator(d)
        t = time.monotonic()
        missing = 1
        while want and missing and time.monotonic() - t < 25:
            time.sleep(0.05)
            v = cached(f)
            missing = sum(1 for o, n in want for p in range(o // 16384, (o + n - 1) // 16384 + 1) if not v[p])
        if want:
            check(not missing, f"{what}: {missing} pages not fetched")
        else:
            time.sleep(0.4)
            n = sum(cached(f))
            check(n < 64, f"{what}: {n} pages fetched all the same")
        some_reads = rng.sample(whole, 200)
        e.read(some_reads)
        n = e.end(what)
        check(n == 200, f"{what}: {n} of 200 reads answered")
        check(e.took < 40, f"{what}: took {e.took:.1f} s to end")

    good = [(o * MB, 300000) for o in rng.sample(range(190), 60)]
    one("good list", good, good)
    one("one piece of everything", [(0, size)], [(0, size)])
    one("up to the last byte", [(size - 1, 1), (size - 70000, 70000)], [(size - 70000, 70000)])
    one("nothing in it", [], None)
    bad = [
        ((1 << 64) - 1, 1),
        (1 << 63, 1 << 63),
        (0, (1 << 64) - 1),
        (size, 1),
        (size - 1, 2),
        (size + MB, 4096),
        ((1 << 64) - 4096, 8192),
        (12345, 0),
        (size, 0),
    ]
    mixed = good + bad
    rng.shuffle(mixed)
    one("absurd entries between good ones", mixed, good)
    one("only absurd entries", bad, None)
    one("wrong magic", good, None, magic=1)
    one("count too large", good, None, count=len(good) + 1)
    one("count too small", good, None, count=1)
    one("count absurd", good, None, count=(1 << 64) - 1)
    one("more than allowed", [(0, 512)] * 65537, None)
    for what, b in (
        ("empty file", b""),
        ("cut in the head", b"VBTR"),
        ("cut in the middle", open(d + LIST, "rb").read()[:4001]),
        ("noise", rng.randbytes(5000)),
    ):
        open(d + LIST, "wb").write(b)
        e = Emulator(d)
        e.read(rng.sample(whole, 100))
        check(e.end(what) == 100, f"{what}: reads missing")
    os.chmod(d + LIST, 0)
    e = Emulator(d)
    e.read(rng.sample(whole, 100))
    check(e.end("may not be read") == 100, "may not be read: reads missing")
    os.chmod(d + LIST, 0o600)


def together():  # reads while it fetches, an end while it fetches
    d = machine("both", 512)
    f = d + "/Disks/d.img"
    rng = random.Random(5)
    whole = [(o * REGION, REGION) for o in range(8192)]
    for i in range(3):
        write(d + LIST, [(0, 512 * MB)] if i else rng.sample(whole, 8192))
        cached(f, True)
        e = Emulator(d)
        r = rng.sample(whole, 3000)
        r = [(o + rng.randrange(8) * 4096, 4096) if rng.random() < 0.7 else (o, n) for o, n in r]
        e.read(r)
        n = e.end(f"reads while it fetches {i}")
        check(n == 3000, f"{n} of 3000 reads answered while it fetched")
    for i in range(6):
        cached(f, True)
        e = Emulator(d, wait=False)
        time.sleep(i * 0.05)
        e.end(f"end while it fetches {i}")
        left = 32768 - sum(cached(f))
        check(e.took < 10, f"end while it fetches: {e.took:.1f} s")
        print(f"  ended {e.took:.2f} s after the word, {left} of 32768 pages not fetched", flush=True)


def taken_away():  # the drive goes while it fetches: that ends, and the file is closed
    d = machine("away", 512)
    f = d + "/Disks/d.img"
    for i in range(3):
        write(d + LIST, [(0, 512 * MB)])
        cached(f, True)
        e = Emulator(d)
        t = time.monotonic()
        while sum(cached(f)) < 1000 and time.monotonic() - t < 20:
            time.sleep(0.005)
        e.do(["drive_del d"])
        time.sleep(0.6)
        n = sum(cached(f))
        time.sleep(0.8)
        m = sum(cached(f))
        check(n < 32768, f"taken away {i}: all of it was fetched before that")
        check(
            m - n <= 128, f"taken away {i}: {m - n} pages fetched afterwards"
        )  # (macOS reads up to 1 MB ahead by itself, even after the file was closed: after_stop.py tells the two apart)
        held = opened(e.p.pid).count(os.path.realpath(f))
        check(not held, f"taken away {i}: the file is still open {held} times")
        e.end(f"taken away {i}")


try:
    t0 = time.monotonic()

    def guarded(f):
        def g():
            try:
                f()
            except Exception as x:
                check(False, f"{f.__name__}: {type(x).__name__} {x}")

        return g

    jobs = [
        threading.Thread(target=guarded(f))
        for f in (noted_by_time, noted_by_count, slow_start, slow_limit, off, fetched, together, taken_away)
        if (f is not slow_limit if parts is None else f.__name__ in parts)
    ]
    for j in jobs:
        j.start()
    for j in jobs:
        j.join()
finally:
    shutil.rmtree(work, ignore_errors=True)
print(f"{checks} checks in {time.monotonic() - t0:.0f} s, {len(fails)} failed")
print("FAIL" if fails else "PASS")
sys.exit(bool(fails))
