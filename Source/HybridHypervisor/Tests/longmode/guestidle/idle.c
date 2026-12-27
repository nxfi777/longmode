// Reading Hyper-V's guest idle register (0x400000F0) by itself, beside hlt: what wakes it and what doesn't, where the processor goes on,
// and that nothing else changes. Processor 0 sleeps and looks, processor 1 does what it is told meanwhile. On QEMU's own emulator the
// register is over at once (EARLY): there it is asked again until the interrupt is there.
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef unsigned long long u64;
#ifndef EARLY
#define EARLY 0
#endif
#ifndef ROUNDS
#define ROUNDS 40
#endif
#ifndef LATEST // how much longer than asked for a sleep may take, us: only against one that isn't woken at all
#define LATEST 400000
#endif
#define PHYS 0xFFFF880000000000ULL
#define ADDR 0x000FFFFFFFFFF000ULL
#define IDLE 0x400000F0u
enum { TIMER, SELF, OTHER, PIT, SYN, HIGH, OLD, NMI, KINDS };
static const u8 vec[KINDS] = {0x40, 0x41, 0x42, 0x43, 0x44, 0x70, 0x58, 2};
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
static inline void cr8(u64 v) { __asm__ volatile("movq %0, %%cr8" : : "r"(v)); }
#define pause() __asm__ volatile("pause")
#define cli() __asm__ volatile("cli")
#define open() __asm__ volatile("sti; nop; nop; cli") // whatever is there comes in between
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
u8 stacks[3][32768] __attribute__((aligned(16)));

static u64 us, checks, failures, gp_skip;
static volatile u64 n[KINDS], rip[KINDS], n_gp, n_db, db_rip;
#define CHECK(ok, ...)                                                                                                                     \
    do {                                                                                                                                   \
        checks++;                                                                                                                          \
        if (!(ok)) {                                                                                                                       \
            failures++;                                                                                                                    \
            if (failures < 30) {                                                                                                           \
                say("WRONG (%s, %s): ", part, form[how].name);                                                                             \
                say(__VA_ARGS__);                                                                                                          \
                say("\n");                                                                                                                 \
            }                                                                                                                              \
        }                                                                                                                                  \
    } while (0)
#define HANDLER(name, k, end)                                                                                                              \
    __attribute__((interrupt, target("general-regs-only"))) static void name(void *f) {                                                    \
        rip[k] = *(u64 *)f;                                                                                                                \
        n[k]++;                                                                                                                            \
        end;                                                                                                                               \
    }
HANDLER(on_timer, TIMER, wrmsr(0x80B, 0))
HANDLER(on_self, SELF, wrmsr(0x80B, 0)) HANDLER(on_other, OTHER, wrmsr(0x80B, 0)) HANDLER(on_pit, PIT, wrmsr(0x80B, 0))
    HANDLER(on_syn, SYN, wrmsr(0x80B, 0)) HANDLER(on_high, HIGH, wrmsr(0x80B, 0))
        HANDLER(on_old, OLD, outb(0x20, 0x20)) static volatile u64 n_other;
__attribute__((interrupt, target("general-regs-only"))) static void on_nmi(void *f) {
    if (rdmsr(0x802)) {
        n_other++;
        return;
    }
    rip[NMI] = *(u64 *)f;
    n[NMI]++;
}
__attribute__((interrupt, target("general-regs-only"))) static void on_gp(void *f, u64 e) {
    n_gp++;
    if (!gp_skip) {
        say("a fault: %x at %x\n", e, *(u64 *)f);
        leave(9);
    }
    *(volatile u64 *)f += gp_skip;
}
__attribute__((interrupt, target("general-regs-only"))) static void on_db(void *f) {
    db_rip = *(u64 *)f;
    n_db++;
    ((volatile u64 *)f)[2] &= ~0x100ULL;
    __asm__ volatile("movq %0, %%dr6" : : "r"(0xFFFF0FF0ULL));
}
__attribute__((interrupt, target("general-regs-only"))) static void on_fault(void *f) {
    u64 *p = f;
    say("a fault: %x %x %x\n", p[0], p[1], p[2]);
    leave(9);
}
__attribute__((interrupt, target("general-regs-only"))) static void on_odd(void *f) {
    say("an interrupt nobody sent\n");
    failures++;
    wrmsr(0x80B, 0);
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

// All registers go in as given and come back as they are behind the instruction.
typedef struct {
    u64 g[16], flags, pad[15];
    u8 fx[512];
} Regs; // g: rax rcx rdx rbx rsp rbp rsi rdi r8..r15
Regs in __attribute__((aligned(64))), out __attribute__((aligned(64)));
u64 where, kept_rsp, kept_rdi;
void asleep(void);
#define FORM(l) extern u8 l[], l##_next[]
FORM(f_hlt);
FORM(f_idle);
FORM(f_open);
FORM(f_rexw);
FORM(f_end);
FORM(f_split);
FORM(f_live);
FORM(f_step);
FORM(f_resume);
u64 resume_flags, resume_at, resume_rsp;
extern u8 f_none[];
static const struct {
    const char *name;
    u8 *at, *next;
    u8 opens, idle, length, soon;
} form[] = { // soon: may be over at once
    {"hlt", f_hlt, f_hlt_next, 1, 0, 1}, {"the register, interrupts off", f_idle, f_idle_next, 0, 1, 2},
    {"the register behind sti", f_open, f_open_next, 1, 1, 2}, {"with a prefix", f_rexw, f_rexw_next, 0, 1, 3},
    {"at a page's end", f_end, f_end_next, 0, 1, 2}, {"over two pages", f_split, f_split_next, 0, 1, 2},
    {"between arithmetic", f_live, f_live_next, 0, 1, 2}, {"where a debugger resumes", f_resume, f_resume_next, 0, 1, 2, 1}};
#define FORMS (sizeof form / sizeof form[0])
__asm__(
    ".text\n.globl _asleep\n_asleep:\n pushq %rbx\n pushq %rbp\n pushq %r12\n pushq %r13\n pushq %r14\n pushq %r15\n movq %rsp, _kept_rsp(%rip)\n leaq _in(%rip), %rdi\n fxrstor64 256(%rdi)\n pushq 128(%rdi)\n popfq\n"
    " movq 0(%rdi), %rax\n movq 8(%rdi), %rcx\n movq 16(%rdi), %rdx\n movq 24(%rdi), %rbx\n movq 40(%rdi), %rbp\n movq 48(%rdi), %rsi\n movq 64(%rdi), %r8\n movq 72(%rdi), %r9\n movq 80(%rdi), %r10\n movq 88(%rdi), %r11\n movq 96(%rdi), %r12\n movq 104(%rdi), %r13\n movq 112(%rdi), %r14\n movq 120(%rdi), %r15\n movq 56(%rdi), %rdi\n jmpq *_where(%rip)\n"
    "back:\n movq %rdi, _kept_rdi(%rip)\n leaq _out(%rip), %rdi\n movq %rax, 0(%rdi)\n movq %rcx, 8(%rdi)\n movq %rdx, 16(%rdi)\n movq %rbx, 24(%rdi)\n movq %rsp, 32(%rdi)\n movq %rbp, 40(%rdi)\n movq %rsi, 48(%rdi)\n movq %r8, 64(%rdi)\n movq %r9, 72(%rdi)\n movq %r10, 80(%rdi)\n movq %r11, 88(%rdi)\n movq %r12, 96(%rdi)\n movq %r13, 104(%rdi)\n movq %r14, 112(%rdi)\n movq %r15, 120(%rdi)\n movq _kept_rdi(%rip), %rax\n movq %rax, 56(%rdi)\n"
    " pushfq\n popq 128(%rdi)\n cli\n cld\n fxsave64 256(%rdi)\n fninit\n popq %r15\n popq %r14\n popq %r13\n popq %r12\n popq %rbp\n popq %rbx\n ret\n"
    ".globl _f_hlt, _f_hlt_next, _f_idle, _f_idle_next, _f_open, _f_open_next, _f_rexw, _f_rexw_next, _f_end, _f_end_next, _f_split, _f_split_next, _f_live, _f_live_next, _f_step, _f_step_next, _f_none\n"
    "_f_hlt:\n sti\n hlt\n_f_hlt_next:\n jmp back\n_f_idle:\n rdmsr\n_f_idle_next:\n jmp back\n_f_open:\n sti\n rdmsr\n_f_open_next:\n jmp back\n_f_rexw:\n .byte 0x48, 0x0f, 0x32\n_f_rexw_next:\n jmp back\n"
    ".p2align 12, 0x90\n .space 4094, 0x90\n_f_end:\n rdmsr\n_f_end_next:\n jmp back\n .p2align 12, 0x90\n .space 4095, 0x90\n_f_split:\n rdmsr\n_f_split_next:\n jmp back\n");
#define BEFORE " fldpi\n fld1\n faddp\n paddq %xmm1, %xmm0\n addps %xmm3, %xmm2\n addb $0x7f, %bl\n"
#define AFTER " setc %r8b\n seto %r9b\n fld1\n faddp\n mulps %xmm3, %xmm2\n psubq %xmm1, %xmm4\n jmp back\n"
__asm__(
    ".text\n_f_live:\n" BEFORE " rdmsr\n_f_live_next:\n" AFTER "_f_none:\n" BEFORE
    " movl $0, %eax\n movl $0, %edx\n" AFTER // the same without it
    ".globl _f_resume, _f_resume_next\n_f_resume:\n movq %rsp, _resume_rsp(%rip)\n pushq $0x10\n pushq _resume_rsp(%rip)\n pushq _resume_flags(%rip)\n pushq $8\n pushq _resume_at(%rip)\n iretq\n .p2align 4\nresume_here:\n rdmsr\n_f_resume_next:\n jmp back\n"
    "_f_step:\n pushfq\n orl $0x100, (%rsp)\n popfq\n rdmsr\n_f_step_next:\n jmp back\n");

static u64 seed = 88172645463325252ULL;
static u64 rnd(void) {
    seed ^= seed << 13;
    seed ^= seed >> 7;
    seed ^= seed << 17;
    return seed;
}
static const char *part = "";
static u64 from;
static void fill(void) { // anything in every register
    u8 *p = (u8 *)&in;
    for (u32 i = 0; i < sizeof in; i++) p[i] = (u8)(rnd() >> 24);
    from = 0;
    in.g[1] = rnd() << 32 | IDLE;
    in.flags = 2 | (rnd() & 0x8D5) | (rnd() & 1 ? 0x400 : 0);
    __asm__ volatile("fninit; fxsave64 %0" : "=m"(*(u8(*)[512])in.fx));
    *(u16 *)(in.fx + 2) = (u16)((rnd() & 7) << 11);
    in.fx[4] = 0xFF;
    in.fx[5] = in.fx[6] = in.fx[7] = 0;
    *(u32 *)(in.fx + 24) = 0x1F80 | (rnd() & 1 ? 0x8000 : 0) | (u32)(rnd() & 3) << 13; // what is allowed in the control words
    for (u32 i = 0; i < 8; i++) {
        u64 *f = (u64 *)(in.fx + 32 + 16 * i);
        f[0] = rnd() | 1ULL << 63;
        f[1] = 0x3FFF;
    }
    for (u32 i = 0; i < 32; i++) ((u64 *)(in.fx + 160))[i] = 0x3F8000003F800000ULL | (rnd() & 0x007FFFFF007FFFFFULL);
}
static Regs want;
static u64 slept, old[KINDS], in_time, before_it;
static u32 how, over_soon;
static u64 came(void) {
    u64 c = 0;
    for (u32 i = 0; i < KINDS; i++) c += n[i] - old[i];
    return c;
}
extern u8 resume_here[] __asm__("resume_here");
static void go(void) {
    over_soon = (EARLY && form[how].idle) || form[how].soon;
    resume_flags = in.flags | 0x10000;
    resume_at = (u64)resume_here;
    if (form[how].soon) {
        __asm__ volatile("movq %0, %%dr0; movq %1, %%dr7" : : "r"(0x7FFF0000ULL), "r"(0x402ULL));
    } // a program's breakpoint: only then the flag matters
#ifdef TRACE
    say("[%s, %s]\n", part, form[how].name);
#endif
    where = (u64)form[how].at;
    for (u32 i = 0; i < KINDS; i++) old[i] = n[i];
    asleep();
    slept = tsc() - from;
    if (over_soon)
        while (!came()) {
            open();
            if (!came()) asleep();
        }
    if (form[how].soon) __asm__ volatile("movq %0, %%dr7" : : "r"(0x400ULL));
}
static void expect(
    u32 k, u64 least) { // k once and nothing else, not before interrupts were on, and the processor went on right behind the instruction
    if (!over_soon) {
        if (form[how].opens || k == NMI) {
            CHECK(n[k] == old[k] + 1, "it went on after %d interrupts", came());
            CHECK(rip[k] == (u64)form[how].next, "the interrupt came at %x, not at %x", rip[k], (u64)form[how].next);
        } else
            CHECK(came() == 0, "%d interrupts were taken with interrupts off", came());
        CHECK(slept + us + least * us / 500 >= least * us, "over after %d of %d us", slept / us,
            least); // the clock rate is measured with a chip that is looked at from outside: up to 0.1% off
        CHECK(slept <= (least + LATEST) * us, "over only after %d of %d us", slept / us, least);
    }
    open();
    CHECK(n[k] == old[k] + 1 && came() == 1, "%d of the expected interrupts, %d in all", n[k] - old[k], came());
    want = in;
    if (form[how].idle) want.g[0] = want.g[2] = 0;
    want.g[4] = kept_rsp;
    want.flags = in.flags | (form[how].opens ? 0x200 : 0);
    u32 skip = 0;
    if (form[how].at == f_live) {
        Regs o = out;
        u64 sp = kept_rsp;
        where = (u64)f_none;
        asleep();
        want = out;
        want.g[4] = sp;
        out = o;
        skip = 1;
    }
    for (u32 i = 0; i < 16; i++) CHECK(out.g[i] == want.g[i], "register %d is %x, not %x", (u64)i, out.g[i], want.g[i]);
    CHECK(out.flags == want.flags, "the flags are %x, not %x", out.flags, want.flags);
    for (u32 i = 0; i < 52; i++)
        if (!(skip && (i == 1 || i == 2 ||
                          (i == 0 && ((u16 *)out.fx)[0] == ((u16 *)want.fx)[0] && ((u16 *)out.fx)[1] == ((u16 *)want.fx)[1] &&
                              out.fx[4] == want.fx[4])))) // where the last x87 instruction was
            CHECK(((u64 *)out.fx)[i] == ((u64 *)want.fx)[i], "floating point state %d is %x, not %x", (u64)i * 8, ((u64 *)out.fx)[i],
                ((u64 *)want.fx)[i]);
}
static struct {
    volatile u64 seq, done, kind, delay, icr, stop, blocks;
} order __attribute__((aligned(128)));
static void spin(u64 micro) {
    u64 t = tsc(), d = micro * us;
    while (tsc() - t < d) pause();
}
static void tell(u64 kind, u64 delay, u64 icr) {
    order.kind = kind;
    order.delay = delay;
    order.icr = icr;
    order.stop = 0;
    __atomic_store_n(&order.seq, order.seq + 1, __ATOMIC_SEQ_CST);
}
static void told(void) {
    order.stop = 1;
    while (order.done != order.seq) pause();
}
static void outside(void) { // the engine leaves x87 with an exception unmasked to QEMU
    static const u16 open = 0x37E, usual = 0x37F;
    __asm__ volatile("fninit; fldcw %0; fld1; fld1; faddp; fstp %%st(0); fldcw %1" : : "m"(open), "m"(usual));
}
static void helper(void) {
    u64 at = 64ULL << 20;
    for (;;) {
        while (order.seq == order.done) pause();
        spin(order.delay);
        if (order.kind == 0) {
            __asm__ volatile("mfence; lfence");
            wrmsr(0x830, order.icr);
        } else if (order.kind == 1)
            while (!order.stop) {
                wrmsr(0x830, 1ULL << 32 | 0x400);
                spin(50);
            } // its own interrupts of that kind run in QEMU, which stops the others for each once, to forget its code
        else
            while (!order.stop) {
                u8 *p = (u8 *)(PHYS + at);
                for (u32 k = 0; k < 40; k++) {
                    p[5 * k] = 0x05;
                    *(u32 *)(p + 5 * k + 1) = (u32)at * 77 + k * 0x1234567;
                }
                p[200] = 0xC3;
                __asm__ volatile("call *%0" : : "r"(p) : "eax", "cc", "memory");
                order.blocks++;
                at = at + 208 < 900ULL << 20 ? at + 208 : 64ULL << 20;
            } // new code all the time: the engine's cache fills up
        __atomic_store_n(&order.done, order.seq, __ATOMIC_SEQ_CST);
    }
}
static volatile u32 *ioapic = (u32 *)(PHYS + 0xFEC00000);
static void route(u32 pin, u32 v) {
    ioapic[0] = 0x11 + 2 * pin;
    ioapic[4] = 0;
    ioapic[0] = 0x10 + 2 * pin;
    ioapic[4] = v;
}
static void chip(u64 micro) {
    u32 c = (u32)(micro * 1193182 / 1000000) + 1;
    outb(0x43, 0x30);
    outb(0x40, (u8)c);
    outb(0x40, (u8)(c >> 8));
}
static void old_chip(void) { // from its beginning: nothing latched, everything masked
    static const u8 pic[][2] = {{0x43, 0x30}, {0x20, 0x11}, {0xA0, 0x11}, {0x21, 0x58}, {0xA1, 0x60}, {0x21, 4}, {0xA1, 2}, {0x21, 1},
        {0xA1, 1}, {0x21, 0xFF}, {0xA1, 0xFF}};
    for (u32 k = 0; k < sizeof pic / 2; k++) outb(pic[k][0], pic[k][1]);
}
static void start_others(void) {
    memcpy((void *)(PHYS + 0x8000), (void *)(PHYS + 0x100200), 0x200);
    for (int i = 0; i < 3; i++) {
        wrmsr(0x830, i ? 0xC4608 : 0xC4500);
        u64 t = tsc();
        while (tsc() - t < 40000000) pause();
    }
}
static void cpuid(u32 l, u32 *r) { __asm__ volatile("cpuid" : "=a"(r[0]), "=b"(r[1]), "=c"(r[2]), "=d"(r[3]) : "a"(l), "c"(0)); }
void kmain(u64 ram, u64 number) {
    wrmsr(0x1B, rdmsr(0x1B) | 0xC00);
    u32 i = (u32)rdmsr(0x802);
    u64 cr3;
    __asm__ volatile("mov %%cr3, %0" : "=r"(cr3));
    if (!i) {
        u64 *pml4 = (u64 *)(PHYS + (cr3 & ADDR)), *pdpt = (u64 *)(PHYS + (pml4[PHYS >> 39 & 511] & ADDR));
        pdpt[3] = 3ULL << 30 | 0x93;
        for (int v = 0; v < 256; v++) gate(v, v < 32 ? (void *)on_fault : (void *)on_odd);
        gate(1, on_db);
        gate(2, on_nmi);
        gate(13, on_gp);
        static void *const h[] = {on_timer, on_self, on_other, on_pit, on_syn, on_high, on_old};
        for (u32 k = 0; k < NMI; k++) gate(vec[k], h[k]);
        old_chip();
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
    }
    struct {
        u16 limit;
        u64 base;
    } __attribute__((packed)) d = {sizeof idt - 1, (u64)idt};
    __asm__ volatile("lidt %0" : : "m"(d));
    d.limit = sizeof gdt - 1;
    d.base = (u64)gdt;
    __asm__ volatile("lgdt %0" : : "m"(d)); // the engine takes a processor over when both are the kernel's own
    wrmsr(0x80F, 0x1FF);
    wrmsr(0x83E, 0xB);
    wrmsr(0x832, vec[TIMER]); // the timer counts nanoseconds, once
    if (i) helper();
    start_others();
    u32 r[4];
    cpuid(0x40000003, r);
    u32 access = r[0] >> 10 & 1, there = r[3] >> 5 & 1, forms = FORMS;
    CHECK(access == there, "only one of the two bits is set: %x %x", (u64)r[0], (u64)r[3]);
    if (!EARLY && !there) {
        gp_skip = 2;
        u64 g = n_gp;
        rdmsr(IDLE);
        CHECK(n_gp == g + 1, "the register isn't announced and doesn't fault");
        gp_skip = 0;
        forms = 1;
    }
    if (!EARLY) {
        gp_skip = 2;
        u64 g = n_gp;
        rdmsr(IDLE + 1);
        CHECK(n_gp == g + 1, "the register behind it doesn't fault");
        wrmsr(IDLE, 0);
        CHECK(n_gp == g + 2, "it can be written");
        gp_skip = 0;
    }
    say(there ? "the register is announced\n" : "the register is not announced\n");
    static const u16 times[] = {5, 20, 100, 300, 2000};
    for (u32 round = 0; round < ROUNDS && failures < 30; round++)
        for (how = 0; how < forms; how++) {
            u32 t = times[round % 5];
            part = "an interrupt is there already";
            fill();
            from = tsc();
            wrmsr(0x83F, vec[SELF]);
            go();
            expect(SELF, 0);
            part = "its own timer";
            fill();
            from = tsc();
            wrmsr(0x838, t * 1000);
            go();
            expect(TIMER, t);
            part = "the synthetic timer";
            fill();
            wrmsr(0x400000B0, 1 << 12 | vec[SYN] << 4 | 1 << 3);
            from = tsc();
            wrmsr(0x400000B1, rdmsr(0x40000020) + t * 10);
            go();
            expect(SYN, t);
            part = "another processor";
            fill();
            from = tsc();
            tell(0, t, vec[OTHER]);
            go();
            expect(OTHER, t);
            told();
            part = "an interrupt that can't be held back";
            fill();
            wrmsr(0x838, 300000000);
            from = tsc();
            tell(0, 400 + t, 0x400);
            go(); // it isn't kept for a processor that isn't asleep yet: then the timer ends this
            if (n[NMI] != old[NMI]) {
                wrmsr(0x838, 0);
                expect(NMI, 0);
                in_time++;
            } else {
                open();
                before_it++;
            }
            told();
            part = "the timer chip";
            fill();
            route(2, vec[PIT]);
            from = tsc();
            chip(t);
            go();
            expect(PIT, 0);
            route(2, 0x10000);
            part = "the timer chip through the old interrupt chip";
            fill();
            old_chip();
            wrmsr(0x835, 0x700);
            outside(); /* the engine tells QEMU of that register at the next stop only */
            outb(0x21, 0xFE);
            from = tsc();
            chip(t);
            go();
            expect(OLD, 0);
            outb(0x21, 0xFF);
            wrmsr(0x835, 0x10000);
            part = "one is held back by its priority";
            fill();
            cr8(5);
            wrmsr(0x83F, vec[SELF]);
            wrmsr(0x832, vec[HIGH]);
            from = tsc();
            wrmsr(0x838, 500000);
            go();
            expect(HIGH, 500);
            cr8(0);
            open();
            CHECK(came() == 2 && n[SELF] == old[SELF] + 1, "the one held back came %d times", n[SELF] - old[SELF]);
            wrmsr(0x832, vec[TIMER]);
            part = "stopped from outside meanwhile";
            fill();
            tell(1, 0, 0);
            from = tsc();
            wrmsr(0x838, 2000000);
            go();
            expect(TIMER, 2000);
            told();
            part = "the engine's code cache fills up meanwhile";
            fill();
            tell(2, 0, 0);
            from = tsc();
            wrmsr(0x838, 4000000);
            go();
            expect(TIMER, 4000);
            told();
            if (how == 1) {
                part = "one step";
                fill();
                in.flags &= ~0x400ULL;
                wrmsr(0x83F, vec[SELF]);
                where = (u64)f_step;
                for (u32 k = 0; k < KINDS; k++) old[k] = n[k];
                u64 b = n_db;
                asleep();
                CHECK(n_db == b + 1 && db_rip == (u64)f_step_next, "%d steps, at %x and not %x", n_db - b, db_rip, (u64)f_step_next);
                CHECK(came() == 0 && !out.g[0] && !out.g[2], "%d interrupts, %x %x", came(), out.g[0], out.g[2]);
                open();
                CHECK(came() == 1, "%d interrupts afterwards", came());
            }
        }
    part = "all of it";
    how = 0;
    CHECK(in_time > before_it * 9, "too few interrupts that can't be held back while asleep");
    say("%d checks, %d wrong, %d pieces of new code, %d of %d interrupts that can't be held back came while asleep\n", checks, failures,
        order.blocks, in_time, in_time + before_it);
    say("END: %s\n", failures ? "FAIL" : "PASS");
    leave(failures ? 2 : 0);
}
__asm__(
    ".text\n.globl _kstart\n_kstart:\n movq %rsi, %rcx\n incq %rcx\n shlq $15, %rcx\n leaq _stacks(%rip), %rsp\n addq %rcx, %rsp\n call _kmain\n");
