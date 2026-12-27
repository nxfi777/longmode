// One processor stops all others with non-maskable interrupts and lets them go again, over and over, as Windows does when a debugger
// breaks in, when it goes on after a breakpoint and when it writes a crash dump. Such an interrupt has to arrive whatever the other one is
// doing: asleep, at work, with interrupts on or off, or just coming back from the last one. Each has to be taken once.
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef unsigned long long u64;
#ifndef CPUS
#define CPUS 4
#endif
#ifndef SEED
#define SEED 1
#endif
#ifndef TENTHS // how long each part takes
#define TENTHS 20
#endif
#ifndef STILL // how long one may take to arrive, in ms
#define STILL 2000
#endif
#ifndef PARTS // which ways, a bit each; the one after the last: all of them in turns
#define PARTS ~0u
#endif
#ifndef LOOP // only this one of the endless loops, 0 to 18
#define LOOP -1
#endif
#ifndef IDLE // 1: they also sleep in Hyper-V's guest idle register
#define IDLE 0
#endif
#define PHYS 0xFFFF880000000000ULL
#define ADDR 0x000FFFFFFFFFF000ULL
enum { TIMER = 0x40 };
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
void *memcpy(void *d, const void *s, u64 n) {
    u8 *p = d;
    const u8 *q = s;
    while (n--) *p++ = *q++;
    return d;
}
static void say(const char *f, ...) {
    __builtin_va_list a;
    __builtin_va_start(a, f);
    for (; *f; f++) {
        if (*f != '%') {
            outb(0xE9, (u8)*f);
            continue;
        }
        if (*++f == 's') {
            const char *s = __builtin_va_arg(a, const char *);
            while (*s) outb(0xE9, (u8)*s++);
        } else {
            u64 v = __builtin_va_arg(a, u64);
            char b[24];
            int n = 0;
            u32 r = *f == 'x' ? 16 : 10;
            do b[n++] = "0123456789abcdef"[v % r];
            while (v /= r);
            while (n) outb(0xE9, (u8)b[--n]);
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
    volatile u64 taken, at, inside, ticks, what, turns, pad[10];
} on[CPUS] __attribute__((aligned(128)));
static volatile u64 let_go __attribute__((aligned(128))); // how many of them may end
static volatile u32 here, stage, failures;
static volatile u64 stop, us; // us: time stamps in a microsecond
static inline u32 me(void) {
    u32 v;
    __asm__ volatile("movl %%gs:0, %0" : "=r"(v));
    return v;
}
// Windows parks the other processors in a jump to itself before it restarts after a crash. Only the handler ends these, by where it returns to.
#define ENDLESS 19
extern const u8 endless[], endless_end[];
__asm__(".text\n.p2align 4\n_endless:\n" // each 16 bytes long
        "jmp .\n ret\n .p2align 4, 0xCC\n"
        ".byte 0x66, 0x90\n jmp .\n ret\n .p2align 4, 0xCC\n"
        "1: nop\n jmp 1b\n ret\n .p2align 4, 0xCC\n"
        "2: jmp 3f\n nop\n nop\n 3: jmp 2b\n ret\n .p2align 4, 0xCC\n"
        "stc\n 4: jc 4b\n ret\n .p2align 4, 0xCC\n"
        "5: nop\n jmp 6f\n ret\n .p2align 4, 0xCC\n 6: nop\n jmp 5b\n ret\n .p2align 4, 0xCC\n"
        "7: .rept 11\n nop\n jmp .+15\n ret\n .p2align 4, 0xCC\n .endr\n nop\n jmp 7b\n ret\n .p2align 4, 0xCC\n" // a ring of twelve
        "_endless_end:\n");
static const u8 endless_ret[ENDLESS] = {2, 4, 3, 6, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 6};
static u64 in_loop[CPUS];
static volatile u64 stood[CPUS]; // where the last one found it
__attribute__((interrupt, target("general-regs-only"))) static void on_nmi(void *f) {
    u32 i = me();
    volatile u64 *from = f; // volatile: or the compiler takes the change for a useless one
    stood[i] = *from;
    if (*from >= (u64)endless && *from < (u64)endless_end) {
        u32 k = (u32)((*from - (u64)endless) / 16);
        if (((*from - (u64)endless) & 15) < endless_ret[k]) in_loop[i]++;
        *from = (u64)endless + 16 * k + endless_ret[k];
    }
    on[i].at = tsc();
    if (on[i].inside) {
        failures++;
        say("WRONG: one inside the other, on processor %d\n", (u64)i);
    }
    on[i].inside = 1;
    u64 n = ++on[i].taken;
    while (let_go < n && !failures) pause();
    on[i].inside = 0;
}
__attribute__((interrupt, target("general-regs-only"))) static void on_timer(void *f) {
    on[me()].ticks++;
    wrmsr(0x80B, 0);
}
__attribute__((interrupt, target("general-regs-only"))) static void on_fault(void *f) {
    u64 *p = f;
    say("WRONG: a fault on processor %d: %x %x %x\n", (u64)me(), p[0], p[1], p[2]);
    leave(9);
}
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
// Work that leaves the engine for nothing. Its result is known, so that nothing may be lost when it is stopped in the middle.
static u64 work(u64 a) {
    u64 b = a ^ 0x9E3779B97F4A7C15ULL, c = 1, d = 7, n = 400;
    __asm__("1: addq %1, %0\n rolq $13, %0\n adcq %2, %1\n leaq (%1,%3,4), %2\n xorq %0, %3\n sbbq $3, %3\n rorq $7, %1\n decq %4\n jnz 1b\n"
            : "+r"(a), "+r"(b), "+r"(c), "+r"(d), "+r"(n)
            :
            : "cc");
    return a ^ b ^ c ^ d;
}

enum { ASLEEP, ASLEEP_OFF, BUSY, BUSY_OFF, DEVICE, DEVICE_OFF, TICKS, JUMP, JUMP_OFF, JUMP_TICKS, REGISTER, REGISTER_OFF, WAYS, OUT };
static const char *const ways[WAYS + 2] = {"asleep", "asleep with interrupts off", "at work", "at work with interrupts off", "at work after a device access",
    "at work with interrupts off after a device access", "at work with a timer", "in a jump to itself", "in a jump to itself with interrupts off",
    "in a jump to itself with a timer", "in the idle register", "in the idle register with interrupts off", "", "out already"};
static void other(u32 i, u32 only) { // until stop: each way until the next one has come
    static u64 right;
    u64 r = work(5);
    if (!right) right = r;
    while (!stop && !failures) {
        u32 w = only < WAYS ? only : rnd(IDLE ? WAYS : REGISTER);
        u64 n = on[i].taken, a, d;
        on[i].what = w;
        on[i].turns++;
        cli();
        if (w == DEVICE || w == DEVICE_OFF) { // one call out of the engine, and none after it
            u32 k = rnd(4);
            for (u32 j = 0; j < k; j++) work(j);
            inb(0x61);
        }
        if (w == TICKS || w == JUMP_TICKS) wrmsr(0x838, 20000 + rnd(60000)); // it goes off again and again
        if (w == BUSY || w == DEVICE || w == TICKS || w == JUMP || w == JUMP_TICKS) sti();
        if (w == ASLEEP)
            __asm__ volatile("sti; hlt");
        else if (w == ASLEEP_OFF)
            __asm__ volatile("hlt");
        else if (w == JUMP || w == JUMP_OFF || w == JUMP_TICKS)
            ((void (*)(void))(endless + 16 * (LOOP < 0 ? rnd(ENDLESS) : LOOP)))();
        else if (w == REGISTER)
            __asm__ volatile("sti; rdmsr" : "=a"(a), "=d"(d) : "c"(0x400000F0) : "memory", "cc");
        else if (w == REGISTER_OFF)
            __asm__ volatile("rdmsr" : "=a"(a), "=d"(d) : "c"(0x400000F0) : "memory", "cc");
        else
            while (on[i].taken == n && !stop && !failures)
                if (work(5) != right) {
                    failures++;
                    say("WRONG: a result, on processor %d\n", (u64)i);
                }
        if (w == TICKS || w == JUMP_TICKS) wrmsr(0x838, 0);
        sti();
    }
    on[i].what = OUT;
}
static u64 sent, slowest, all_time;
static void round_of(u64 held, u64 after) { // everybody stops, and goes on
    u64 t = tsc();
    sent++;
    __asm__ volatile("mfence; lfence");
    wrmsr(0x830, 3ULL << 18 | 1 << 14 | 4 << 8); // to all others
    for (u32 k = 1; k < CPUS; k++)
        while (on[k].taken < sent) {
            pause();
            if (failures) return;
            if (tsc() - t > STILL * 1000ULL * us) {
                failures++;
                say("LOST: number %d, for processor %d, which was %s\n", sent, (u64)k, ways[on[k].what]);
                return;
            }
        }
    t = tsc() - t;
    all_time += t;
    if (t > slowest) slowest = t;
    if (held) spin(held);
    let_go = sent;
    if (after) spin(after);
}
static void meet(void) {
    u32 s = stage;
    if (__atomic_add_fetch(&here, 1, __ATOMIC_SEQ_CST) == CPUS) {
        here = 0;
        __atomic_store_n(&stage, s + 1, __ATOMIC_SEQ_CST);
    } else
        while (stage == s) pause();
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
        outb(0x21, 0xFF);
        outb(0xA1, 0xFF);
        for (int v = 0; v < 256; v++) gate(v, (void *)on_fault);
        gate(2, on_nmi);
        gate(TIMER, on_timer);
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
    wrmsr(0x80F, 0x1FF);
    wrmsr(0x83E, 0xB);
    wrmsr(0x832, 1 << 17 | TIMER);
    sti(); // the timer goes off again and again, in nanoseconds
    for (u32 p = 0; p <= WAYS; p++) { // each way for itself, then all of them
        if ((!IDLE && (p == REGISTER || p == REGISTER_OFF)) || !(PARTS >> p & 1)) continue;
        meet();
        if (!i) stop = 0;
        on[i].what = WAYS;
        meet();
        if (i)
            other(i, p);
        else {
            u64 first = sent, end = tsc() + TENTHS * 100000ULL * us * (p == WAYS ? 3 : 1);
            slowest = all_time = 0;
            spin(500);
            while (tsc() < end && !failures) {
                u32 k = rnd(8);
                round_of(rnd(4) ? 0 : rnd(20), k < 2 ? 0 : k < 6 ? rnd(30) : rnd(300)); // most of them just when the others come back from the last one
            }
            stop = 1;
            for (u32 k = 1; k < CPUS && !failures; k++)
                for (u64 t = tsc(); on[k].what != OUT && !failures; round_of(0, 5)) // whoever sleeps or jumps now
                    if (tsc() - t > STILL * 1000ULL * us) {
                        failures++;
                        say("WRONG: processor %d doesn't come out; it was %s, at %x\n", (u64)k, ways[on[k].what], stood[k]);
                    }
            say("%s: %d times, %d ns until the last one had it, at most %d us\n", p < WAYS ? ways[p] : "in turns", sent - first,
                sent > first ? all_time * 1000 / us / (sent - first) : 0, slowest / us);
            spin(2000);
            for (u32 k = 1; k < CPUS && !failures; k++)
                if (on[k].taken != sent) {
                    failures++;
                    say("WRONG: processor %d took %d, but %d were sent\n", (u64)k, on[k].taken, sent);
                }
            if (failures) {
                say("END: FAIL\n");
                leave(2);
            }
        }
        if (failures)
            for (;;) __asm__ volatile("cli; hlt");
        meet();
    }
    if (!i) {
        say("END: PASS\n");
        leave(0);
    }
    for (;;) __asm__ volatile("cli; hlt");
}
__asm__(
    ".text\n.globl _kstart\n_kstart:\n movq %rsi, %rcx\n incq %rcx\n shlq $15, %rcx\n leaq _stacks(%rip), %rsp\n addq %rcx, %rsp\n call _kmain\n");
