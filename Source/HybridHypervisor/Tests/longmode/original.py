#!/usr/bin/env python3
"""The tests that came with the original engine: original.py list | suite | NAME

suite is its run-all.sh. The rest are single files in Tests/ that nothing ran together before; list names those that can run by themselves.
Four of them need "brew install lld" and aren't in the list without it.
"""

import re, shutil, subprocess, sys, tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE / "common"))
from paths import PACKAGE, qemu

TESTS = HERE.parent

# In run-all.sh already
IN_SUITE = {"translation-lock.swift", "latency-ring.c", "x87-helper-census.c", "note-rescan-profile.c", "compat-segment-policy.c"}

# They need arguments, other programs or a setup of their own, and don't pass like this with the original engine either.
LEFT_OUT = {
    "test-aes-round-key-multiboot.py", "test-af-immediate-flags.py", "test-compile-input-census.py", "test-invalidation-census.py",
    "test-invalidation-profile.py", "test-mmu-observations.py", "test-page-rep.py", "test-retain-shared-dead.py", "test-shift-helper-census.py",
    "test-shr8-immediate.py", "test-sse-aligned-constants.py", "test-tcg-adaptive-quantum.py", "test-vcphevc-cl.py", "test-vcphevc-sar.py",
    "test-view-retirement.py", "monitor-code-fault.swift", "recent-terminal-signals.swift", "share-witness-markers.swift", "aes-round-key-exit.c",
    "af-immediate-flags.c", "recip-tables.c", "sse-aligned-constants.c", "test-legacy32.c", "test-x87-el0-trans.c", "show-translation.c",
}  # fmt: skip

# They link with LLVM's linker, which Xcode doesn't have: brew install lld
NEED_LLD = {"test-adx-shani-usdot.py", "test-ext-diff.py", "test-hvdbt-stale-tlb-irq.py", "test-modern-isa-diff.py"}

# The translator keeps its variables per thread now. A test that reads them gets this thread's from here.
OWN_THREAD = """#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "engine_abi.h"
#include "translator.h"
#include "tr_internal.h"
#undef main
TrWork *tr_work_here(void);
int test_main(int, char **);
int main(int n, char **a) { tr_w = tr_work_here(); return test_main(n, a); }
"""


def names():
    files = sorted(TESTS.glob("test-*.py")) + sorted(TESTS.glob("*.swift")) + sorted(TESTS.glob("*.c"))
    out = IN_SUITE | LEFT_OUT | (set() if shutil.which("ld.lld") else NEED_LLD)
    return [f.name for f in files if f.name not in out]


def do(*command):
    code = subprocess.run([str(c) for c in command], cwd=PACKAGE, stdin=subprocess.DEVNULL).returncode
    if code:
        sys.exit(code if code > 0 else 1)


def sign(program):
    do("codesign", "--force", "--sign", "-", "--entitlements", PACKAGE / "Engine.entitlements", program)


def suite():
    from check import KNOWN

    r = subprocess.run(["zsh", TESTS / "run-all.sh"], cwd=PACKAGE, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    said = r.stdout.decode(errors="replace")
    print(said)
    failed = set(re.findall(r"^FAIL (.*)$", said, re.M))
    passed = len(re.findall(r"^pass ", said, re.M))
    new = failed - KNOWN
    print(f"{passed} passed. {len(failed & KNOWN)} failed that fail with the original engine too. {len(new)} others failed: {sorted(new)}")
    sys.exit(bool(new) or passed < 50)


def one(name):
    file = TESTS / name
    text = file.read_text(errors="replace")
    include = ["-I", PACKAGE / "Sources/CEngine/include"]
    with tempfile.TemporaryDirectory(prefix="longmode-") as d:
        d = Path(d)
        if file.suffix == ".py":
            if name == "test-lookup-tail.py":
                do(sys.executable, file, d)
            elif "--emit-c" in text:
                do(sys.executable, file, "--emit-c", d / "t.c")
                do("clang", "-O2", "-std=gnu11", "-w", *include, d / "t.c", "-o", d / "t")
                do(d / "t")
            else:
                do(sys.executable, file, *(["--qemu", qemu()] if re.search(r"""["']--qemu["']""", text) else []))
            return
        engine = PACKAGE / ".build/release"
        if file.suffix == ".swift":
            modules = ["-I", engine / "Modules", "-Xcc", f"-fmodule-map-file={engine / 'CEngine.build/module.modulemap'}"]
            do("xcrun", "swiftc", "-O", "-target", "arm64-apple-macosx15.0", *modules, file, engine / "libEngine.a", "-lc++", "-framework", "Hypervisor", "-o", d / "t")
        else:
            compiler = Path(subprocess.check_output(["xcrun", "--find", "swiftc"], text=True).strip()).resolve()
            own = []
            if "tr_internal.h" in text and re.search(r"\btr_cc\b", text):
                (d / "own.c").write_text(OWN_THREAD)
                own = ["-DTR_PER_THREAD", "-ffixed-x28", "-Dmain=test_main", d / "own.c"]
            do("clang", "-O2", "-w", "-target", "arm64-apple-macosx15.0", "-march=armv8.5-a+crc", "-pthread", *include, "-I", PACKAGE / "Sources/CEngine", "-I", PACKAGE / "Monitor",
               file, *own, engine / "libEngine.a", "-lc++", "-L", compiler.parents[1] / "lib/swift/macosx", "-L/usr/lib/swift", "-framework", "Hypervisor", "-framework", "Foundation", "-o", d / "t")  # fmt: skip
        sign(d / "t")
        do(d / "t")


if __name__ == "__main__":
    if sys.argv[1:] == ["list"]:
        print("\n".join(names()))
    elif sys.argv[1:] == ["suite"]:
        suite()
    elif len(sys.argv) == 2:
        one(sys.argv[1])
    else:
        sys.exit(__doc__)
