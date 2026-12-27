#!/usr/bin/env python3
"""Checks the engine, without Windows.

    check.py          each of our tests in its most telling forms
    check.py --all    every form with several seeds, and the tests that came with the original engine

    --only TEXT       only the checks with this in their name
    --list            names the checks and ends
    --jobs N          so many at a time (2); the ones that measure time always run alone
    --again           do it again all the same

The engine is built first if its source has changed. For QEMU, scripts/build.sh has to have run once.
Each check leaves what it said in build/tests/logs. A run can be stopped and continued: what has passed with the same
engine, QEMU and test isn't done again.
"""

import argparse, hashlib, json, os, re, subprocess, sys, time
from concurrent.futures import ThreadPoolExecutor
from itertools import product
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE / "common"))
from paths import PACKAGE, ROOT, RUN, qemu

FLAGS = (("strict", "0"), ("fast", "1"))  # fast is how the app runs the engine
WINDOWS = {"FAST": "1", "VAG_MON_FAST": "65567"}  # with the shortcuts that only Windows gets

# These eight checks of the original's run-all.sh fail with the original engine as well.
KNOWN = {
    "page REP and interrupt-shadow retry",
    "experimental shared-keeper retirement, 2 vCPUs",
    "experimental shared-keeper retirement, 4 vCPUs",
    "experimental shared-keeper retirement under pool pressure",
    "hybrid",
    "hybrid, a second vCPU joining",
    "hybrid, no sharing",
    "hybrid, no reuse",
}

checks = []


def add(name, script, *args, quick=False, alone=False, **env):
    """script: a file here. quick: also without --all. alone: nothing else runs beside it."""
    file = HERE / script
    command = [{".sh": "zsh", ".py": sys.executable}[file.suffix], file, *args]
    checks.append({"name": name, "command": [str(c) for c in command], "env": env, "quick": quick, "alone": alone})


def our_checks():
    # Instructions, with Rosetta's result as the reference
    for how, fast in FLAGS:
        add(f"bitdep-{how}", "bitdep/run.sh", quick=fast == "1", FAST=fast)
        add(f"pcmpstr-{how}", "pcmpstr/run.sh", quick=fast == "1", FAST=fast)
        for seed in range(1, 7):
            add(f"bytes-{how}-{seed}", "bytes/run.sh", seed, 3000, 20, quick=seed == 1, FAST=fast)
        for seed, avx, ring in product((1, 2, 3), "01", "03"):
            quick = seed == 1 and (avx, ring) in (("0", "0"), ("1", "3"))
            add(f"loops-{how}-avx{avx}-ring{ring}-{seed}", "loops/run.sh", seed, quick=quick, FAST=fast, AVX=avx, RING=ring)
    for seed in (1, 2, 3):
        add(f"bigcode-{seed}", "bigcode/run.py", "--seed", seed, "--functions", 200 + 100 * (seed % 3), quick=seed == 3)

    # Interrupts, page faults and breakpoints: what a system or a debugger sees of a program that is stopped
    for seed, (how, fast), cpus in product((31, 32), FLAGS, ("", "2")):
        quick = seed == 31 and (fast == "1") == (cpus == "")
        add(f"interrupts-{how}-{cpus or 1}-{seed}", "resume/run.sh", 150, seed, 0 if cpus else 1, 1, 1, 200, quick=quick, FAST=fast, CPUS=cpus)
    for seed, (how, fast) in product((61, 62), FLAGS):
        add(f"interrupts-loops-{how}-{seed}", "resume/run.sh", 60, seed, 1, 1, 1, 5, 3000, quick=seed == 61, FAST=fast, TURNED="1")
    for seed, (how, fast), cpus in product((1, 2), FLAGS, ("", "2")):
        add(f"stackruns-{how}-{cpus or 1}-{seed}", "stackruns/run.sh", seed, quick=seed == 1 and cpus == "", FAST=fast, CPUS=cpus)
    for how, fast in FLAGS:
        add(f"breakpoint-{how}", "breakpoint/run.sh", quick=True, FAST=fast)
        for shared in "01":
            add(f"crossmod-{how}{'-shared' * int(shared)}", "resume/crossmod.sh", quick=shared == "1", FAST=fast, SHARED=shared)

    # Page tables and changed code, against models
    for seed, cpus in product((3, 4), ("1", "2", "8", "qemu")):
        add(f"pagetable-{cpus}-{seed}", "pagetable/run.sh", cpus, seed, 200000, quick=seed == 3 and cpus in "28", alone=cpus in ("8", "qemu"), VAG_PT_FREE_ANYWHERE="1")
    for cpus, (how, fast) in product(("1", "2", "8", "qemu"), FLAGS):
        add(f"codestores-{cpus}-{how}", "codestores/run.sh", cpus, 3, 8000, quick=cpus == "2", alone=cpus in ("8", "qemu"), FAST=fast)
    shared_code()

    # Debuggers
    forms = {"strict": {}, "fast": {"FAST": "1"}, "strict-ticks": {"TICK": "50"}, "fast-ticks": {"FAST": "1", "TICK": "50"}, "qemu": {"ON": "qemu"}}
    for (how, env), shared in product(forms.items(), ("", "1")):
        quick = how in ("fast-ticks", "qemu") and shared == "1"
        add(f"debugger-1-{how}{'-shared' if shared else ''}", "debugregs/run.sh", 41, 300, quick=quick, alone=how == "qemu", SHARED=shared, **env)
    for cpus, many, how in product("248", "12", ("strict", "fast-ticks", "qemu")):
        env = {"strict": {}, "fast-ticks": {"FAST": "1", "TICK": "1"}, "qemu": {"ON": "qemu"}}[how]
        shared = "1" if (int(cpus) + int(many)) % 2 == 0 else ""
        quick = cpus == "4" and many == "2" and how == "qemu"
        add(f"debugger-{cpus}-many{many}-{how}", "debugregs/run.sh", 41, 300, quick=quick, alone=cpus != "2" or how == "qemu", CPUS=cpus, MANY=many, SHARED=shared, **env)
    for cpus in "248":
        add(f"debugger-{cpus}-stops", "debugregs/run.sh", 41, 300, quick=cpus == "4", alone=True, ON="qemu", CPUS=cpus, MANY="1", ONLY="4")

    # Sleep, wake-ups and timers
    for seed, cpus, (how, fast) in product((51, 52), "248", FLAGS):
        add(f"wakes-{cpus}-{how}-{seed}", "wakes/run.sh", seed, 20, quick=seed == 51 and cpus == "8" and fast == "1", alone=True, CPUS=cpus, FAST=fast, LATE="150")
    for seed, (how, fast) in product((51, 52), FLAGS):
        add(f"wakes-idle-8-{how}-{seed}", "wakes/run.sh", seed, 20, alone=True, FAST=fast, LATE="150", IDLE="1")
    for how, fast in FLAGS:
        add(f"guestidle-{how}", "guestidle/run.sh", 25, alone=True, FAST=fast)
    add("wakes-8-without", "wakes/run.sh", 51, 20, alone=True, VAG_WAKE="0")
    add("guestidle-quick", "guestidle/run.sh", 8, quick=True, alone=True)
    add("guestidle-without", "guestidle/run.sh", 25, alone=True, VAG_GUEST_IDLE="0")
    for seed, cpus, (how, fast) in product((71, 72), "248", FLAGS):
        add(f"nmi-{cpus}-{how}-{seed}", "nmi/run.sh", seed, quick=seed == 71 and cpus == "4" and fast == "1", alone=True, CPUS=cpus, FAST=fast)
    for how, fast in FLAGS:
        add(f"nmi-idle-4-{how}", "nmi/run.sh", 73, alone=True, FAST=fast, IDLE="1")
    add("nmi-4-without", "nmi/run.sh", 71, alone=True, VAG_WAKE="0")
    add("sleep", "sleep/run.sh", quick=True, alone=True)
    add("pollclock", "pollclock/run.sh", quick=True, alone=True)

    # The start of Windows, and the disk
    add("bootzero", "bootzero/run.sh", quick=True, alone=True)
    for seed in (1, 2, 3):
        add(f"diskread-{seed}", "diskread/run.py", seed, 10 if seed == 1 else 30, quick=seed == 1)
    add("bootreads", "bootreads/run.py", alone=True)
    add("bootreads-slow-start", "bootreads/run.py", "slow_limit")
    add("bootreads-after-stop", "bootreads/after_stop.py", 4, 4, alone=True)
    add("tablerace", "tablerace/run.py", quick=True)


def shared_code():
    def one(name, cpus, seed, rounds, quick=False, **env):
        add(f"sharedcode-{cpus}-{name}-{seed}", "sharedcode/run.sh", cpus, seed, rounds, quick=quick, alone=cpus in ("8", "vm8", "qemu"), **env)

    wait = lambda cpus: {"SHOOT": "1" if cpus in "248" else "0"}  # whoever changes a mapping waits for the others, as systems do
    for cpus, seed in product(("1", "2", "4", "8", "qemu"), (11, 12)):
        one("strict", cpus, seed, 8000, **wait(cpus))
        one("windows", cpus, seed, 8000, quick=cpus == "4" and seed == 11, **wait(cpus), **WINDOWS)
    for cpus in "1248":  # a program that starts again gets back what was translated for its last run
        one("programs", cpus, 21, 8000, quick=cpus == "2", PROGRAMS="3", SHOOT="0" if cpus == "1" else "1")
    tables = {
        "tables": {"SHARE_PT": "1"},
        "tables-windows": {"SHARE_PT": "1", **WINDOWS},
        "tables-high": {"SHARE_PT": "1", "HIGH": "1"},
        "directories-high": {"SHARE_PT": "2", "HIGH": "1"},
    }
    for cpus, seed, (name, env) in product(("1", "2", "4", "8", "qemu"), (31, 32), tables.items()):
        one(name, cpus, seed, 8000, quick=cpus == "2" and seed == 31 and name == "directories-high", **wait(cpus), **env)
    kernels = {
        "parts": {"KOWN": "1", "SHOOT": "1"},
        "parts-news": {"KOWN": "1", "NEWS": "1"},
        "midway": {"MIDWAY": "1", "SHOOT": "1"},
        "midway-flush": {"MIDWAY": "2"},
        "midway-alone": {"MIDWAY": "2", "SHOOT": "1", "NO_SHARE": "1"},
        "midway-parts": {"MIDWAY": "1", "KOWN": "1", "FAST": "1"},
    }
    for cpus, (name, env) in product("1248", kernels.items()):
        one(name, cpus, 51, 3000, quick=cpus == "4" and name in ("parts", "midway-flush"), **env)
    hyperv = {"HVFLUSH": "1", "WINDOWS": "1"}
    machines = {
        "interrupts": {"INTR": "1", "SHOOT": "1"},
        "interrupts-news": {"INTR": "1", "FAST": "1", "NEWS": "1"},
        "interrupts-parts": {"INTR": "1", "SHOOT": "1", "KOWN": "1"},
        "flush": {**hyperv, "FAST": "1"},
        "flush-midway": {**hyperv, "MIDWAY": "1"},
        "flush-parts": {**hyperv, "KOWN": "1", "NEWS": "1"},
        "flush-tables": {**hyperv, "HIGH": "1", "SHARE_PT": "1"},
        "flush-interrupts": {**hyperv, "INTR": "1"},
    }
    for cpus, (name, env) in product(("vm1", "vm2", "vm4", "vm8"), machines.items()):
        one(name, cpus, 51, 3000, quick=(cpus, name) in (("vm4", "flush"), ("vm2", "interrupts"), ("vm8", "flush-interrupts")), **env)


def original_checks():
    add("original-suite", "original.py", "suite", alone=True)
    names = subprocess.run([sys.executable, HERE / "original.py", "list"], check=True, capture_output=True, text=True).stdout.split()
    for name in names:
        add(f"original-{name}", "original.py", name)


def engine_is_current():
    """Whether engine-run is newer than everything it's built from."""
    if not RUN.exists():
        return False
    built = RUN.stat().st_mtime
    parts = [PACKAGE / n for n in ("Package.swift", "build.sh", "Engine.entitlements", "monitor.profdata", "translator.profdata", "Monitor", "Sources", "Tests/x86")]
    files = (f for p in parts for f in (p.rglob("*") if p.is_dir() else [p]))
    return all(f.stat().st_mtime <= built for f in files if f.is_file() and "generated" not in f.parts)


def build_engine():
    source = ROOT / "Source"
    log = ROOT / "build/tests/engine.log"
    log.parent.mkdir(parents=True, exist_ok=True)
    print("Building the engine", flush=True)
    env = {**os.environ, "VIM_SOURCE_ROOT": str(source), "VIM_QEMU_SOURCE": str(source / "vendor/qemu")}
    with open(log, "w") as f:
        if subprocess.run(["zsh", PACKAGE / "build.sh", "release"], env=env, stdout=f, stderr=subprocess.STDOUT).returncode:
            sys.exit(f"The engine wasn't built. The whole log: {log}")


def marks(chosen):
    """For each check a hash of all it depends on: the engine, QEMU, the test and its settings."""
    read = lambda files: hashlib.sha256(b"".join(f.read_bytes() for f in sorted(files) if f.is_file() and f.suffix != ".pyc")).digest()
    everywhere = RUN.read_bytes() + qemu().read_bytes() + read([HERE / "common.sh", *(HERE / "common").iterdir()])
    everywhere = hashlib.sha256(everywhere).digest()
    folders = {}
    for c in chosen:
        script, *args = c["command"][1:]
        folder = Path(script).parent
        if folder == HERE:  # the original's tests, all in one folder
            folder = HERE.parent
        if folder not in folders:
            folders[folder] = read(folder.iterdir())
        c["mark"] = hashlib.sha256(everywhere + folders[folder] + json.dumps([args, c["env"]]).encode()).hexdigest()[:16]


def main():
    options = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    options.add_argument("--all", action="store_true")
    options.add_argument("--only", default="")
    options.add_argument("--list", action="store_true")
    options.add_argument("--jobs", type=int, default=2)
    options.add_argument("--again", action="store_true")
    o = options.parse_args()
    our_checks()
    original_checks()
    chosen = [c for c in checks if (o.all or o.only or c["quick"]) and o.only in c["name"]]
    if o.list:
        print("\n".join(c["name"] for c in chosen))
        return 0

    if "ENGINE" not in os.environ and not engine_is_current():
        build_engine()
    if any(c["name"].startswith("diskread") for c in chosen):
        subprocess.run(["ninja", "-C", ROOT / "build/qemu", "qemu-io", "qemu-img"], check=True, stdout=subprocess.DEVNULL)

    marks(chosen)
    logs = ROOT / "build/tests/logs"
    logs.mkdir(parents=True, exist_ok=True)
    results = logs / "results.jsonl"
    passed = set()
    if results.exists() and not o.again:
        passed = {(r["name"], r["mark"]) for r in map(json.loads, results.read_text().splitlines()) if r["ok"]}
    todo = [c for c in chosen if (c["name"], c["mark"]) not in passed]
    print(f"{len(todo)} checks" + (f", {len(chosen) - len(todo)} more have passed before" if len(todo) < len(chosen) else ""), flush=True)

    def run(c):
        start = time.monotonic()
        env = {k: v for k, v in os.environ.items() if not k.startswith(("VAG_", "LC_HVDBT", "ENGINE_"))}
        try:
            r = subprocess.run(["nice", *c["command"]], env=env | c["env"], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL, timeout=900)
            said, ok = r.stdout.decode(errors="replace"), r.returncode == 0
        except subprocess.TimeoutExpired as e:
            said, ok = (e.stdout or b"").decode(errors="replace") + "\nstopped after 15 minutes\n", False
        took = time.monotonic() - start
        log = logs / f"{c['name']}.txt"
        settings = " ".join(f"{k}={v}" for k, v in c["env"].items() if v)
        log.write_text(f"{settings} {' '.join(c['command'])}\n\n{said}")
        with open(results, "a") as f:
            f.write(json.dumps({"name": c["name"], "mark": c["mark"], "ok": ok, "seconds": round(took, 1)}) + "\n")
        print(f"{'pass' if ok else 'FAIL'} {took:6.1f} s  {c['name']}" + ("" if ok else f"   {log}"), flush=True)
        return ok

    start = time.monotonic()
    with ThreadPoolExecutor(o.jobs) as pool:
        good = list(pool.map(run, [c for c in todo if not c["alone"]]))
    good += [run(c) for c in todo if c["alone"]]
    print(f"{sum(good)} of {len(good)} passed in {time.monotonic() - start:.0f} s")
    return 0 if all(good) else 1


if __name__ == "__main__":
    sys.exit(main())
