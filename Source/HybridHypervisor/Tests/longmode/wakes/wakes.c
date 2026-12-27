// Processors that sleep and have to be woken: by each other, by their timers and by devices, on QEMU with the engine as in the app. Every
// wait in here depends on an interrupt that comes exactly once. Processor 0 never sleeps: it watches that everything goes on, and says so
// when it doesn't. Counts at the end: as many interrupts taken as were sent, of each kind.
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef unsigned long long u64;
#ifndef CPUS
#define CPUS 8
#endif
#ifndef SEED
#define SEED 1
#endif
#ifndef TENTHS // how long each part takes
#define TENTHS 40
#endif
#ifndef STILL // how long nothing may move, in ms
#define STILL 3000
#endif
#ifndef LATE // fails if half of the timers of a length end later than that, in us; 0: only says how late they are
#define LATE 0
#endif
#ifndef IDLE // 1: they sleep by reading Hyper-V's guest idle register too, with interrupts off or on, in turns with hlt
#define IDLE 0
#endif
#define PHYS 0xFFFF880000000000ULL
#define ADDR 0x000FFFFFFFFFF000ULL
enum { TIMER = 0x40, TOKEN, EVERY, PIT, SERIAL, STOP, KINDS = 5 }; // STOP isn't counted
static inline void outb(u16 p, u8 v) { __asm__ volatile("outb %0, %1" : : "a"(v), "Nd"(p)); }
static inline u8 inb(u16 p) {
    u8 v;
    __asm__ volatile("inb %1, %0" : "=a"(v) : "Nd"(p));
    return v;
}
static inline void outl(u16 p, u32 v) { __asm__ volatile("outl %0, %1" : : "a"(v), "Nd"(p)); }
static inline void wrmsr(u32 m, u64 v) { __asm__ volatile("wrmsr" : : "c"(m), "a"((u32)v), "d"((u32)(v >> 32))); }
static inline u64 rdmsr(u32 m) {
    u32 a, d;
    __asm__ volatile("rdmsr" : "=a"(a), "=d"(d) : "c"(m));
    return (u64)d << 32 | a;
}
static inline u64 tsc(void) {
    u32 a, d;
    __asm__ volatile("lfence; rdtsc" : "=a"(a), "=d"(d));
    return (u64)d << 32 | a;
}
#define pause() __asm__ volatile("pause")
#define cli() __asm__ volatile("cli")
#define sti() __asm__ volatile("sti")
void *memset(void *d, int c, u64 n) {
    u8 *p = d;
    while (n--) *p++ = (u8)c;
    return d;
}
void *memcpy(void *d, const void *s, u64 n) {
    u8 *p = d;
    const u8 *q = s;
    while (n--) *p++ = *q++;
    return d;
}
static void put(char c) { outb(0xE9, (u8)c); }
static void say(const char *f, ...) {
    __builtin_va_list a;
    __builtin_va_start(a, f);
    for (; *f; f++) {
        if (*f != '%') {
            put(*f);
            continue;
        }
        f++;
        if (*f == '%') {
            put('%');
            continue;
        }
        if (*f == 's') {
            const char *s = __builtin_va_arg(a, const char *);
            while (*s) put(*s++);
        } else {
            u64 v = __builtin_va_arg(a, u64);
            char b[24];
            int n = 0;
            u32 r = *f == 'x' ? 16 : 10;
            do b[n++] = "0123456789abcdef"[v % r];
            while (v /= r);
            while (n) put(b[--n]);
        }
    }
    __builtin_va_end(a);
}
static void leave(u32 code) {
    outl(0xF4, code);
    for (;;) __asm__ volatile("cli; hlt");
}

u8 stacks[CPUS + 1][32768] __attribute__((aligned(16)));
static u64 self[CPUS][8] __attribute__((aligned(64)));
static struct {
    volatile u64 n[KINDS], at[KINDS], pad[6];
} got[CPUS] __attribute__((aligned(128))); // taken: how many, and when the last one was
static struct {
    volatile u64 inbox, sent_at, sent, waits, stage, pad[11];
} box[CPUS] __attribute__((aligned(128)));
static volatile u64 sent[CPUS][KINDS][16] __attribute__((aligned(128)));
static volatile u32 here, stage, finished;
static volatile u64 stop, us, failures; // us: time stamps in a microsecond
static inline u32 me(void) {
    u32 v;
    __asm__ volatile("movl %%gs:0, %0" : "=r"(v));
    return v;
}
#define HANDLER(name, k)                                                                                                                   \
    __attribute__((interrupt, target("general-regs-only"))) static void name(void *f) {                                                    \
        u32 i = me();                                                                                                                      \
        got[i].at[k] = tsc();                                                                                                              \
        got[i].n[k]++;                                                                                                                     \
        wrmsr(0x80B, 0);                                                                                                                   \
    }
HANDLER(on_timer, 0)
HANDLER(on_token, 1) HANDLER(on_every, 2) HANDLER(on_pit, 3) HANDLER(on_serial, 4)
    __attribute__((interrupt, target("general-regs-only"))) static void on_fault(void *f) {
    u64 *p = f;
    say("a fault on processor %d: %x %x %x\n", (u64)me(), p[0], p[1], p[2]);
    leave(9);
}
__attribute__((interrupt, target("general-regs-only"))) static void on_odd(void *f) {
    failures++;
    say("an interrupt nobody sent, on processor %d\n", (u64)me());
    wrmsr(0x80B, 0);
}
__attribute__((interrupt, target("general-regs-only"))) static void on_stop(void *f) { wrmsr(0x80B, 0); }
static struct {
    u16 a, sel, how, b;
    u32 c, zero;
} idt[256] __attribute__((aligned(16)));
static u64 gdt[3] __attribute__((aligned(16))) = {0, 0x00AF9A000000FFFFULL, 0x00CF92000000FFFFULL};
static void gate(int v, void *h) {
    u64 a = (u64)h;
    idt[v].a = (u16)a;
    idt[v].sel = 8;
    idt[v].how = 0x8E00;
    idt[v].b = (u16)(a >> 16);
    idt[v].c = (u32)(a >> 32);
    idt[v].zero = 0;
}

static u64 rnd_state[CPUS][16];
static u32 rnd(u32 n) {
    u64 *s = &rnd_state[me()][0];
    *s ^= *s << 13;
    *s ^= *s >> 7;
    *s ^= *s << 17;
    return (u32)((*s >> 16) % n);
}
static void spin(u64 micro) {
    u64 t = tsc(), d = micro * us;
    while (tsc() - t < d) pause();
}
static u64 some_time(void) {
    static const u16 t[] = {0, 0, 1, 3, 8, 20, 45, 80, 98, 101, 105, 130, 200, 350, 900};
    u32 k = rnd(sizeof t / 2);
    return t[k] + (t[k] > 90 ? rnd(12) : 0);
} // the engine looks for up to 100 us before it sleeps
static void ipi(u32 to, u32 v) {
    __asm__ volatile("mfence; lfence");
    wrmsr(0x830, (u64)to << 32 | v);
}
#if IDLE
static volatile u64 naps[CPUS], nothing[CPUS]; // reads of the register, and those that ended with nothing to take
static void nap(u32 i) {                       // interrupts are off
    u32 k = rnd(5), a = 7, d = 7;
    if (!k) {
        __asm__ volatile("sti; hlt");
        return;
    }
    u64 b = 0;
    for (u32 j = 0; j < KINDS; j++) b += got[i].n[j];
    naps[i]++;
    if (k < 3)
        __asm__ volatile("sti; rdmsr" : "=a"(a), "=d"(d) : "c"(0x400000F0) : "memory", "cc");
    else {
        __asm__ volatile("rdmsr" : "=a"(a), "=d"(d) : "c"(0x400000F0) : "memory", "cc");
        u64 n = 0, f;
        for (u32 j = 0; j < KINDS; j++) n += got[i].n[j];
        __asm__ volatile("pushfq; popq %0" : "=r"(f));
        if (n != b || (f & 0x200)) {
            failures++;
            say("WRONG: an interrupt was taken with interrupts off, on processor %d\n", (u64)i);
        }
        sti();
        __asm__ volatile("nop");
    }
    if (a | d) {
        failures++;
        say("WRONG: the register read as %x %x\n", (u64)a, (u64)d);
    }
    u64 n = 0;
    for (u32 j = 0; j < KINDS; j++) n += got[i].n[j];
    if (n == b && !stop) nothing[i]++;
}
#define NAP nap(i)
#else
#define NAP __asm__ volatile("sti; hlt")
#endif
#define WAIT(ready)                                                                                                                        \
    for (;;) {                                                                                                                             \
        cli();                                                                                                                             \
        if ((ready) || stop) {                                                                                                             \
            sti();                                                                                                                         \
            break;                                                                                                                         \
        }                                                                                                                                  \
        box[i].waits++;                                                                                                                    \
        NAP;                                                                                                                               \
    }

static u64 armed[CPUS][16];
#define SAMPLES 4096
static u32 took[CPUS][SAMPLES], took_n[CPUS];
static void sample(u32 i, u64 t) { took[i][took_n[i]++ % SAMPLES] = t > 0xFFFFFFFF ? 0xFFFFFFFF : (u32)t; }
// Two processors with one token: each waits asleep for the other's interrupt. Nothing else wakes them, and the interrupt is the token: it
// is never sent again before it was taken. how: 0 at once, 1 after 400 us, when the other one sleeps for good, 2 after some time, 3: nobody
// sleeps, and the own timer often ends just when the token comes: the processor is outside for one reason while another one turns up, and
// nothing else tells it later taken: read before anybody may send. A processor that a busy Mac holds up right here would take the first
// token for an old one, and wait for ever
static void pair(u32 i, u32 with, u32 how, u64 taken) {
    if (i < with) goto go;
    while (!stop) {
        if (how == 3) {
            if (armed[i][0] == got[i].n[0]) {
                wrmsr(0x838, (1 + rnd(25)) * 1000);
                armed[i][0]++;
            }
            while (got[i].n[TOKEN - TIMER] == taken && !stop) pause();
        } else
            WAIT(got[i].n[TOKEN - TIMER] != taken) if (stop) break;
        sample(i, got[i].at[TOKEN - TIMER] - box[i].sent_at);
        taken++;
    go:
        if (how == 1)
            spin(400);
        else if (how == 3)
            spin(rnd(25));
        else if (how == 2) {
            u64 t = some_time();
            if (t) spin(t);
        }
        if (stop) break;
        box[with].sent_at = tsc();
        box[with].inbox++;
        sent[with][TOKEN - TIMER][0]++;
        ipi(with, TOKEN);
        box[i].stage++;
    }
}
static u64 early;
static struct {
    u32 n, t[2048];
} late[CPUS][6];
static const u32 lengths[6] = {20, 100, 300, 1000, 3000, 9000};
static void timers(u32 i) { // asleep until the own timer
    while (!stop) {
        u32 k = rnd(100);
        k = k < 25 ? 0 : k < 50 ? 1 : k < 70 ? 2 : k < 90 ? 3 : k < 98 ? 4 : 5;
        u64 d = lengths[k], before = got[i].n[0], t = tsc();
        wrmsr(0x838, d * 1000);
        armed[i][0]++;
        for (;;) {
            cli();
            if (got[i].n[0] != before) {
                sti();
                break;
            }
            box[i].waits++;
            NAP;
        }
        long long l = (long long)(got[i].at[0] - t - d * us);
        if (l <
            -(long long)(us + d * us / 500)) { /* the clock rate is measured with a chip that is looked at from outside: up to 0.1% off */
            __atomic_fetch_add(&early, 1, __ATOMIC_RELAXED);
        }
        late[i][k].t[late[i][k].n++ % 2048] = l < 0 ? 0 : (u32)l;
        box[i].stage++;
    }
}
static volatile u32 *ioapic = (u32 *)(PHYS + 0xFEC00000);
static volatile u32 dev_lock;
static void route(u32 pin, u32 to, u32 v) {
    ioapic[0] = 0x11 + 2 * pin;
    ioapic[4] = to << 24;
    ioapic[0] = 0x10 + 2 * pin;
    ioapic[4] = v;
}
static void lock(volatile u32 *l) {
    while (__atomic_exchange_n(l, 1, __ATOMIC_ACQUIRE)) pause();
}
static void unlock(volatile u32 *l) { __atomic_store_n(l, 0, __ATOMIC_RELEASE); }
static void serial_to(u32 to) { // the chip raises its interrupt while this processor's own OUT is being done
    u64 t = tsc(), b = got[to].n[SERIAL - TIMER];
    lock(&dev_lock);
    outb(0x3F9, 0);
    route(4, to, SERIAL);
    sent[to][SERIAL - TIMER][0]++;
    b = got[to].n[SERIAL - TIMER];
    outb(0x3F9, 2);
    while (got[to].n[SERIAL - TIMER] == b && !failures) {
        if (tsc() - t > STILL * 1000ULL * us) {
            failures++;
            say("LOST: the serial port's interrupt for processor %d, sent by %d\n", (u64)to, (u64)me());
        }
        if (to == me()) sti();
        pause();
    }
    outb(0x3F9, 0);
    unlock(&dev_lock);
}
static struct {
    u8 pad[60];
    volatile u32 over;
} __attribute__((packed, aligned(64))) split[2]; // at 62: over two lines
#define TOKENS                                                                                                                             \
    (CPUS >= 6 ? 2 : 1) // one among the even and one among the odd; with fewer processors only one: two of them at one place could become
                        // one interrupt
static void crowd(
    u32 i, u64 taken) { // all of it at once: tokens as in pair(), timers, interrupts for everybody, devices, and requests to stop from QEMU
    if (i <= TOKENS) goto go;
    while (!stop) {
        if (rnd(3) == 0 && armed[i][0] == got[i].n[0]) {
            wrmsr(0x838, (some_time() + 1) * 1000);
            armed[i][0]++;
        }
        WAIT(got[i].n[TOKEN - TIMER] != taken) if (stop) break;
        sample(i, tsc() - box[i].sent_at);
        taken++;
    go:;
        u64 t = some_time();
        if (t) spin(t);
        if (rnd(16) == 0) serial_to(rnd(2) ? i : 1 + rnd(CPUS - 2));
        if (rnd(40) == 0)
            __asm__ volatile("lock; addl $1, (%0)" : : "r"((u8 *)split + 62) : "memory", "cc"); // QEMU does that with everybody stopped
        if (stop) break;
        u32 to;
        do to = 1 + rnd(CPUS - 2);
        while (to == i || (TOKENS == 2 && ((to ^ i) & 1))); // the last one does other things
        box[to].sent_at = tsc();
        box[to].inbox++;
        sent[to][TOKEN - TIMER][0]++;
        ipi(to, TOKEN);
        box[i].stage++;
    }
}
static u32 names[CPUS];     // the logical ones
static void caller(u32 i) { // an interrupt for all others or for some of them, one that waits in the engine beside one that sleeps and one
                            // at work, and on when each has had it
    while (!stop) {
        u64 b[CPUS], t = some_time();
        spin(t + 1);
        u32 others = ((1u << CPUS) - 1) & ~(1u << i), to = others, dest = 0;
        if (CPUS > 3 && rnd(3))
            to = (rnd(1u << CPUS) | 1u << (1 + rnd(CPUS - 2))) & others &
                 ~1u; // never without one of the sleepers; processor 0 doesn't sleep
        for (u32 k = 0; k < CPUS; k++) {
            b[k] = got[k].n[EVERY - TIMER];
            if (to >> k & 1) {
                sent[k][EVERY - TIMER][0]++;
                dest |= names[k];
            }
        }
        __asm__ volatile("mfence; lfence");
        wrmsr(0x830, to == others ? 3ULL << 18 | EVERY : (u64)dest << 32 | 1u << 11 | EVERY);
        u64 s = tsc();
        for (u32 k = 0; k < CPUS; k++)
            while ((to >> k & 1) && got[k].n[EVERY - TIMER] == b[k]) {
                pause();
                if (tsc() - s > STILL * 1000ULL * us) {
                    failures++;
                    say("LOST: the interrupt for all, on processor %d\n", (u64)k);
                    return;
                }
            }
        box[i].stage++;
    }
}
static void meet(void) {
    u32 s = stage;
    if (__atomic_add_fetch(&here, 1, __ATOMIC_SEQ_CST) == CPUS) {
        here = 0;
        __atomic_store_n(&stage, s + 1, __ATOMIC_SEQ_CST);
    } else
        while (stage == s) pause();
}
static void sort(u32 *a, u32 n) {
    for (u32 g = n / 2; g; g /= 2)
        for (u32 i = g; i < n; i++) {
            u32 v = a[i], j = i;
            for (; j >= g && a[j - g] > v; j -= g) a[j] = a[j - g];
            a[j] = v;
        }
}
static u32 all[CPUS * SAMPLES];
static void ns(const char *what, u32 n) {
    if (!n) return;
    sort(all, n);
    u64 q = 1000;
    say("  %s: median %d ns, 10%% %d, 90%% %d, 99%% %d, longest %d (%d of them)\n", what, all[n / 2] * q / us, all[n / 10] * q / us,
        all[n * 9ULL / 10] * q / us, all[n * 99ULL / 100] * q / us, all[n - 1] * q / us, (u64)n);
}
static void latencies(const char *what) {
    u32 n = 0;
    for (u32 i = 0; i < CPUS; i++) {
        for (u32 k = 0; k < took_n[i] && k < SAMPLES; k++) all[n++] = took[i][k];
        took_n[i] = 0;
    }
    ns(what, n);
}
static void watch(const char *what, u32 first, u32 last, u32 tenths) { // no processor may stand still
    u64 end = tsc() + tenths * 100000 * us, seen[CPUS], since[CPUS], start[CPUS];
    for (u32 i = first; i <= last; i++) {
        start[i] = seen[i] = box[i].stage;
        since[i] = tsc();
    }
    u64 waits = 0;
    for (u32 i = first; i <= last; i++) waits -= box[i].waits;
    while (tsc() < end && !failures) {
        if (what[0] == 'e') {
            spin(rnd(300));
            u32 to = 1 + rnd(CPUS - 1);
            lock(&dev_lock);
            route(2, to, PIT);
            u64 b = got[to].n[PIT - TIMER], t = tsc();
            sent[to][PIT - TIMER][0]++;
            u32 n = 1 + rnd(400);
            outb(0x43, 0x30);
            outb(0x40, (u8)n);
            outb(0x40, (u8)(n >> 8));
            unlock(&dev_lock);
            while (got[to].n[PIT - TIMER] == b) {
                pause();
                if (tsc() - t > STILL * 1000ULL * us) {
                    failures++;
                    say("LOST: the timer chip's interrupt for processor %d\n", (u64)to);
                    break;
                }
            }
        }
        for (u32 i = first; i <= last; i++) {
            u64 s = box[i].stage;
            if (s != seen[i]) {
                seen[i] = s;
                since[i] = tsc();
            } else if (tsc() - since[i] > STILL * 1000ULL * us) {
                failures++;
                say("LOST in \"%s\": processor %d has stood still for %d ms after %d rounds; %d tokens sent to it, %d interrupts taken; timer: %d set, %d taken\n",
                    what, (u64)i, (u64)STILL, s, box[i].inbox, got[i].n[1], armed[i][0], got[i].n[0]);
                break;
            }
        }
        spin(20);
    }
    u64 rounds = 0;
    for (u32 i = first; i <= last; i++) {
        rounds += box[i].stage - start[i];
        waits += box[i].waits;
    }
    stop = 1;
    for (u32 i = 1; i < CPUS; i++) {
        spin(200);
        wrmsr(0x830, (u64)i << 32 | STOP);
    } // whoever sleeps now
    say("%s: %d rounds, %d times asleep\n", what, rounds, waits);
}
static void counts(const char *what) { // every interrupt once
    spin(20000);
    static const char *kind[] = {"timer", "token", "for all", "timer chip", "serial port"};
    for (u32 i = 0; i < CPUS; i++)
        for (u32 k = 0; k < KINDS; k++) {
            u64 s = k ? sent[i][k][0] : armed[i][0], g = got[i].n[k];
            if (s != g) {
                failures++;
                say("WRONG after \"%s\": processor %d took %d interrupts (%s), but %d were sent\n", what, (u64)i, g, kind[k], s);
            }
        }
}
static void start_others(void) {
    memcpy((void *)(PHYS + 0x8000), (void *)(PHYS + 0x100200), 0x200);
    for (int i = 0; i < 3; i++) {
        wrmsr(0x830, i ? 0xC4608 : 0xC4500);
        u64 t = tsc();
        while (tsc() - t < 40000000) pause();
    }
}
void kmain(u64 ram, u64 number) {
    wrmsr(0x1B, rdmsr(0x1B) | 0xC00);
    u32 i = (u32)rdmsr(0x802);
    if (i >= CPUS) leave(8);
    self[i][0] = i;
    wrmsr(0xC0000101, (u64)self[i]);
    u64 cr3;
    __asm__ volatile("mov %%cr3, %0" : "=r"(cr3));
    if (!number) {
        u64 *pml4 = (u64 *)(PHYS + (cr3 & ADDR)), *pdpt = (u64 *)(PHYS + (pml4[PHYS >> 39 & 511] & ADDR));
        pdpt[3] = 3ULL << 30 | 0x93;
        outb(0x21, 0xFF);
        outb(0xA1, 0xFF); // the interrupt chip's registers
        for (int v = 0; v < 256; v++) gate(v, v < 32 ? (void *)on_fault : (void *)on_odd);
        gate(TIMER, on_timer);
        gate(TOKEN, on_token);
        gate(EVERY, on_every);
        gate(PIT, on_pit);
        gate(SERIAL, on_serial);
        gate(STOP, on_stop);
        outb(0x3FC, 8);
        outb(0x3F9, 0);
        outb(0x61, (u8)((inb(0x61) & ~2) | 1));
        us = ~0ULL;
        for (int k = 0; k < 8; k++) {
            outb(0x43, 0xB0);
            outb(0x42, 0x38);
            u64 t = tsc();
            outb(0x42, 0x5D);
            while (!(inb(0x61) & 0x20));
            t = (tsc() - t) / 20000;
            if (t < us) us = t;
        } // 20 ms of the timer chip; a busy Mac can only make that longer
        start_others();
    }
    struct {
        u16 limit;
        u64 base;
    } __attribute__((packed)) d = {sizeof idt - 1, (u64)idt};
    __asm__ volatile("lidt %0" : : "m"(d));
    d.limit = sizeof gdt - 1;
    d.base = (u64)gdt;
    __asm__ volatile("lgdt %0" : : "m"(d)); // the engine takes a processor over when both are the kernel's own
    rnd_state[i][0] = (SEED * 1000003ULL + i + 1) * 0x9E3779B97F4A7C15ULL | 1;
    names[i] = (u32)rdmsr(0x80D);
    wrmsr(0x80F, 0x1FF);
    wrmsr(0x83E, 0xB);
    wrmsr(0x832, TIMER);
    sti(); // the timer counts nanoseconds, once
    static const char *part[] = {"one after the other, at once", "one after the other, asleep", "one after the other, after some time",
        "one after the other, nobody sleeps", "timers", "everything together"};
    for (u32 p = 0; p < 6; p++) {
        if (!(PARTS >> p & 1)) continue;
        meet();
        if (!i) stop = 0;
        u64 taken = got[i].n[TOKEN - TIMER];
        meet();
        u32 last = (CPUS - 1) / 2 * 2;
        if (!i) {
            watch(part[p], 1, p < 4 ? last : CPUS - 1, p < 2 ? TENTHS / 4 : TENTHS);
        } else if (p < 4) {
            if (i <= last) pair(i, (i & 1) ? i + 1 : i - 1, p, taken);
        } else if (p == 4)
            timers(i);
        else if (i == CPUS - 1)
            caller(i);
        else if (CPUS < 4)
            timers(i);
        else
            crowd(i, taken);
        meet();
        if (!i) {
            counts(part[p]);
            if (p == 4) {
                if (early) {
                    failures++;
                    say("WRONG: %d timers came early\n", early);
                }
                for (u32 k = 0; k < 6; k++) {
                    u32 n = 0;
                    for (u32 c = 1; c < CPUS; c++)
                        for (u32 j = 0; j < late[c][k].n && j < 2048; j++) all[n++] = late[c][k].t[j];
                    say("  %d us", (u64)lengths[k]);
                    ns(" timer, how late", n);
                    if (LATE && n && all[n / 2] > LATE * us) {
                        failures++;
                        say("LATE: more than %d us for a timer of %d us\n", (u64)LATE, (u64)lengths[k]);
                    }
                }
            } else
                latencies(p < 5 ? "from the sender to the handler" : "from the sender to the end of the wait");
        }
        if (failures) {
            if (!i) {
                say("END: FAIL\n");
                leave(2);
            }
            for (;;) __asm__ volatile("cli; hlt");
        }
        meet();
    }
#if IDLE
    if (!i) {
        u64 n = 0, e = 0;
        for (u32 k = 0; k < CPUS; k++) {
            n += naps[k];
            e += nothing[k];
        }
        say("sleeps in the register: %d, ended with nothing to take: %d\n", n, e);
    }
#endif
    if (!i) {
        say("END: %s\n", failures ? "FAIL" : "PASS");
        leave(failures ? 2 : 0);
    }
    for (;;) __asm__ volatile("cli; hlt");
}
__asm__(
    ".text\n.globl _kstart\n_kstart:\n movq %rsi, %rcx\n incq %rcx\n shlq $15, %rcx\n leaq _stacks(%rip), %rsp\n addq %rcx, %rsp\n call _kmain\n");
