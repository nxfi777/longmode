#!/usr/bin/env python3
"""Is a large program right? bigcode/run.py [--functions 300] [--seed 1] [--rounds 40]: random functions of gen.py, called in a shuffled order, with Rosetta's result as the reference.
As a kernel (its data in large pages, next to another processor) and as a user program, with the app's flag mode and the strict one, and in the kernel also with
large pages mapped in smaller pieces and without the arms of forward jumps."""

import os, pathlib, random, re, subprocess, sys, tempfile
from pathlib import Path

H = Path(__file__).resolve().parent
P = H.parent / "common"
sys.path.insert(0, str(P))
from paths import IMAGES, RUN as run

a = sys.argv[1:]


def opt(n, d):
    return (a.pop(a.index(n) + 1), a.remove(n))[0] if n in a else d


n, seed, rounds = int(opt("--functions", 300)), int(opt("--seed", 1)), int(opt("--rounds", 40))
X = "-target x86_64-apple-macos11 -march=x86-64 -O2 -ffp-contract=off -ffreestanding -fno-builtin -fno-stack-protector -fno-asynchronous-unwind-tables -mno-red-zone -Wno-everything".split()


def sh(*c):
    subprocess.run([str(x) for x in c], check=True, capture_output=True)


with tempfile.TemporaryDirectory() as t:
    d = Path(t)
    r = random.Random(seed * 1000 + n)
    text = subprocess.run([sys.executable, H / "gen.py", str(n), str(seed)], check=True, capture_output=True, text=True).stdout.splitlines()
    text = [l for l in text if not l.startswith(("static N u64 g", "u64 everything"))]
    order = list(range(n))
    r.shuffle(order)
    for j in range(0, n, 25):
        text.append(
            f"static N u64 g{j}(S *s, u64 a) {{ "
            + " ".join(f"a = f{i}(s, a, {r.randrange(1000)});" for i in order[j : j + 25])
            + " return a; }"
        )
    text.append("static N u64 everything(S *s, u64 a) { " + " ".join(f"a += g{j}(s, a);" for j in range(0, n, 25)) + " return a; }")
    text.append(
        "uint64_t program(uint32_t which, uint64_t n, uint8_t *m) { S *s = (S *)m; for (u32 i = 0; i < 4; i++) s[i].next = &s[(i + 1) & 3]; u64 a = which; while (n--) a = everything(&s[n & 3], a); return a; }"
    )
    (d / "big.c").write_text("\n".join(text))
    sh("clang", *X, "-c", d / "big.c", "-o", d / "x.o")
    sh("clang", "-O2", "-target", "x86_64-apple-macos11", "-o", d / "rosetta", P / "host.c", d / "x.o")
    sh("clang", *X, "-mno-sse", "-DWHICH=1", f"-DTIMES={rounds}ULL", "-c", P / "guest.c", "-o", d / "g.o")
    sh(
        "ld",
        "-arch",
        "x86_64",
        "-preload",
        "-e",
        "_kstart",
        "-no_uuid",
        "-pagezero_size",
        "0",
        "-segaddr",
        "__TEXT",
        "0xFFFF800000100000",
        "-segaddr",
        "__DATA",
        "0xFFFF800002000000",
        "-o",
        d / "kernel",
        d / "g.o",
        d / "x.o",
    )
    (d / "flat.c").write_text(
        '#include "big.c"\nint printf(const char *, ...);\nint flat_main(unsigned long which, unsigned long n) { static unsigned char room[1 << 16] __attribute__((aligned(4096))); printf("%016lx\\n", (unsigned long)program((u32)which, n, room)); return 0; }'
    )
    sh("clang", *X, "-c", d / "flat.c", "-o", d / "flat.o")
    sh(
        "ld",
        "-arch",
        "x86_64",
        "-preload",
        "-e",
        "_flat_start",
        "-no_uuid",
        "-pagezero_size",
        "0",
        "-segaddr",
        "__TEXT",
        "0x100000000000",
        "-segaddr",
        "__DATA",
        "0x100010000000",
        "-o",
        d / "flat",
        d / "flat.o",
        IMAGES / "flatlibc.o",
    )

    def result(cmd, env):
        try:
            p = subprocess.run(
                [str(c) for c in cmd], capture_output=True, text=True, timeout=120, env=dict(os.environ, ENGINE_ALARM="100") | env
            )
        except subprocess.TimeoutExpired:
            return "no end"
        m = re.search(r"\b[0-9a-f]{16}\b", p.stdout + p.stderr)
        return m[0] if m else "no result: " + (p.stdout + p.stderr)[-200:]

    want = result([d / "rosetta", 1, rounds], {})
    wrong = 0
    ways = 0
    kern, user = [run, "--smp", 2, d / "kernel"], [run, d / "flat", 1, rounds]
    for what, cmd, env in [
        ("kernel, fast", kern, {"ENGINE_FAST_FLAGS": "1"}),
        ("kernel, strict", kern, {}),
        ("user, fast", user, {"ENGINE_FAST_FLAGS": "1"}),
        ("user, strict", user, {}),
        ("kernel, no 2 MB blocks", kern, {"ENGINE_FAST_FLAGS": "1", "LC_HVDBT_NO_HP_2M": "1"}),
        ("kernel, no large pages", kern, {"ENGINE_FAST_FLAGS": "1", "LC_HVDBT_NO_HUGEPAGES": "1"}),
        ("kernel, jumps left out", kern, {"ENGINE_FAST_FLAGS": "1", "VAG_FWD_KERNEL": "0"}),
        ("kernel, strict, jumps left out", kern, {"VAG_FWD_KERNEL": "0"}),
    ]:
        got = result(cmd, env)
        ways += 1
        if got != want:
            wrong += 1
            print(f"  {what}: {got}, Rosetta {want}")
print(
    f"{'FAIL' if wrong or not re.fullmatch('[0-9a-f]{16}', want) else 'PASS'} {n} functions, seed {seed}, {rounds} rounds, {ways} ways, result {want}"
)
sys.exit(1 if wrong else 0)
