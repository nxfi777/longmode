#!/usr/bin/env python3
"""bootreads/after_stop.py [TIMES 8] [READERS 8]: how much the read-ahead still brings in after its drive was taken away, on a drive that READERS threads keep busy.
Each of the three threads may finish the read it is in (256 KB = 16 pages) and nothing more, however long that read takes. What comes in after our last thread has closed the file is macOS' own reading ahead."""

import ctypes, fcntl, os, pathlib, random, shutil, socket, struct, subprocess, sys, tempfile, threading, time

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[1] / "common"))
from paths import qemu

QEMU = str(qemu())
TIMES = int(sys.argv[1]) if len(sys.argv) > 1 else 8
READERS = int(sys.argv[2]) if len(sys.argv) > 2 else 8
MAGIC = 0x3230534452544256
MB = 1 << 20
libc = ctypes.CDLL(None, use_errno=True)
libc.mmap.restype = ctypes.c_void_p
libc.mmap.argtypes = [ctypes.c_void_p, ctypes.c_size_t, ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_longlong]
for f in ("mincore", "munmap", "msync"):
    getattr(libc, f).argtypes = [ctypes.c_void_p, ctypes.c_size_t] + {"mincore": [ctypes.c_char_p], "msync": [ctypes.c_int]}.get(f, [])
work = tempfile.mkdtemp(prefix="bootreads-", dir=os.environ.get("TMP_ON"))
going = True
bad = 0


def cached(path, drop=False):
    size = os.path.getsize(path)
    fd = os.open(path, os.O_RDONLY)
    m = libc.mmap(None, size, 1, 1, fd, 0)
    v = ctypes.create_string_buffer(size // 16384)
    if drop:
        libc.msync(m, size, 2)
    libc.mincore(m, size, v)
    libc.munmap(m, size)
    os.close(fd)
    return sum(b & 1 for b in v.raw[: size // 16384])


def files(pid):  # how many files the process has open
    b = ctypes.create_string_buffer(8 * 512)
    n = libc.proc_pidinfo(pid, 1, ctypes.c_uint64(0), b, len(b))
    return sum(1 for i in range(n // 8) if struct.unpack_from("<iI", b, i * 8)[1] == 1)


def busy(path):
    fd = os.open(path, os.O_RDONLY)
    fcntl.fcntl(fd, 48, 1)
    rng = random.Random()  # F_NOCACHE: from the drive each time
    while going:
        os.pread(fd, MB, rng.randrange(255) * MB)
    os.close(fd)


try:
    os.makedirs(work + "/m/Disks")
    os.makedirs(work + "/m/State")
    f = work + "/m/Disks/d.img"
    other = work + "/other"
    for p, mb in ((f, 512), (other, 256)):
        with open(p, "wb") as o:
            for i in range(mb):
                o.write(os.urandom(4096) * 256)
            o.flush()
            os.fsync(o.fileno())
    readers = [threading.Thread(target=busy, args=(other,)) for _ in range(READERS)]
    for r in readers:
        r.start()
    for i in range(TIMES):
        with open(work + "/m/State/d.img.boot-reads", "wb") as o:
            o.write(struct.pack("<3Q", MAGIC, 1, 1) + struct.pack("<2Q", 0, 512 * MB))
        cached(f, True)
        sock = f"/tmp/as{os.getpid()}.{i}"
        p = subprocess.Popen(
            [
                QEMU,
                "-M",
                "none",
                "-nodefaults",
                "-nographic",
                "-monitor",
                f"unix:{sock},server=on,wait=off",
                "-drive",
                f"if=none,id=d,format=raw,file={f}",
            ],
            stdin=subprocess.DEVNULL,
            stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL,
        )
        c = socket.socket(socket.AF_UNIX)
        t = time.monotonic()
        while c.connect_ex(sock) and time.monotonic() - t < 60:
            c.close()
            c = socket.socket(socket.AF_UNIX)
            time.sleep(0.01)
        while cached(f) < 500 and time.monotonic() - t < 30:
            time.sleep(0.003)
        had = files(p.pid)
        c.sendall(b"drive_del d\n")
        t0 = time.monotonic()
        c.settimeout(20)
        got = b""
        while got.count(b"(qemu)") < 2:
            got += c.recv(4096)  # the answer: the drive is closed
        closed = time.monotonic() - t0
        n0 = last = cached(f)
        when = 0.0
        own = None
        gone = 0
        while time.monotonic() - t0 < 4:
            left = files(p.pid)
            n = cached(f)
            if n != last:
                last = n
                when = time.monotonic() - t0
            if own is None and left <= had - 2:
                own = time.monotonic() - t0
                gone = n  # both of its handles are closed: no thread of ours is left
            time.sleep(0.004)
        ok = own is not None and gone - n0 <= 3 * 16
        bad += not ok
        print(
            f"{'ok  ' if ok else 'FAIL'} answered after {closed * 1000:6.1f} ms with {n0} of 32768 pages; {gone - n0} more until our last thread had closed the file, {-1 if own is None else own * 1000:.0f} ms after the word; {last - gone} after that, the last at {when * 1000:.0f} ms",
            flush=True,
        )
        c.sendall(b"quit\n")
        p.wait(30)
        c.close()
        os.path.exists(sock) and os.remove(sock)
finally:
    going = False
    [r.join() for r in readers]
    shutil.rmtree(work)
print("PASS" if not bad else "FAIL")
sys.exit(bool(bad))
