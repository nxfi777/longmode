#!/usr/bin/env python3
"""Does the file driver read what is in the file, whichever way it takes (a copy from macOS' cache, or a thread of the pool)? diskread/run.py [SEED 1] [ROUNDS 40]
A model in memory is written, extended, cut, punched and read back through qemu-io: random places and lengths down to a byte (raw) or a sector (qcow2), several requests at a time, over the end of the file, across holes,
with the data in the cache, not in it (msync) and partly in it, and after another process changed the file. Everything read is compared byte by byte; beyond the end the answer has to be the one the old way (VAG_READ_CACHED=0) gives.
The new way counts how often it was taken (VAG_READ_COUNT=1): a run where it never or always was is a failure of the test."""

import ctypes, ctypes.util, mmap, os, pathlib, random, re, subprocess, sys, tempfile

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[1] / "common"))
from paths import qemu

Q, IMG = str(qemu("qemu-io")), str(qemu("qemu-img"))
seed, rounds = int(sys.argv[1]) if len(sys.argv) > 1 else 1, int(sys.argv[2]) if len(sys.argv) > 2 else 40
R = random.Random(seed)
D = tempfile.mkdtemp(prefix="diskread-", dir=os.environ.get("TMP_ON"))
libc = ctypes.CDLL(None, use_errno=True)
bad = 0
took = [0, 0]
checked = 0
libc.mmap.restype = ctypes.c_void_p
libc.mmap.argtypes = [ctypes.c_void_p, ctypes.c_size_t, ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_longlong]
libc.msync.argtypes = [ctypes.c_void_p, ctypes.c_size_t, ctypes.c_int]
libc.munmap.argtypes = [ctypes.c_void_p, ctypes.c_size_t]


def drop(path, at=0, n=None):  # out of macOS' cache (written to the disk first)
    fd = os.open(path, os.O_RDWR)
    os.fsync(fd)
    size = os.fstat(fd).st_size
    at &= ~16383
    n = (min(size, at + n) if n else size) - at
    if n > 0:
        p = libc.mmap(None, n, 1, 1, fd, at)
        libc.msync(p, n, 2)
        libc.munmap(p, n)
    os.close(fd)


def io(path, fmt, cmds, old=False):
    a = [Q, "-f", fmt]
    for c in cmds:
        a += ["-c", c]
    r = subprocess.run(
        a + [path],
        capture_output=True,
        text=True,
        timeout=120,
        env={**os.environ, "VAG_READ_COUNT": "1", **({"VAG_READ_CACHED": "0"} if old else {})},
    )
    for m in re.finditer(r"reads: (\d+) at once, (\d+) by the pool", r.stderr):
        took[0] += int(m[1])
        took[1] += int(m[2])
    return r


def data(n):
    return bytes([R.randrange(1, 255)]) * n if R.random() < 0.5 else R.randbytes(n)


def run(fmt):
    global bad, checked
    size = (
        R.choice([0, 1, 511, 4096, 16384, 65537, 1 << 20, (3 << 20) + 777, 8 << 20])
        if fmt == "raw"
        else R.choice([1 << 20, (3 << 20) + 512, 16 << 20])
    )
    path = f"{D}/f.{fmt}"
    unit = 1 if fmt == "raw" else 512
    if fmt == "raw":
        model = bytearray(R.randbytes(size))
        open(path, "wb").write(model)
    else:
        subprocess.run([IMG, "create", "-q", "-f", "qcow2", path, str(size)], check=True)
        model = bytearray(size)
    for _ in range(6):
        if fmt == "raw":
            k = R.random()
            if k < 0.35 and len(model):
                at = R.randrange(len(model))
                b = data(min(R.choice([1, 100, 4096, 70000]), len(model) - at))
                model[at : at + len(b)] = b
                fd = os.open(path, os.O_RDWR)
                os.pwrite(fd, b, at)
                os.close(fd)
            elif k < 0.5:
                n = len(model) + R.choice([1, 5000, 16384, 100000])
                model.extend(bytes(n - len(model)))
                os.truncate(path, n)
            elif k < 0.6 and len(model):
                n = R.randrange(len(model))
                del model[n:]
                os.truncate(path, n)
        k = R.random()
        if k < 0.35:
            drop(path)
        elif k < 0.6 and len(model):
            drop(path, R.randrange(os.path.getsize(path) or 1), R.choice([1, 40000, 1 << 20]))
        cmds, want = [], []
        busy = []
        for _ in range(R.choice([1, 3, 12, 40])):
            if not len(model):
                break
            n = R.choice([1, 2, 511, 512, 513, 4096, 4097, 16384, 16385, 65536, 262143, 262144, 262145, 400000, 1 << 20])
            n = max(unit, n // unit * unit)
            at = R.choice([0, R.randrange(len(model)), max(0, len(model) - n), R.randrange(len(model)) & ~4095]) // unit * unit
            n = min(n, len(model) - at) // unit * unit
            if n <= 0:
                continue
            if R.random() < 0.25 and not any(
                x < at + n and at < y for x, y in busy
            ):  # a write of one byte value, waited for before the reads that follow
                p = R.randrange(1, 255)
                cmds.append(f"write -q -P {p} {at} {n}")
                model[at : at + n] = bytes([p]) * n
                busy = []
                want.append(None)
            elif fmt == "qcow2" and R.random() < 0.1:
                a2, n2 = at & ~65535, max(65536, n & ~65535)
                n2 = min(n2, len(model) - a2)
                cmds.append(f"write -q -z {a2} {n2}")
                model[a2 : a2 + n2] = bytes(n2)
                want.append(None)
            else:
                cmds.append(f"read -v {at} {n}" if n <= 20000 else f"read -v {at} {n}")
                want.append((at, bytes(model[at : at + n])))
        if not cmds:
            continue
        r = io(path, fmt, cmds)
        parts = re.split(r"read \d+/\d+ bytes at offset \d+\n[^\n]*\n", r.stdout)
        got = []
        for part in parts:
            h = re.findall(r"^[0-9a-f]+:  ((?:[0-9a-f]{2} )+)", part, re.M)
            got.append(bytes.fromhex("".join(h)))
        reads = [w for w in want if w]
        got = [g for g in got if g]
        if r.returncode or len(got) != len(reads):
            bad += 1
            print("FAIL", fmt, "answers", len(got), "of", len(reads), (r.stderr or r.stdout)[-300:])
            continue
        for (at, w), g in zip(reads, got):
            checked += 1
            if g != w:
                bad += 1
                i = next(i for i in range(min(len(g), len(w))) if g[i] != w[i]) if g[: len(w)] != w[: len(g)] else min(len(g), len(w))
                print(
                    f"FAIL {fmt}: read of {len(w)} at {at}: byte {i} is {g[i : i + 4].hex()}, not {w[i : i + 4].hex()} (file {len(model)})"
                )
        if fmt == "raw":  # beyond the end: the same answer as before
            c = [f"read {len(model)} 512", f"read {max(0, len(model) - 100)} 4096", f"read {len(model) + 100000} 1"]
            clean = lambda t: re.sub(r"[\d.]+ (?:KiB|MiB|bytes|EiB|GiB|TiB|sec|ops).*", "", t)
            a, b = io(path, fmt, c), io(path, fmt, c, True)
            if (a.returncode, clean(a.stdout)) != (b.returncode, clean(b.stdout)):
                bad += 1
                print("FAIL other answer beyond the end:", a.stdout[-200:], b.stdout[-200:])


for i in range(rounds):
    for fmt in ("raw", "qcow2"):
        run(fmt)
    if bad > 10:
        break
subprocess.run(["rm", "-rf", D])
fine = not bad and (took[0] > 50 and took[1] > 50 or os.environ.get("VAG_READ_CACHED") == "0")
print(f"{checked} reads compared; {took[0]} at once, {took[1]} by the pool; {bad} wrong")
print("PASS" if fine else "FAIL")
sys.exit(not fine)
