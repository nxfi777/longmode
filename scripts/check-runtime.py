#!/usr/bin/env python3
"""Does everything in a runtime folder work on this macOS?   check-runtime.py RUNTIME MACOS_VERSION
Every library has to load, every program has to start, and no ready-made Metal shader may be for a newer macOS: nothing reports that when the library loads."""
import ctypes
import os
import struct
import subprocess
import sys
from pathlib import Path

runtime, macos = Path(sys.argv[1]).resolve(), sys.argv[2]
have = tuple(map(int, (macos + ".0").split(".")[:2]))
bad = []
for lib in sorted((runtime / "lib").glob("*.dylib")):
    try:
        ctypes.CDLL(str(lib))
    except OSError as e:
        bad.append(f"{lib.name} doesn't load: {str(e).splitlines()[0][:300]}")
for program in ("bin/qemu-img", "libexec/swtpm", "libexec/virgl_render_server"):
    r = subprocess.run([runtime / program, "--version"], stdin=subprocess.DEVNULL, capture_output=True, text=True, errors="replace")
    if r.returncode < 0:  # stopped by the system before it could say a word
        bad.append(f"{program} doesn't start: {r.stderr.strip()[:300]}")
for folder, _, names in os.walk(runtime):
    for path in (Path(folder) / n for n in names):
        if path.is_symlink() or path.suffix == ".iso":
            continue
        data = path.read_bytes()
        at = data.find(b"MTLB")
        while at >= 0:  # a shader library: at 11 the system it is for, its version and the library's size
            if at + 24 <= len(data):
                system, major, minor, size = struct.unpack_from("<BHHQ", data, at + 11)
                if system == 0x81 and 24 < size <= len(data) - at and (major, minor) > have:
                    bad.append(f"{path.name} has shaders for macOS {major}.{minor}")
            at = data.find(b"MTLB", at + 4)
print("\n".join(dict.fromkeys(bad)) or "All libraries and programs work on this macOS.")
sys.exit(bool(bad))
