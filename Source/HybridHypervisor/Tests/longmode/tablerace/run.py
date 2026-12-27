#!/usr/bin/env python3
"""Two writers on one view's lookup table: the translator's kill/revive/insert/refill code (translate.c, whole) against the monitor's view_fill
(taken from monitor.c), with readers. After every round no entry may lead to a dead block, lack its membership bit or name another rip's code.
tablerace/run.py [ROUNDS 3000] [--break 1..7]   --break removes one safeguard, to show the test sees it."""

import pathlib, re, subprocess, sys, tempfile

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[1] / "common"))
from paths import PACKAGE as P

rounds = next((a for i, a in enumerate(sys.argv) if i and a.isdigit() and sys.argv[i - 1] != "--break"), "3000")
brk = int(sys.argv[sys.argv.index("--break") + 1]) if "--break" in sys.argv else 0
mon = (P / "Monitor/monitor.c").read_text()


def fn(name):
    a = mon.index(name)
    return mon[mon.rindex("\n", 0, a) + 1 : mon.index("\n}\n", a) + 3]


fill = fn("static bool view_fill(")
# The monitor's CPU can lose its core at any point: its copy of the insert waits a random while before the exchange, and so does what follows it.
hh = (P / "Sources/CEngine/include/view-hash.h").read_text()
a = hh.index("static inline int64_t view_hash_put(")
put = hh[a : hh.index("\n}\n", a) + 3]
slow = put.replace("view_hash_put(", "view_hash_put_slow(").replace(
    "        if (!view_hash_exchange(&t[at * 2]", "        race_delay();\n        if (!view_hash_exchange(&t[at * 2]"
)
assert slow.count("race_delay") == 1
fill = (
    "static _Thread_local u32 delay_seed = 1;\nstatic void race_delay(void) { delay_seed = delay_seed * 1103515245 + 12345; if (!(delay_seed >> 28)) for (volatile u32 w = (delay_seed >> 14) % 700; w; w--) ; }\n"
    + slow
    + fill.replace("view_hash_put(", "view_hash_put_slow(").replace(
        "    __atomic_thread_fence(__ATOMIC_SEQ_CST);\n", "    __atomic_thread_fence(__ATOMIC_SEQ_CST);\n    race_delay();\n"
    )
)
tr = (P / "Sources/CEngine/translate.c").read_text()
if brk == 1:
    fill = fill.replace("shared_hash_find(key, rip, &now) == arm", "((void)now, true)")
if brk == 2:
    fill = fill.replace("(__atomic_load_n(bits, __ATOMIC_RELAXED) & bit) &&", "")
if brk == 3:
    fill = re.sub(r"__atomic_load_n\(&s->epoch, __ATOMIC_RELAXED\) == epoch", "(epoch | 1)", fill)
if brk == 5:  # as before: a removed entry keeps its address
    assert tr.count("if (!view_hash_exchange(&t[h * 2], rip, had, 1, 0)) {") == 1
    tr = tr.replace("if (!view_hash_exchange(&t[h * 2], rip, had, 1, 0)) {", "if (!view_hash_exchange(&t[h * 2], rip, had, 1, had)) {")
if brk == 6:  # as before: emptying clears the keys only
    a = '__asm__ volatile("stp xzr, xzr, [%0]" : : "r"(&t[i * 2]) : "memory");'
    assert tr.count(a) == 1
    tr = tr.replace(a, "__atomic_store_n(&t[i * 2], 0ULL, __ATOMIC_RELEASE);")
if brk == 7:  # two stores for one entry
    a = 'register uint64_t x0 __asm__("x0") = key;'
    assert hh.count(a) == 1
    hh2 = hh.replace(
        a,
        "if (slot[0] != key || slot[1] != arm) return false;\n    __atomic_store_n(&slot[0], new_key, __ATOMIC_RELEASE); for (volatile int w = 60; w; w--) ; __atomic_store_n(&slot[1], new_arm, __ATOMIC_RELEASE); return true;\n    "
        + a,
    )
if brk == 4:
    tr = tr.replace(
        "static inline u64 hash_take(int view, u64 rip, int which, u64 arm, u64 *removed) {",
        "static inline u64 hash_take(int view, u64 rip, int which, u64 arm, u64 *removed) {\n    if (*removed) return 0;",
    ).replace("            ++*removed;\n", "            ++*removed;\n            break;\n")
SRC = r"""
#include "TRANSLATE"
#include <pthread.h>
#undef PRIV
#define PRIV(off) ((void *)(cfg.priv + (off)))
#undef OFF_HASH_EL1
#define OFF_HASH_EL1 OFF_HASH // the same memory
FIND
FILL
#define N 48
#define VIEWS 3
static pthread_mutex_t mon = PTHREAD_MUTEX_INITIALIZER;
static pthread_barrier_stub;
static _Atomic u32 go, done, stop, torn, stale, filled, refused, hits, refills, dup;
static u32 key = KEY_PFN_USER | 77;
static u64 rip_of(u32 i) { return 0x10000000000ULL + ((u64)i << 34) + i % 3; } // three neighbouring first slots for all of them: long runs of slots
static u32 rnd(u32 *s) { *s ^= *s << 13; *s ^= *s >> 17; return *s ^= *s << 5; }
static u64 arm_of(u32 i) { return PRIV_VA + OFF_CC + (u64)hblocks[i].entry_word * 4; }
static void revive(u32 i) { // as reuse_dead_block and tr_translate do
    HostBlock *hb = &hblocks[i];
    __atomic_store_n(cc_base + hb->entry_word, WORD_NOP, __ATOMIC_RELEASE);
    hb->dead = false;
    map_insert((int)key, hb->rip, i + 1);
    hb->in_shared_hash = shared_hash_insert(key, hb->rip, arm_of(i), i);
}
static void round_end(u32 *seen, u32 id) { (void)id; atomic_fetch_add(&done, 1); while (atomic_load(&go) == *seen && !stop) sched_yield(); *seen = go; }
static void *filler(void *a) {
    u32 s = 77 + (u32)(u64)a, seen = 0; round_end(&seen, 1);
    while (!stop) {
        for (int k = 0; k < 400; k++) {
            u32 i = rnd(&s) % N, block = 0, view = rnd(&s) % VIEWS; u64 arm = shared_hash_find(key, rip_of(i), &block);
            if (!arm) continue;
            if (rnd(&s) & 1) for (volatile int w = rnd(&s) % 60; w; w--) ;
            pthread_mutex_lock(&mon);
            if (view_fill(view, rip_of(i), arm, key, block)) filled++; else refused++;
            pthread_mutex_unlock(&mon);
        }
        round_end(&seen, 1);
    }
    return 0;
}
static void *reader(void *a) {
    u32 s = 99 + (u32)(u64)a, seen = 0; round_end(&seen, 2);
    while (!stop) {
        for (int k = 0; k < 1500; k++) {
            u32 i = rnd(&s) % N; u64 rip = rip_of(i), *t = hash_table((int)(rnd(&s) % VIEWS));
            u32 h = view_hash_first(rip);
            for (u32 n = 0; n < HASH_ENTRIES; n++, h = (h + 1) & (HASH_ENTRIES - 1)) {
                u64 k1, arm;
                if ((u64)a & 1) { // as translated code and _stub_lookup do: one load of the whole entry
                    __asm__ volatile("ldp %0, %1, [%2]" : "=&r"(k1), "=&r"(arm) : "r"(&t[h * 2]) : "memory");
                    if (k1 < 2 && arm) { stale++; } // a jump to 0 or 1 would go there
                    if (!k1) break;
                    if (k1 != rip) continue;
                } else { // as the monitor's view_lookup does
                    k1 = __atomic_load_n(&t[h * 2], __ATOMIC_ACQUIRE);
                    if (!k1) break;
                    if (k1 != rip) continue;
                    arm = __atomic_load_n(&t[h * 2 + 1], __ATOMIC_ACQUIRE);
                    if (__atomic_load_n(&t[h * 2], __ATOMIC_ACQUIRE) != rip) break;
                }
                hits++;
                if (arm != arm_of(i)) torn++;
                break;
            }
        }
        round_end(&seen, 2);
    }
    return 0;
}
int main(void) {
    static EngineCtx dummy; (void)dummy;
#ifdef TR_PER_THREAD
    TrWork *was = tr_w; tr_w = work_mine(); // this thread is the translator
#endif
    TrConfig c = {0};
    c.priv = mmap(0, PRIV_SIZE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON | MAP_NORESERVE, -1, 0);
    c.ram_size = 64 << 20; c.ram = mmap(0, c.ram_size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    c.hybrid = true; c.share_user_pfn = true; c.invalidation_membership = true;
    tr_init(&c);
    assert(ctx_ptr->hash_fill);
    for (u32 i = 0; i < N; i++) {
        HostBlock *hb = &hblocks[i];
        hb->rip = rip_of(i); hb->view = key; hb->entry_word = 1000 + i * 64; hblock_entry_words[i] = hb->entry_word; hb->registered = true; hb->dead = true; hb->frame[1] = ~0ULL;
    }
    hblock_count[0] = N;
    for (u32 i = 0; i < N; i++) revive(i);
    pthread_t th[6]; int nf = 2, nr = 2;
    for (int i = 0; i < nf; i++) pthread_create(&th[i], 0, filler, (void *)(u64)i);
    for (int i = 0; i < nr; i++) pthread_create(&th[nf + i], 0, reader, (void *)(u64)i);
    u32 s = 5, bad = 0, checked = 0, r;
    while (atomic_load(&done) != (u32)(nf + nr)) sched_yield();
    for (r = 0; r < ROUNDS && !bad; r++) {
        done = 0; go++;
        for (int k = 0; k < 500; k++) { // the translator, under its lock: one thread
            u32 i = rnd(&s) % N, what = rnd(&s) % 100;
            HostBlock *hb = &hblocks[i];
            if (what < 45) { if (!hb->dead) kill_block(i); }
            else if (what < 88) { if (hb->dead) revive(i); }
            else if (what < 99) { if (!hb->dead) { last_tr_block = NULL; tr_hash_insert((int)(rnd(&s) % VIEWS), hb->rip, arm_of(i)); } }
            else if (r % 2 == 0) { int v = (int)(rnd(&s) % VIEWS); hash_state(v)->used = HASH_FULL; if (!hb->dead) { tr_hash_insert(v, hb->rip, arm_of(i)); refills++; } }
        }
        while (atomic_load(&done) != (u32)(nf + nr)) sched_yield();
        for (int v = 0; v < VIEWS; v++) {
            u64 *t = hash_table(v);
            u32 seen[N] = {0};
            for (u32 h = 0; h < HASH_ENTRIES; h++) {
                if (t[h * 2] < 2) { if (t[h * 2 + 1]) { bad++; printf("round %u view %d slot %u: free, but with an address\n", r, v, h); } continue; }
                checked++;
                u32 i = ~0u;
                for (u32 b = 0; b < N; b++) if (hblocks[b].rip == t[h * 2]) i = b;
                if (i == ~0u || t[h * 2 + 1] != arm_of(i)) { bad++; printf("round %u view %d slot %u: rip %llx leads to other code\n", r, v, h, t[h * 2]); continue; }
                if (hblocks[i].dead) { bad++; printf("round %u view %d: entry for a dead block, rip %llx, bit %llu\n", r, v, t[h * 2], shared_hash_views[i][0] >> v & 1); }
                else if (!(shared_hash_views[i][0] >> v & 1)) { bad++; printf("round %u view %d: entry without its bit, rip %llx\n", r, v, t[h * 2]); }
                if (seen[i]++) dup++;
            }
        }
    }
    stop = 1; go++;
    for (int i = 0; i < nf + nr; i++) pthread_join(th[i], 0);
    printf("%s: %u rounds, %u entries checked, %u filled, %u taken back, %u reader hits, %u torn, %u free with an address, %u refills, %u doubles\n", bad || torn || stale ? "FAIL" : "PASS", r, checked, filled, refused, hits, torn, stale, refills, dup);
#ifdef TR_PER_THREAD
    tr_w = was;
#endif
    return bad || torn || stale;
}
"""
SRC = (
    SRC.replace("static pthread_barrier_stub;\n", "")
    .replace("FIND", fn("static u64 shared_hash_find("))
    .replace("FILL", fill)
    .replace("ROUNDS", rounds + "u")
)
with tempfile.TemporaryDirectory(prefix="vhr-") as d:
    d = pathlib.Path(d)
    (d / "translate-under-test.c").write_text(tr)
    if brk == 7:
        (d / "view-hash.h").write_text(hh2)  # found before the package's
    (d / "t.c").write_text(
        SRC.replace("TRANSLATE", str(d / "translate-under-test.c")).replace(
            '#include "%s"' % (d / "translate-under-test.c"),
            '#include <assert.h>\n#include <stdatomic.h>\n#include <sched.h>\n#include "%s"' % (d / "translate-under-test.c"),
        )
    )
    I = ["-I", P / "Sources/CEngine", "-I", P / "Sources/CEngine/include", "-I", P / "Sources/CEngine/generated"]
    others = [str(f) for f in (P / "Sources/CEngine").glob("*.c") if f.name not in ("translate.c",)]
    r = subprocess.run(
        [
            "clang",
            "-O2",
            "-w",
            "-target",
            "arm64-apple-macosx15.0",
            "-march=armv8.5-a+crc",
            *(["-DTR_PER_THREAD", "-ffixed-x28"] if "TR_PER_THREAD" in (P / "Package.swift").read_text() else []),
            *map(str, I),
            str(d / "t.c"),
            str(P / ".build/release/libEngine.a"),
            "-lc++",
            "-L/usr/lib/swift",
            "-L",
            str(
                pathlib.Path(subprocess.check_output(["xcrun", "--find", "swiftc"], text=True).strip()).resolve().parents[1]
                / "lib/swift/macosx"
            ),
            "-framework",
            "Hypervisor",
            "-framework",
            "Foundation",
            "-Wl,-multiply_defined,suppress",
            "-o",
            str(d / "t"),
        ],
        capture_output=True,
        text=True,
    )
    if r.returncode:
        sys.exit(r.stderr[-3000:])
    if "--keep" in sys.argv:
        subprocess.run(["cp", str(d / "t"), sys.argv[sys.argv.index("--keep") + 1]])
    sys.exit(subprocess.run([str(d / "t")]).returncode)
