// The same code pages in several address spaces, as DLLs are, and in the kernel's half, where all spaces have them: run by one or more
// processors through direct and indirect calls and jumps, conditional ones, returns, returns to somewhere else, jumps to where a call comes
// back to and falls across a page end, in ring 3 as 64-bit and as 32-bit code and in ring 0, while anybody maps other frames there, takes
// pages away, forbids running them, ages them, changes bits only software reads, writes to the code through three mappings, fills whole
// pages again, uses a frame for something else and gives an address space new tables. Every function writes down which frame, function and
// version it is. What is allowed: between what this processor had been told of before it flushed its TLB and what had been begun when it
// was done.
#include <stdbool.h>
#include <stdint.h>
typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;
#define PHYSMAP 0xFFFF880000000000ULL
#define P 1ULL
#define W 2ULL
#define U 4ULL
#define A 0x20ULL
#define D 0x40ULL
#define NX (1ULL << 63)
#define SOFT (0xE00ULL | 0x7FFULL << 52)
#define ADDR 0x000FFFFFFFFFF000ULL
#ifndef HIGH
#define HIGH 0 // 1: the pages of ring 3 lie where 64-bit Windows has its DLLs, and all of their code is 64-bit
#endif
#define UX (HIGH ? 0x7FF850000000ULL : 0x50000000ULL) // the pages in ring 3
#ifndef KOWN
#define KOWN                                                                                                                               \
    0 // 1: those in ring 0 lie in a part of the kernel's half where address spaces differ, as in Windows' sessions. There are KSETS such
      // parts, and a space gets another one while others are in it
#endif
#define KX (KOWN ? 0xFFFF900090000000ULL : 0xFFFFFFFF90000000ULL) // and in ring 0, for all spaces
#define KSETS 3
#ifndef HVFLUSH
#define HVFLUSH 0 // 1: whoever changes a mapping has Hyper-V flush all TLBs, as Windows does, and nobody else does anything for it
#endif
#ifndef MIDWAY
#define MIDWAY                                                                                                                             \
    0 // 1: some functions in ring 0 wait for changes before they go back to where they were called from; 2: and then flush, so that
      // whatever has been told by then has to be seen, also what had begun before
#endif
#ifndef INTR
#define INTR                                                                                                                               \
    0 // 1: a batch runs with interrupts on: the timer's, at any time, and with SHOOT those that tell of a change. Their handler flushes, so
      // whatever is gone back to has to be the new, but for a number that was already loaded
#endif
#ifndef VM
#define VM 0 // so many processors, which the test starts itself: booted by QEMU, as the app does it
#endif
#define MIDS (INTR ? 48 : 6)
#define NOTES (MIDWAY || INTR)
#ifndef WINDOWS
#define WINDOWS 0 // 1, with HVFLUSH: says it is Windows
#endif
#define DRIVER (UX + 0x1FF000)
#define UDATA 0x60000000ULL // each processor's stack, log and script
#define CPUS 8
#define UHOMES 8 // pages in ring 3
#define KHOMES 4
#define HOMES (UHOMES + KHOMES)
#define VARIANTS 5 // frames that can be at the same place: the same functions, but each says which frame it is in
#define FRAMES (HOMES * VARIANTS)
#define SLOTS 16
#define SPACES 6
#define HIST 256
#define NONE 255
#ifndef ONLY32
#define ONLY32 0 // 1: all of ring 3 runs as 32-bit code
#endif
#ifndef NEWS
#define NEWS 0 // 1: new address spaces four times as often
#endif
#ifndef SHARE_PT
#define SHARE_PT                                                                                                                           \
    0 // 1: spaces 0 and 1, 2 and 3, ... have the table that maps the pages of ring 3 in common, so a change to it is one for both; 2, with
      // HIGH: and the one above it
#endif
#define TWINS (SHARE_PT != 0)
#define TABS (HIGH ? 6 : 4) // tables of a space below its root
#ifndef PROGRAMS
#define PROGRAMS                                                                                                                           \
    0 // so many programs, each run by one address space after another, sometimes by several at once; the thread's and the process's block
      // say which it is, as in 64-bit Windows
#endif
#define TEB (UDATA + 0x40000)
static inline void outb(u16 p, u8 v) { __asm__ volatile("outb %0, %1" : : "a"(v), "Nd"(p)); }
static inline void outl(u16 p, u32 v) { __asm__ volatile("outl %0, %1" : : "a"(v), "Nd"(p)); }
static inline u32 inl(u16 p) {
    u32 v;
    __asm__ volatile("inl %1, %0" : "=a"(v) : "Nd"(p));
    return v;
}
static inline void wrmsr(u32 m, u64 v) { __asm__ volatile("wrmsr" : : "c"(m), "a"((u32)v), "d"((u32)(v >> 32))); }
static inline u64 rdmsr(u32 m) {
    u32 a, d;
    __asm__ volatile("rdmsr" : "=a"(a), "=d"(d) : "c"(m));
    return (u64)d << 32 | a;
}
static inline u64 read_cr3(void) {
    u64 v;
    __asm__ volatile("mov %%cr3, %0" : "=r"(v));
    return v;
}
static inline void write_cr3(u64 v) { __asm__ volatile("mov %0, %%cr3" : : "r"(v) : "memory"); }
static u64 flushes[8 * 8];             // of each processor, on lines of their own
static inline void flush_all(u32 id) { // all of its TLB: CR3 again, or every fourth time global pages out and in again, as Windows does it
    if (++flushes[id * 8] & 3) {
        write_cr3(read_cr3());
        return;
    }
    u64 v;
    __asm__ volatile("mov %%cr4, %0" : "=r"(v));
    __asm__ volatile("mov %0, %%cr4\n mov %1, %%cr4" : : "r"(v ^ 0x80), "r"(v) : "memory");
}
static inline void invlpg(u64 va) { __asm__ volatile("invlpg (%0)" : : "r"(va) : "memory"); }
static inline void pause(void) { __asm__ volatile("pause"); }
void *memset(void *d, int v, unsigned long n) {
    void *p = d;
    __asm__ volatile("rep stosb" : "+D"(p), "+c"(n) : "a"(v) : "memory");
    return d;
}
void *memcpy(void *d, const void *s, unsigned long n) {
    void *p = d;
    __asm__ volatile("rep movsb" : "+D"(p), "+S"(s), "+c"(n) : : "memory");
    return d;
}
static u32 out_lock;
static void puts_(const char *s) {
    while (*s) outb(0xE9, (u8)*s++);
}
static void hex(u64 v) {
    char b[19] = "0x";
    int n = 2, on = 0;
    for (int i = 60; i >= 0; i -= 4) {
        int x = (int)(v >> i) & 15;
        if (x || on || !i) {
            b[n++] = "0123456789abcdef"[x];
            on = 1;
        }
    }
    b[n] = 0;
    puts_(b);
}
static void dec(u64 v) {
    char b[24];
    int n = 23;
    b[n] = 0;
    do b[--n] = (char)('0' + v % 10);
    while (v /= 10);
    puts_(b + n);
}
static void relax(void); // while waiting for anything
static void lock(u32 *l) {
    while (__atomic_exchange_n(l, 1, __ATOMIC_ACQUIRE))
        while (__atomic_load_n(l, __ATOMIC_RELAXED)) relax();
}
static void unlock(u32 *l) { __atomic_store_n(l, 0, __ATOMIC_RELEASE); }
static inline u64 *phys(u64 pa) { return (u64 *)(PHYSMAP + pa); }
static u64 next_frame = 64ULL << 20;
static u64 frame_alloc(void) {
    u64 f = next_frame;
    next_frame += 4096;
    memset(phys(f), 0, 4096);
    return f;
}

// ---- the functions: what is at home h, slot i is the same in all frames that can be there, but for the numbers that say which frame,
// function, part and version it is ----
enum {
    CONST,
    LOOP,
    CALL,
    CALL_IND,
    JUMP,
    JUMP_IND,
    PUSH_RET,
    COND,
    KINDS,
    FALL,
    WAIT,
    ROUNDS_
}; // ROUNDS_: a loop that writes its number down each time round and takes its time
typedef struct {
    u8 kind, th, ti, nops, count;
    bool into;
    u16 at, back, rank, imm[2];
} Fn; // into: goes to where the target's own call comes back to; imm: where its numbers are
static Fn fn[HOMES][SLOTS];
static u8 tail_of[HOMES]; // how many bytes of the page before's last instruction are at the start of this one
static u64 va_of(u32 h) { return h < UHOMES ? UX + ((u64)h << 12) : KX + ((u64)(h - UHOMES) << 12); }
static bool last_home(u32 h) { return h == UHOMES - 1 || h == HOMES - 1; }

#define SNAP (FRAMES * SLOTS * 2)
static u32 c_last[SNAP], c_told[SNAP]; // versions of the numbers in the frames
static u32 c_lock[FRAMES], refs[FRAMES];
#define OUT 0x80000000u // in refs: not to be mapped, somebody uses the frame for something else
static u64 frames[FRAMES];
typedef struct {
    u32 lock, last, told, put;
    u64 pte;
    u8 hist[HIST];
    u8 how[HIST];
} Map; // what is at a home in a space: the frame, or NONE if it can't be run; how it came about, for the messages
static Map maps[SPACES + 1][HOMES];
static struct {
    u64 root, tab[TABS];
    u32 readers, closing;
} spaces[SPACES];
static u32 closers, ncpus, ready, done;
static u64 boot_root, driver_frame, program_frame[PROGRAMS + 1];
static struct {
    u64 tab[3];
} ksets[KSETS]; // with KOWN: the three tables of each part
static u32 kset_lock, kset_of[SPACES], kusers[SPACES], kswitching[SPACES], switches,
    renewals; // which part a space has, how many run something there, and whether that's about to change
static u64 hv_page, hv_input[CPUS];
typedef struct {
    u64 kstack, r0, leave, r1, vector, err, cr2, id, seed, batches, checked, changes, faults, wrong, skipped, news, reused;
    u32 space, in_batch, epoch, asked, why, limbo; // limbo: a frame that is out, +1, till no batch is left that began before
    u32 limbo_epoch[CPUS], over;
    u32 snap_map[HOMES], snap_c[SNAP];
    u16 want[4096];
    u64 udata[3]; // stack, log, script
#if KOWN
    u32 kset; // the part it runs something in
#endif
#if NOTES
    u32 mids, mid_at[MIDS], mid_snap[MIDS][HOMES]; // the times it has waited, or been interrupted, in this batch: from which entry of the
                                                   // log on nothing older than this may come
    u64 waits, strict, under;                      // under: interrupts in a page that had just got another frame
#endif
    u64 log_at, tick_seed; // where the log starts for the code of this batch; for the timer
    u32 loops;             // the pages whose loops this batch runs, a bit each
    u8 page[4096] __attribute__((aligned(16)));
} Cpu;
static Cpu cpus[CPUS] __attribute__((aligned(64)));
static u8 stacks[CPUS][16384] __attribute__((aligned(16)));
u8 boot_stacks[CPUS][16384] __attribute__((aligned(16)));
static struct {
    u16 off0, sel;
    u8 ist, attr;
    u16 off1;
    u32 off2, r;
} __attribute__((packed)) idt[256] __attribute__((aligned(16)));
static struct {
    u32 r0;
    u64 rsp[3], r1, ist[7], r2;
    u16 r3, iomap;
} __attribute__((packed)) tss[CPUS];
static u64 gdt[8 + 2 * CPUS] __attribute__((aligned(16)));
static inline Cpu *me(void) {
    u64 v;
    __asm__("movq %%gs:56, %0" : "=r"(v));
    return &cpus[v];
}
extern u64 user(u64 rip, u64 rdi, u64 rsi, u64 cs, u64 rsp), run0(u64 rip, u64 rdi);
extern char isr3[], isr6[], isr13[], isr14[], isr64[], isr128[], isr255[], midway[];
#if MIDWAY
#define MIDWAY_CODE                                                                                                                        \
    ".globl _midway\n_midway: pushq %rbx\n movq %rsp, %rbx\n andq $-16, %rsp\n pushq %rdi\n pushq %rdi\n call _mid\n popq %rdi\n popq %rdi\n movq %rbx, %rsp\n popq %rbx\n ret\n"
#else
#define MIDWAY_CODE
#endif
#if INTR
#define INTR_CODE                                                                                                                                                                                                \
    ".globl _isr64\n_isr64: testb $3, 8(%rsp)\n jz 1f\n swapgs\n1: pushq %rax\n pushq %rcx\n pushq %rdx\n pushq %rbx\n pushq %rbp\n pushq %rsi\n pushq %rdi\n pushq %r8\n pushq %r9\n pushq %r10\n pushq %r11\n" \
    "movq %rsp, %rdi\n movq %rsp, %rbx\n andq $-16, %rsp\n call _shot\n movq %rbx, %rsp\n"                                                                                                                       \
    "popq %r11\n popq %r10\n popq %r9\n popq %r8\n popq %rdi\n popq %rsi\n popq %rbp\n popq %rbx\n popq %rdx\n popq %rcx\n popq %rax\n testb $3, 8(%rsp)\n jz 2f\n swapgs\n2: iretq\n"
#else
#define INTR_CODE
#endif
#if INTR
#define ON "sti\n "
#define OFF "cli\n "
#define FLAGS "0x202"
#else
#define ON " "
#define OFF " "
#define FLAGS "2"
#endif
__asm__(
    ".text\n"
    ".globl _kstart\n_kstart:\n movq %rsi, %rax\n incq %rax\n shlq $14, %rax\n leaq _boot_stacks(%rip), %rsp\n addq %rax, %rsp\n call _kmain\n1: hlt\n jmp 1b\n"
    ".globl _run0\n_run0: movq %rdi, %rax\n movq %rsi, %rdi\n" ON "call *%rax\n" OFF "movq %rdi, %rax\n ret\n"
    ".globl _user\n_user: pushq %rbx\n pushq %rbp\n pushq %r12\n pushq %r13\n pushq %r14\n pushq %r15\n movq %rsp, %gs:16\n movq %rdi, %rax\n movq %rsi, %rdi\n movq %rdx, %rsi\n"
    "pushq $0x23\n pushq %r8\n pushq $" FLAGS "\n pushq %rcx\n pushq %rax\n swapgs\n iretq\n" MIDWAY_CODE
    ".globl _isr128\n_isr128: swapgs\n movq %rdi, %rax\n movq %gs:16, %rsp\n popq %r15\n popq %r14\n popq %r13\n popq %r12\n popq %rbp\n popq %rbx\n ret\n"
    ".globl _isr255\n_isr255: iretq\n.globl _isr3\n_isr3: pushq $0\n pushq $3\n jmp fatal\n.globl _isr6\n_isr6: pushq $0\n pushq $6\n jmp fatal\n.globl _isr13\n_isr13: pushq $13\n"
    "fatal: testb $3, 24(%rsp)\n jz 1f\n swapgs\n1: popq %rdi\n popq %rsi\n movq (%rsp), %rdx\n movq 8(%rsp), %rcx\n andq $-16, %rsp\n call _dead\n" INTR_CODE
    ".globl _isr14\n_isr14: testb $3, 16(%rsp)\n jz 1f\n swapgs\n1: pushq %rax\n pushq %rcx\n pushq %rdx\n pushq %rbx\n pushq %rbp\n pushq %rsi\n pushq %rdi\n pushq %r8\n pushq %r9\n pushq %r10\n pushq %r11\n"
    "movq %cr2, %rdi\n movq 88(%rsp), %rsi\n movq 96(%rsp), %rdx\n movq 104(%rsp), %rcx\n movq %rsp, %rbx\n andq $-16, %rsp\n call _fault\n movq %rbx, %rsp\n"
    "popq %r11\n popq %r10\n popq %r9\n popq %r8\n popq %rdi\n popq %rsi\n popq %rbp\n popq %rbx\n popq %rdx\n popq %rcx\n popq %rax\n testb $3, 16(%rsp)\n jz 2f\n swapgs\n2: addq $8, %rsp\n iretq\n");
void dead(u64 vector, u64 err, u64 rip, u64 cs) {
    Cpu *c = me();
    lock(&out_lock);
    puts_("FAIL processor ");
    dec(c->id);
    puts_(": fault ");
    dec(vector);
    puts_(" error ");
    hex(err);
    puts_(" at ");
    hex(cs);
    puts_(":");
    hex(rip);
    puts_(" in space ");
    dec(c->space);
    puts_("\n");
    outl(0xF4, 9);
    for (;;) __asm__("hlt");
}
// With SHOOT, as operating systems do it: whoever has changed a mapping waits till every other processor has flushed its TLB, and only then
// tells anybody. Without, the word of the change spreads through memory and each flushes for itself, which is enough by the rules too.
static void ack(Cpu *c) {
    u32 a = __atomic_load_n(&c->asked, __ATOMIC_ACQUIRE);
    if (a) {
        flush_all((u32)c->id);
        __atomic_sub_fetch(&c->asked, a, __ATOMIC_ACQ_REL);
    }
}
static void relax(void) {
    if (ready) ack(me());
    pause();
}
#define TELL 64
#define TICK 65
static u64 hypercall(u64 control, u64 in) { // Hyper-V's: rcx, rdx and r8
    register u64 out __asm__("r8") = 0;
    u64 v;
    __asm__ volatile("call *%[page]"
        : "=&a"(v), "+c"(control), "+d"(in), "+r"(out)
        : [page] "r"(PHYSMAP + hv_page)
        : "memory", "r9", "r10", "r11", "cc");
    return v;
}
static void shoot(u64 va) { // 0: anything may have changed
    if (HVFLUSH && ready) { // in every address space on every processor (flags 3): everything, or a list of this one page
        Cpu *c = me();
        volatile u64 *in = phys(hv_input[c->id]);
        in[0] = 0;
        in[1] = 3;
        in[2] = 0;
        in[3] = va;
        u64 v = !va || (c->seed >> 40 & 1) ? hypercall(2, hv_input[c->id]) : hypercall(3 | 1ULL << 32, hv_input[c->id]) & 0xFFFF;
        if (v) {
            lock(&out_lock);
            puts_("hypercall says ");
            hex(v);
            puts_("\n");
            unlock(&out_lock);
        }
        return;
    }
    if (!SHOOT || !ready) return;
    Cpu *c = me();
    u32 left = 0;
    for (u32 i = 0; i < ncpus; i++)
        if (i != c->id && !cpus[i].over) {
            __atomic_add_fetch(&cpus[i].asked, 1, __ATOMIC_SEQ_CST);
            left |= 1u << i;
        }
    if (INTR)
        for (u32 i = 0; i < ncpus; i++)
            if (left >> i & 1) {
                __asm__ volatile("mfence; lfence");
                wrmsr(0x830, (u64)i << 32 | TELL);
            }
    while (left) {
        for (u32 i = 0; i < ncpus; i++)
            if ((left >> i & 1) && (!__atomic_load_n(&cpus[i].asked, __ATOMIC_ACQUIRE) || cpus[i].over)) left &= ~(1u << i);
        relax();
    }
}
static u32 rnd(Cpu *c) {
    c->seed = c->seed * 6364136223846793005ULL + 1442695040888963407ULL;
    return (u32)(c->seed >> 33);
}
static void wrong(Cpu *c, const char *what, u32 h, u32 i, u64 got, u64 want, u64 more) {
    if (c->wrong++ > 5) return;
    lock(&out_lock);
    puts_("WRONG processor ");
    dec(c->id);
    puts_(" batch ");
    dec(c->batches);
    puts_(" space ");
    dec(c->space);
    puts_(": ");
    puts_(what);
    puts_(", page ");
    dec(h);
    puts_(" function ");
    dec(i);
    puts_(" kind ");
    dec(fn[h][i].kind);
    puts_(" got ");
    hex(got);
    puts_(" want ");
    hex(want);
    puts_(" ");
    hex(more);
    puts_("\n");
    unlock(&out_lock);
}

static void design(Cpu *c) { // which functions there are
    for (u32 h = 0; h < HOMES; h++)
        for (u32 i = 0; i < SLOTS; i++) {
            Fn *f = &fn[h][i];
            u32 r = rnd(c) % 0x4000;
            f->rank = (u16)(i == SLOTS - 1 ? r : i == 0 ? 0xC000 + r : 0x2000 + rnd(c) % 0xB000);
            f->kind = i == SLOTS - 1 && !last_home(h) ? FALL : (u8)(rnd(c) % KINDS);
            f->nops = (u8)(rnd(c) % 6);
            f->count = (u8)(1 + rnd(c) % 20);
            if (MIDWAY && h >= UHOMES && i && i != SLOTS - 1 && !(rnd(c) & 3)) f->kind = WAIT;
            if (INTR && i && i != SLOTS - 1 && !(rnd(c) & 3)) {
                f->kind = ROUNDS_;
                f->count = (u8)(5 + rnd(c) % 60);
            }
        }
    for (u32 h = 0; h < HOMES; h++) tail_of[h] = h && !last_home(h - 1) ? (u8)(rnd(c) % 7) : 0;
    for (u32 h = 0; h < HOMES; h++)
        for (u32 i = 0; i < SLOTS; i++) {
            Fn *f = &fn[h][i];
            u32 lo = h < UHOMES ? 0 : UHOMES, hi = h < UHOMES ? UHOMES : HOMES;
            if (f->kind == FALL) {
                f->th = (u8)(h + 1);
                f->ti = 0;
                continue;
            }
            if (f->kind <= LOOP || (MIDWAY && f->kind == WAIT) || f->kind == ROUNDS_) continue;
            for (u32 tries = 0;; tries++) {
                u32 th = rnd(c) % 5 < 2 ? h : lo + rnd(c) % (hi - lo), ti = rnd(c) % SLOTS;
                Fn *t = &fn[th][ti];
                bool into = (t->kind == CALL || t->kind == CALL_IND) && !(rnd(c) & 1);
                if (into || t->rank > f->rank) {
                    f->th = (u8)th;
                    f->ti = (u8)ti;
                    f->into = into;
                    break;
                }
                if (tries > 200) {
                    f->kind = CONST;
                    break;
                }
            }
        }
    for (u32 h = 0; h < HOMES; h++)
        for (u32 i = 0; i < SLOTS; i++)
            if (fn[h][i].into && fn[fn[h][i].th][fn[h][i].ti].kind == CONST)
                fn[h][i].kind = CONST, fn[h][i].into = false; // its target had to give up
}
static u32 number(u32 f, u32 i, u32 part, u32 n) { return f << 26 | i << 22 | part << 21 | (n & 0x1FFFFF); }
static u32 at_index(u32 f, u32 i, u32 part) { return (f * SLOTS + i) * 2 + part; }
// The page for home h in frame f, with the versions c_last has. The first time round it finds out where everything is.
static void build(u8 *b, u32 h, u32 f, bool layout) {
    memset(b, 0xCC, 4096);
    static const u8 nop[7] = {0x0F, 0x1F, 0x80, 0, 0, 0, 0}; // the long one across a page end
    for (u32 k = 0; k < tail_of[h]; k++) b[k] = nop[7 - tail_of[h] + k];
    for (u32 i = 0; i < SLOTS; i++) {
        Fn *m = &fn[h][i];
        const Fn *t = &fn[m->th][m->ti];
        u32 n = i * 256 + (i ? 4 * (m->count % 5) : tail_of[h]);
        u64 page = va_of(h), to = va_of(m->th) + (m->into ? t->back : t->at);
#define B(...)                                                                                                                             \
    do {                                                                                                                                   \
        const u8 x_[] = {__VA_ARGS__};                                                                                                     \
        for (u32 k_ = 0; k_ < sizeof x_; k_++) b[n++] = x_[k_];                                                                            \
    } while (0)
#define L(v)                                                                                                                               \
    do {                                                                                                                                   \
        u32 v_ = (u32)(v);                                                                                                                 \
        *(u32 *)(b + n) = v_;                                                                                                              \
        n += 4;                                                                                                                            \
    } while (0)
#define NUMBER(part)                                                                                                                       \
    do {                                                                                                                                   \
        while ((n & 3) != 3) B(0x90);                                                                                                      \
        B(0xB8);                                                                                                                           \
        if (layout) m->imm[part] = (u16)n;                                                                                                 \
        L(number(f, i, part, c_last[at_index(f, i, part)]));                                                                               \
        B(0xAB);                                                                                                                           \
    } while (0)
#define REL(to) L((to) - (page + n + 4))
#define ABS(to)                                                                                                                            \
    do {                                                                                                                                   \
        if ((HIGH && h < UHOMES) || (KOWN && h >= UHOMES)) {                                                                               \
            B(0x48, 0xB8);                                                                                                                 \
            L(to);                                                                                                                         \
            L((to) >> 32);                                                                                                                 \
            break;                                                                                                                         \
        }                                                                                                                                  \
        if (h < UHOMES)                                                                                                                    \
            B(0xB8);                                                                                                                       \
        else                                                                                                                               \
            B(0x48, 0xC7, 0xC0);                                                                                                           \
        L(to);                                                                                                                             \
    } while (0)                // in ring 0 a long one, extended from the top 2 GB
        if (m->kind == FALL) { // up to the page's end, and the last instruction is a nop that ends in the next
            u32 tail = tail_of[h + 1], first = tail ? 7 - tail : 0;
            n = (4096 - first - 6) & ~3u;
            n = n - 1; // where the number's instruction can be
            if (layout) m->at = (u16)n;
            NUMBER(0);
            while (n < 4096 - first) B(0x90);
            for (u32 k = 0; k < first; k++) b[n++] = nop[k];
            continue;
        }
        if (layout) m->at = (u16)n;
        for (u32 k = 0; k < m->nops; k++) B(0x90);
        if (m->kind == ROUNDS_) {
            B(0xB9);
            L(m->count);
            u32 top = n;
            NUMBER(0);
            B(0xB8);
            L(100 + m->count * 211 % 900);
            B(0xFF, 0xC8, 0x75, 0xFC);
            B(0xFF, 0xC9, 0x75, (u8)(top - n - 4), 0xC3);
            continue;
        } // some microseconds in all: time for a change and the word of it to come while it runs
        NUMBER(0);
        switch (m->kind) {
        case CONST: B(0xC3); break;
        case LOOP:
            B(0xB9);
            L(m->count);
            B(0xFF, 0xC9, 0x75, 0xFC, 0xC3);
            break;
        case CALL:
            B(0xE8);
            REL(to);
            if (layout) m->back = (u16)n;
            NUMBER(1);
            B(0xC3);
            break;
        case CALL_IND:
            ABS(to);
            B(0xFF, 0xD0);
            if (layout) m->back = (u16)n;
            NUMBER(1);
            B(0xC3);
            break;
        case JUMP:
            B(0xE9);
            REL(to);
            break;
        case JUMP_IND:
            ABS(to);
            B(0xFF, 0xE0);
            break;
#if MIDWAY
        case WAIT:
            B(0x48, 0xB8);
            L((u64)midway);
            L((u64)midway >> 32);
            B(0xFF, 0xD0);
            if (layout) m->back = (u16)n;
            NUMBER(1);
            B(0xC3);
            break;
#endif
        case PUSH_RET:
            if ((HIGH && h < UHOMES) || (KOWN && h >= UHOMES)) {
                ABS(to);
                B(0x50, 0xC3);
                break;
            }
            B(0x68);
            L(to);
            B(0xC3);
            break;
        case COND:
            B(0x85, 0xC0, 0x0F, 0x85);
            REL(to);
            break;
        }
    }
}
static u32 path(u32 h, u32 i, bool into, u16 *out, u32 n) { // what calling it writes down
    const Fn *f = &fn[h][i];
    out[n++] = (u16)(h << 5 | i << 1 | into);
    if (f->kind == ROUNDS_)
        for (u32 k = 1; k < f->count; k++) out[n++] = (u16)(h << 5 | i << 1);
    if (into || f->kind <= LOOP || f->kind == ROUNDS_) return n;
    if (MIDWAY && f->kind == WAIT) {
        out[n++] = (u16)(h << 5 | i << 1 | 1);
        return n;
    }
    n = path(f->th, f->ti, f->into, out, n);
    if (f->kind == CALL || f->kind == CALL_IND) out[n++] = (u16)(h << 5 | i << 1 | 1);
    return n;
}

// ---- mappings ----
static u64 *pte_at(u32 s, u32 h) {
    return KOWN && h >= UHOMES ? phys(ksets[s].tab[2]) + ((va_of(h) >> 12) & 511)
           : s < SPACES        ? phys(spaces[s].tab[2]) + ((va_of(h) >> 12) & 511)
                               : (
                              {
                                  u64 t = boot_root, va = va_of(h);
                                  for (int l = 3; l > 0; l--) t = phys(t)[(va >> (12 + 9 * l)) & 511] & ADDR;
                                  phys(t) + ((va >> 12) & 511);
                              });
}
static u32 group_of(u32 s) { return TWINS && s < SPACES ? s & ~1u : s; } // the space that stands for all with the same mappings in ring 3
#if KOWN
static u32 space_of(Cpu *c, u32 h) { return h < UHOMES ? group_of(c->space) : c->kset; }
#else
static u32 space_of(Cpu *c, u32 h) { return h < UHOMES ? group_of(c->space) : SPACES; }
#endif
static u32 frame_take(Cpu *c, u32 h) { // any frame that can be there
    for (;;) {
        u32 f = h * VARIANTS + rnd(c) % VARIANTS, r = __atomic_load_n(&refs[f], __ATOMIC_RELAXED);
        if (!(r & OUT) && __atomic_compare_exchange_n(&refs[f], &r, r + 1, false, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED)) return f;
        relax();
    }
}
static u64 soft_bits(Cpu *c) { return ((u64)rnd(c) << 52 | rnd(c)) & SOFT & ~NX; }
static void set(
    Map *m, volatile u64 *pte, u8 f, u64 v) { // with its lock: whoever asks from now on may get the new, and once told of it nothing older
    u32 n = m->last + 1;
    m->hist[n % HIST] = f;
    m->how[n % HIST] = ready ? (u8)(me()->id << 4 | me()->why) : 15;
    __atomic_store_n(&m->last, n, __ATOMIC_SEQ_CST);
    *pte = v;
    m->pte = v;
    __atomic_store_n(&m->put, n, __ATOMIC_SEQ_CST);
    shoot(va_of((u32)(m - maps[0]) % HOMES));
    __atomic_store_n(&m->told, n, __ATOMIC_SEQ_CST);
}
enum { FAULT = 8, CHANGE, SPACE }; // how, with processor * 16; below them the ways of map_none
static void map_new(Cpu *c, Map *m, u32 s, u32 h) {
    u8 old = m->hist[m->last % HIST];
    u32 f = frame_take(c, h);
    set(m, pte_at(s, h), (u8)f,
        frames[f] | P | (h < UHOMES ? U : 0) | (rnd(c) & 1 ? W : 0) | (rnd(c) & 1 ? A : 0) | (rnd(c) & 1 ? D : 0) | soft_bits(c));
    if (old != NONE) __atomic_sub_fetch(&refs[old], 1, __ATOMIC_ACQ_REL);
}
static void map_none(Cpu *c, Map *m, u32 s, u32 h) { // gone, or there but not to be run
    u8 old = m->hist[m->last % HIST];
    if (old == NONE) return;
    u32 r = rnd(c) % 6;
    u64 v = m->pte;
    c->why = r;
    set(m, pte_at(s, h), NONE, r == 0 ? 0 : r == 1 ? v | NX : r == 2 && h < UHOMES ? v & ~U : r == 3 ? v & ~(P | ADDR) : v & ~P);
    __atomic_sub_fetch(&refs[old], 1, __ATOMIC_ACQ_REL);
}
static bool runs(const Map *m, u32 h) { return (m->pte & P) && !(m->pte & NX) && (h >= UHOMES || (m->pte & U)); }
void fault(u64 va, u64 err, u64 rip, u64 cs) {
    Cpu *c = me();
    u32 h = va - UX < UHOMES * 4096ULL ? (u32)((va - UX) >> 12) : va - KX < KHOMES * 4096ULL ? UHOMES + (u32)((va - KX) >> 12) : HOMES;
    if (h == HOMES || !c->in_batch) {
        lock(&out_lock);
        puts_("address ");
        hex(va);
        puts_(" ");
        unlock(&out_lock);
        dead(14, err, rip, cs);
    }
    u32 s = space_of(c, h);
    Map *m = &maps[s][h];
    bool allowed = false;
    lock(&m->lock);
    for (u32 k = c->snap_map[h]; k <= m->last && !allowed; k++) allowed = m->hist[k % HIST] == NONE;
    if (!allowed && m->last - c->snap_map[h] < HIST)
        wrong(c, "page fault though the page has been there all the time", h, 0, err, m->last, c->snap_map[h]);
    if (!runs(m, h)) {
        c->why = FAULT;
        map_new(c, m, s, h);
    }
    unlock(&m->lock);
    if (!HVFLUSH) invlpg(va);
    c->faults++;
}

// ---- address spaces ----
static u32 pool_lock, pool_n;
#define POOL (SPACES * (TABS + 1) + 32)
static u64 pool[POOL];
static u64 table_take(void) {
    lock(&pool_lock);
    u64 f = pool[--pool_n];
    unlock(&pool_lock);
    memset(phys(f), 0, 4096);
    return f;
}
static void table_free(Cpu *c, u64 f) { // first what was in it goes, or something else is written there
    u64 *p = phys(f);
    u32 r = rnd(c) % 3;
    if (r)
        for (u32 i = 0; i < 512; i++)
            if (r == 1 || p[i]) p[i] = r == 1 ? (u64)rnd(c) << 33 ^ rnd(c) : 0;
    lock(&pool_lock);
    for (u32 i = pool_n++;; i--) {
        if (!i) {
            pool[0] = f;
            break;
        }
        pool[i] = pool[i - 1];
    } // the one that has been free for longest is next
    unlock(&pool_lock);
}
static u64 space_tables(Cpu *c, u32 s, u64 common,
    u64 above) { // all but the mappings; common: the table for those, if it's another space's, and the one above it
    u64 root = table_take(), *t = spaces[s].tab;
    for (u32 i = 0; i < TABS; i++) t[i] = i == 2 && common ? common : i == 5 && above ? above : table_take();
    memcpy(phys(root) + 256, phys(boot_root) + 256, 2048);
    phys(t[0])[1] = t[1] | P | W | U | A; // 1 to 2 GB
    if (HIGH) {
        phys(root)[(UX >> 39) & 511] = t[TABS - 2] | P | W | U | A;
        phys(t[TABS - 2])[(UX >> 30) & 511] = t[TABS - 1] | P | W | U | A;
        phys(t[TABS - 1])[(UX >> 21) & 511] = t[2] | P | W | U | A;
    } else
        phys(t[1])[(UX >> 21) & 511] = t[2] | P | W | U | A;
    phys(t[1])[(UDATA >> 21) & 511] = t[3] | P | W | U | A;
    phys(t[2])[511] = driver_frame | P | U | A;
    for (u32 i = 0; i < CPUS; i++)
        for (u32 k = 0; k < 3; k++) phys(t[3])[i * 4 + k] = cpus[i].udata[k] | P | W | U | NX | A | D;
    if (PROGRAMS) phys(t[3])[(TEB >> 12) & 511] = program_frame[rnd(c) % (PROGRAMS + 1)] | P | W | U | NX | A | D;
    phys(root)[0] = t[0] | P | W | U | A;
    if (KOWN) {
        lock(&kset_lock);
        kset_of[s] = rnd(c) % KSETS;
        phys(root)[(KX >> 39) & 511] = ksets[kset_of[s]].tab[0] | P | W | A;
        unlock(&kset_lock);
    }
    return root;
}
static void space_new(Cpu *c, u32 s) { // nobody is in it, nor in the other one with the same mappings
    u64 old[2][TABS + 1];
    for (u32 k = 0; k <= TWINS; k++) {
        old[k][0] = spaces[s + k].root;
        for (u32 i = 0; i < TABS; i++) old[k][i + 1] = k && (i == 2 || (i == 5 && SHARE_PT == 2)) ? 0 : spaces[s + k].tab[i];
    }
    u64 root = space_tables(c, s, 0, 0),
        other = TWINS ? space_tables(c, s + 1, spaces[s].tab[2], SHARE_PT == 2 ? spaces[s].tab[TABS - 1] : 0) : 0;
    for (u32 h = 0; h < UHOMES; h++) {
        Map *m = &maps[s][h];
        lock(&m->lock);
        c->why = SPACE;
        if (rnd(c) & 1)
            map_new(c, m, s, h);
        else {
            u8 was = m->hist[m->last % HIST];
            set(m, pte_at(s, h), NONE, 0);
            if (was != NONE) __atomic_sub_fetch(&refs[was], 1, __ATOMIC_ACQ_REL);
        }
        unlock(&m->lock);
    }
    spaces[s].root = root;
    if (TWINS) spaces[s + 1].root = other;
    for (u32 k = 0; k <= TWINS; k++)
        if (old[k][0])
            for (u32 i = 0; i <= TABS; i++)
                if (old[k][i]) table_free(c, old[k][i]);
}
static void leave(Cpu *c) {
    if (c->space < SPACES) {
        write_cr3(boot_root);
        u32 s = c->space;
        c->space = SPACES;
        __atomic_sub_fetch(&spaces[s].readers, 1, __ATOMIC_ACQ_REL);
    }
}
static void enter(Cpu *c) { // another space, or the same again
    for (;;) {
        u32 s = rnd(c) % SPACES, old = c->space;
        __atomic_add_fetch(&spaces[s].readers, 1, __ATOMIC_SEQ_CST);
        if (__atomic_load_n(&spaces[s].closing, __ATOMIC_SEQ_CST)) {
            __atomic_sub_fetch(&spaces[s].readers, 1, __ATOMIC_ACQ_REL);
            if (old < SPACES && spaces[old].closing) leave(c);
            relax();
            continue;
        }
        write_cr3(spaces[s].root);
        c->space = s;
        if (old < SPACES) __atomic_sub_fetch(&spaces[old].readers, 1, __ATOMIC_ACQ_REL);
        return;
    }
}
#if KOWN
static void kernel_in(Cpu *c) { // from now on this processor's space keeps the part it has
    for (;;) {
        __atomic_add_fetch(&kusers[c->space], 1, __ATOMIC_SEQ_CST);
        if (!__atomic_load_n(&kswitching[c->space], __ATOMIC_SEQ_CST)) break;
        __atomic_sub_fetch(&kusers[c->space], 1, __ATOMIC_SEQ_CST);
        while (__atomic_load_n(&kswitching[c->space], __ATOMIC_ACQUIRE)) relax();
    }
    c->kset = __atomic_load_n(&kset_of[c->space], __ATOMIC_ACQUIRE);
}
static void kernel_out(Cpu *c) { __atomic_sub_fetch(&kusers[c->space], 1, __ATOMIC_SEQ_CST); }
static void switch_set(Cpu *c, u32 s, u32 k) { // with kset_lock, and nobody can close the space
    volatile u64 *e = phys(spaces[s].root) + ((KX >> 39) & 511);
    __atomic_store_n(&kswitching[s], 1, __ATOMIC_SEQ_CST);
    while (__atomic_load_n(&kusers[s], __ATOMIC_SEQ_CST)) relax();
    if (rnd(c) & 1) {
        *e = 0;
        shoot(0);
        *e = ksets[k].tab[0] | P | W | A;
    } // what was empty needs no flush
    else {
        *e = ksets[k].tab[0] | P | W | A;
        shoot(0);
    }
    __atomic_store_n(&kset_of[s], k, __ATOMIC_SEQ_CST);
    __atomic_store_n(&kswitching[s], 0, __ATOMIC_SEQ_CST);
}
static void another_set(Cpu *c) { // for the space it's in, like a system process that goes from one session to another
    lock(&kset_lock);
    switch_set(c, c->space, rnd(c) % KSETS);
    __atomic_add_fetch(&switches, 1, __ATOMIC_RELAXED);
    unlock(&kset_lock);
}
static u64 table_take(void);
static void new_set(Cpu *c) { // other tables for a part, once no space has it any more
    u32 k = rnd(c) % KSETS, held = 0;
    lock(&kset_lock);
    for (u32 s = 0; s < SPACES; s++) {
        __atomic_add_fetch(&spaces[s].readers, 1, __ATOMIC_SEQ_CST);
        held++;
        if (__atomic_load_n(&spaces[s].closing, __ATOMIC_SEQ_CST)) goto out; // this one is just getting other tables itself
        if (kset_of[s] == k) switch_set(c, s, (k + 1 + rnd(c) % (KSETS - 1)) % KSETS);
    }
    for (u32 h = UHOMES; h < HOMES; h++) lock(&maps[k][h].lock);
    u64 old[3];
    for (u32 i = 0; i < 3; i++) {
        old[i] = ksets[k].tab[i];
        ksets[k].tab[i] = table_take();
    }
    phys(ksets[k].tab[0])[(KX >> 30) & 511] = ksets[k].tab[1] | P | W | A;
    phys(ksets[k].tab[1])[(KX >> 21) & 511] = ksets[k].tab[2] | P | W | A;
    for (u32 h = UHOMES; h < HOMES; h++) {
        Map *m = &maps[k][h];
        c->why = SPACE;
        if (rnd(c) & 1)
            map_new(c, m, k, h);
        else {
            u8 was = m->hist[m->last % HIST];
            set(m, pte_at(k, h), NONE, 0);
            if (was != NONE) __atomic_sub_fetch(&refs[was], 1, __ATOMIC_ACQ_REL);
        }
    }
    for (u32 h = UHOMES; h < HOMES; h++) unlock(&maps[k][h].lock);
    for (u32 i = 0; i < 3; i++) table_free(c, old[i]);
    __atomic_add_fetch(&renewals, 1, __ATOMIC_RELAXED);
out:
    while (held--) __atomic_sub_fetch(&spaces[held].readers, 1, __ATOMIC_ACQ_REL);
    unlock(&kset_lock);
}
#else
static void kernel_in(Cpu *c) {}
static void kernel_out(Cpu *c) {}
static void another_set(Cpu *c) {}
static void new_set(Cpu *c) {}
#endif
#if INTR
// An interrupt, in the middle of a batch or while one of ring 0's other parts lets it in. Everything that was in the tables by now holds
// from here on, and what is gone back to is no exception. Only a number the interrupted code had loaded, but not yet written down, may be
// from before: the interrupt came between the two instructions, right after imm.
static u8 loaded[HOMES][4096 / 8];
static void change_map(Cpu *c, u32 there);
void shot(u64 *r) { // r11 r10 r9 r8 rdi rsi rbp rbx rdx rcx rax rip cs
    Cpu *c = me();
    u64 rip = r[11], h = rip - UX < UHOMES * 4096ULL ? (rip - UX) >> 12 : rip - KX < KHOMES * 4096ULL ? UHOMES + ((rip - KX) >> 12) : HOMES;
    if (c->in_batch && h < HOMES && !(rnd(c) & 31)) change_map(c, (u32)h + 1); // it is the one that changes the page it has come out of
    u32 a = __atomic_load_n(&c->asked, __ATOMIC_ACQUIRE), n = c->mids, put[HOMES];
    if (c->in_batch)
        for (u32 h = 0; h < HOMES; h++) put[h] = __atomic_load_n(&maps[space_of(c, h)][h].put, __ATOMIC_SEQ_CST);
    c->tick_seed = c->tick_seed * 6364136223846793005ULL + 1442695040888963407ULL;
    if (c->tick_seed >> 60 & 1)
        flush_all((u32)c->id);
    else
        for (u32 h = 0; h < HOMES; h++) invlpg(va_of(h));
    if (c->in_batch && n < MIDS) {
        c->mid_at[n] = (u32)(r[4] - c->log_at) / 4 + (h < HOMES && (loaded[h][(rip & 4095) / 8] >> (rip & 7) & 1));
        if (h < HOMES)
            c->under +=
                put[h] != (n ? c->mid_snap[n - 1][h] : c->snap_map[h]) && (maps[space_of(c, h)][h].how[put[h] % HIST] & 15) != FAULT;
        for (u32 k = 0; k < HOMES; k++) {
            c->strict += put[k] != (n ? c->mid_snap[n - 1][k] : c->snap_map[k]);
            c->mid_snap[n][k] = put[k];
        }
        c->mids = n + 1;
        c->waits++;
    }
    if (a) __atomic_sub_fetch(&c->asked, a, __ATOMIC_ACQ_REL);
    wrmsr(0x80B, 0);
    if (c->in_batch) wrmsr(0x838, 200 + (c->tick_seed >> 40) % 6000); // the timer counts nanoseconds, once
}
static void intr_on(Cpu *c) {
    wrmsr(0x1B, rdmsr(0x1B) | 0xC00);
    wrmsr(0x80F, 0x1FF);
    wrmsr(0x83E, 0xB);
    wrmsr(0x832, TICK);
    c->tick_seed = c->seed ^ 0x5555;
}
#endif
#if MIDWAY
// Called from a function in ring 0 that goes on when this is over. If nothing had begun to change since the last time this processor noted
// what there was, then all that has changed meanwhile did so while it was in here, and whatever it goes back to has to be the new.
void mid(u64 at) {
    Cpu *c = me();
    if (c->mids == MIDS) return;
    u32 n = c->mids, begun[KHOMES], before[KHOMES];
    for (u32 h = 0; h < KHOMES; h++) {
        begun[h] = __atomic_load_n(&maps[space_of(c, UHOMES + h)][UHOMES + h].last, __ATOMIC_SEQ_CST);
        before[h] = n ? c->mid_snap[n - 1][UHOMES + h] : c->snap_map[UHOMES + h];
    }
    for (u32 left = rnd(c) % 4000, some = 0; left && !some; left--) {
        for (u32 h = 0; h < KHOMES; h++)
            some |= __atomic_load_n(&maps[space_of(c, UHOMES + h)][UHOMES + h].told, __ATOMIC_ACQUIRE) != begun[h];
        relax();
    }
    for (u32 h = 0; h < KHOMES; h++) {
        u32 told = __atomic_load_n(&maps[space_of(c, UHOMES + h)][UHOMES + h].told, __ATOMIC_SEQ_CST);
        c->mid_snap[n][UHOMES + h] = MIDWAY == 2 || begun[h] == before[h] ? told : before[h];
        if (MIDWAY == 2 ? told != before[h] : begun[h] == before[h] && told != begun[h]) c->strict++;
    }
    if (MIDWAY == 2) {
        if (rnd(c) & 1)
            flush_all((u32)c->id);
        else
            for (u32 h = 0; h < KHOMES; h++) invlpg(va_of(UHOMES + h));
    }
    if (!HVFLUSH && !SHOOT) flush_all((u32)c->id);
    c->mid_at[n] = (u32)(at - (u64)phys(c->udata[1])) / 4;
    c->mids = n + 1;
    c->waits++;
}
#endif
static void another_process(Cpu *c) {
    u32 s = group_of(rnd(c) % SPACES), no = 0;
    if (__atomic_add_fetch(&closers, 1, __ATOMIC_SEQ_CST) > 2 ||
        !__atomic_compare_exchange_n(&spaces[s].closing, &no, 1, false, __ATOMIC_SEQ_CST, __ATOMIC_RELAXED)) {
        __atomic_sub_fetch(&closers, 1, __ATOMIC_SEQ_CST);
        return;
    }
    if (TWINS) __atomic_store_n(&spaces[s + 1].closing, 1, __ATOMIC_SEQ_CST);
    leave(c);
    for (u32 k = 0; k <= TWINS; k++)
        while (__atomic_load_n(&spaces[s + k].readers, __ATOMIC_SEQ_CST)) relax();
    space_new(c, s);
    c->news++;
    if (TWINS) __atomic_store_n(&spaces[s + 1].closing, 0, __ATOMIC_SEQ_CST);
    __atomic_store_n(&spaces[s].closing, 0, __ATOMIC_SEQ_CST);
    __atomic_sub_fetch(&closers, 1, __ATOMIC_SEQ_CST);
}

// ---- what a processor does ----
static void batch(Cpu *c, bool kernel) {
    u32 n = 0, count = 0, fns = 1 + rnd(c) % 12;
    u32 *script = (u32 *)phys(c->udata[2]), *log = (u32 *)phys(c->udata[1]);
    u64 kscript[12];
    u32 used = 0;
    while (count < fns && n < 800) {
        u32 h = kernel ? UHOMES + rnd(c) % KHOMES : rnd(c) % UHOMES, i = rnd(c) % SLOTS;
        bool into = (fn[h][i].kind == CALL || fn[h][i].kind == CALL_IND) && !(rnd(c) & 3);
        u64 to = va_of(h) + (into ? fn[h][i].back : fn[h][i].at);
        if (kernel)
            kscript[count] = to;
        else if (HIGH)
            ((u64 *)script)[count] = to;
        else
            script[count] = (u32)to;
        count++;
        n = path(h, i, into, c->want, n);
    }
    if (HIGH)
        ((u64 *)script)[kernel ? 0 : count] = 0;
    else
        script[kernel ? 0 : count] = 0;
    for (u32 k = 0; k < n; k++) used |= 1u << (c->want[k] >> 5);
    u32 loops = 0;
    if (INTR)
        for (u32 k = 0; k < n; k++)
            if (fn[c->want[k] >> 5][c->want[k] >> 1 & 15].kind == ROUNDS_) loops |= 1u << (c->want[k] >> 5);
    memset(log, 0, (n + 2) * 4);
    if (kernel) kernel_in(c);
    __atomic_store_n(&c->epoch, c->epoch + 1, __ATOMIC_SEQ_CST);
#if NOTES
    c->mids = 0;
#endif
    for (u32 h = 0; h < HOMES; h++) c->snap_map[h] = __atomic_load_n(&maps[space_of(c, h)][h].told, __ATOMIC_SEQ_CST);
    for (u32 k = 0; k < SNAP; k++) c->snap_c[k] = __atomic_load_n(&c_told[k], __ATOMIC_ACQUIRE);
    if (HVFLUSH) {
    } // whoever changed something has done it
    else if (rnd(c) & 1)
        flush_all((u32)c->id);
    else
        for (u32 h = 0; h < HOMES; h++)
            if (used >> h & 1) invlpg(va_of(h)); // both also let no older code run
    u32 got = 0, bits = 64;
    c->log_at = kernel ? (u64)log : UDATA + c->id * 0x4000 + 0x1000;
    c->in_batch = 1;
    __atomic_store_n(&c->loops, loops, __ATOMIC_RELEASE);
    if (INTR) wrmsr(0x838, 200 + rnd(c) % 6000);
    if (kernel) {
        u64 at = (u64)log;
        for (u32 k = 0; k < count; k++) at = run0(kscript[k], at);
        got = (u32)(at - (u64)log) / 4;
    } else {
        u64 base = UDATA + c->id * 0x4000;
        bits = (rnd(c) & 1 || ONLY32) && !HIGH ? 32 : 64;
        got = (u32)(user(DRIVER, base + 0x1000, base + 0x2000, bits == 32 ? 0x1B : 0x2B, base + 0xFC0) - (base + 0x1000)) / 4;
    }
    c->in_batch = 0;
    __atomic_store_n(&c->loops, 0, __ATOMIC_RELEASE);
    if (got != n) wrong(c, "number of functions run", c->want[0] >> 5, c->want[0] >> 1 & 15, got, n, 0);
    for (u32 k = 0; k < n && k < got; k++) {
        u32 h = c->want[k] >> 5, i = c->want[k] >> 1 & 15, part = c->want[k] & 1, v = log[k], f = v >> 26, x = v & 0x1FFFFF;
        Map *m = &maps[space_of(c, h)][h];
        u32 last = __atomic_load_n(&m->last, __ATOMIC_SEQ_CST), first = c->snap_map[h];
#if NOTES
        if (kernel || INTR)
            for (u32 q = 0; q < c->mids; q++)
                if (k >= c->mid_at[q]) first = c->mid_snap[q][h];
#endif
        bool ok = last - first >= HIST - 1;
        if (ok) c->skipped++;
        if ((v >> 21 & 31) != (c->want[k] & 31u) || f >= FRAMES || f / VARIANTS != h) {
            wrong(c, "another function", h, i, v, c->want[k], k);
            break;
        }
        for (u32 q = first; q <= last && !ok; q++) ok = m->hist[q % HIST] == f;
        if (!ok) wrong(c, "from a frame that isn't there any more, or not yet", h, i, v, m->hist[first % HIST], (u64)first << 32 | last);
        if (!ok && c->wrong <= 6) { // and where that frame has been: in this space before, or in another one
            lock(&out_lock);
            puts_("  frame ");
            dec(f);
            puts_(", k ");
            dec(k);
            puts_(" of ");
            dec(n);
            puts_(kernel ? ", ring 0" : ", ring 3");
            puts_(", ");
            dec(bits);
            puts_(" bits");
            puts_("; last here:");
            for (u32 q = last > 6 ? last - 6 : 0; q <= last; q++) {
                puts_(" ");
                dec(m->hist[q % HIST]);
                puts_("/");
                dec(m->how[q % HIST] >> 4);
                puts_(".");
                dec(m->how[q % HIST] & 15);
            }
#if NOTES
            puts_("; at the start ");
            dec(c->snap_map[h]);
            if (kernel || INTR)
                for (u32 q = 0; q < c->mids; q++) {
                    puts_(", from entry ");
                    dec(c->mid_at[q]);
                    puts_(" ");
                    dec(c->mid_snap[q][h]);
                }
#endif
            if (h < UHOMES)
                for (u32 z = 0; z < SPACES; z++) {
                    puts_(", space ");
                    dec(z);
                    puts_(":");
                    for (u32 e = maps[z][h].last, q = e > 2 ? e - 2 : 0; q <= e; q++) {
                        puts_(" ");
                        dec(maps[z][h].hist[q % HIST]);
                    }
                }
            puts_("\n");
            unlock(&out_lock);
        }
        u32 ci = at_index(f, i, part), cl = __atomic_load_n(&c_last[ci], __ATOMIC_SEQ_CST);
        if ((x < c->snap_c[ci] && !HVFLUSH) || x > cl) wrong(c, "older code", h, i, v, c->snap_c[ci], cl);
        c->checked++;
    }
    __atomic_store_n(&c->epoch, c->epoch + 1, __ATOMIC_SEQ_CST);
    if (kernel) kernel_out(c);
    c->batches++;
}
static void change_number(Cpu *c) { // one number in a frame: from the kernel's plain mapping, or where it is mapped here
    u32 h = rnd(c) % HOMES, f = h * VARIANTS + rnd(c) % VARIANTS, i = rnd(c) % SLOTS, part = 0;
    const Fn *t = &fn[h][i];
    if (t->kind == CALL || t->kind == CALL_IND || (MIDWAY && t->kind == WAIT)) part = rnd(c) & 1;
    if (h >= UHOMES) kernel_in(c);
    u32 s = space_of(c, h);
    volatile u32 *to = 0;
    Map *m = 0;
    if ((rnd(c) & 1) && (h >= UHOMES || s < SPACES)) { // here, if it may be written
        m = &maps[s][h];
        lock(&m->lock);
        if ((m->pte & P) && (m->pte & W) && m->hist[m->last % HIST] != NONE) {
            f = m->hist[m->last % HIST];
            if (!HVFLUSH) invlpg(va_of(h));
            to = (volatile u32 *)(va_of(h) + t->imm[part]);
        }
    }
    if (!to) to = (volatile u32 *)((u8 *)phys(frames[f]) + t->imm[part]);
    if (!(__atomic_load_n(&refs[f], __ATOMIC_ACQUIRE) & OUT) || m) {
        lock(&c_lock[f]);
        u32 k = at_index(f, i, part), n = c_last[k] + 1;
        if (!(refs[f] & OUT)) {
            if (*to != number(f, i, part, n - 1)) wrong(c, "number read as data", h, i, *to, number(f, i, part, n - 1), (u64)to);
            __atomic_store_n(&c_last[k], n, __ATOMIC_SEQ_CST);
            if (rnd(c) & 1)
                *to = number(f, i, part, n);
            else {
                u32 v = number(f, i, part, n);
                __asm__ volatile("xchgl %0, %1" : "+r"(v), "+m"(*to) : : "memory");
            }
            __atomic_store_n(&c_told[k], n, __ATOMIC_SEQ_CST);
            c->changes++;
        }
        unlock(&c_lock[f]);
    }
    if (m) unlock(&m->lock);
    if (h >= UHOMES) kernel_out(c);
}
static void write_page(Cpu *c, u32 f) { // with its lock: all of it, eight bytes at once, so each number is written at once
    for (u32 k = 0; k < SLOTS * 2; k++)
        __atomic_store_n(&c_last[at_index(f, 0, 0) + k], c_last[at_index(f, 0, 0) + k] + 1, __ATOMIC_SEQ_CST);
    build(c->page, f / VARIANTS, f, false);
    u64 n = 512;
    const void *from = c->page;
    void *to = phys(frames[f]);
    __asm__ volatile("rep movsq" : "+c"(n), "+S"(from), "+D"(to) : : "memory");
    for (u32 k = 0; k < SLOTS * 2; k++) __atomic_store_n(&c_told[at_index(f, 0, 0) + k], c_last[at_index(f, 0, 0) + k], __ATOMIC_SEQ_CST);
}
static void reuse(Cpu *c) { // a frame that is mapped nowhere: when nobody can be running it any more it's something else for a while
    if (!c->limbo) {
        u32 f = rnd(c) % FRAMES, none = 0;
        lock(&c_lock[f]);
        if (__atomic_compare_exchange_n(&refs[f], &none, OUT, false, __ATOMIC_SEQ_CST, __ATOMIC_RELAXED)) {
            c->limbo = f + 1;
            for (u32 i = 0; i < ncpus; i++) c->limbo_epoch[i] = __atomic_load_n(&cpus[i].epoch, __ATOMIC_SEQ_CST);
        }
        unlock(&c_lock[f]);
        return;
    }
    for (u32 i = 0; i < ncpus; i++)
        if ((c->limbo_epoch[i] & 1) && i != c->id && __atomic_load_n(&cpus[i].epoch, __ATOMIC_SEQ_CST) == c->limbo_epoch[i]) return;
    u32 f = c->limbo - 1;
    lock(&c_lock[f]);
    memset(phys(frames[f]), rnd(c) & 1 ? 0xCC : 0, 4096);
    write_page(c, f);
    unlock(&c_lock[f]);
    __atomic_store_n(&refs[f], 0, __ATOMIC_SEQ_CST);
    c->limbo = 0;
    c->reused++;
}
static u32 loop_of(Cpu *c, u32 *h) { // the page of a loop that another processor runs just now, if there is one, and the space
    Cpu *o = &cpus[(c->id + 1 + rnd(c) % (ncpus > 1 ? ncpus - 1 : 1)) % ncpus];
    u32 loops = __atomic_load_n(&o->loops, __ATOMIC_ACQUIRE);
    for (u32 r = rnd(c) % HOMES, k = 0; loops && k < HOMES; k++)
        if (loops >> (r + k) % HOMES & 1) {
            *h = (r + k) % HOMES;
            return *h < UHOMES ? group_of(__atomic_load_n(&o->space, __ATOMIC_RELAXED) % (SPACES + 1)) : space_of(o, *h);
        }
    return NONE;
}
static void change_map(Cpu *c, u32 there) { // there: this page of this processor's own, + 1; 0: any
    u32 h = rnd(c) % HOMES,
        s = h < UHOMES ? group_of(rnd(c) % SPACES)
            : KOWN     ? rnd(c) % KSETS
                       : SPACES,
        many = rnd(c) % 8 ? 1 : 1 + rnd(c) % 6, aim = NONE, at = 0;
    if (there) {
        h = there - 1;
        s = space_of(c, h);
        many = 1;
    } else if (INTR && (rnd(c) & 7)) {
        aim = loop_of(c, &at);
        if (aim != NONE && (at >= UHOMES || aim < SPACES)) {
            h = at;
            s = aim;
            many = 1;
            there = 1;
        }
    }
    bool user = KOWN ? h < UHOMES : s < SPACES;
    if (user) { // it mustn't get other tables meanwhile
        __atomic_add_fetch(&spaces[s].readers, 1, __ATOMIC_SEQ_CST);
        if (__atomic_load_n(&spaces[s].closing, __ATOMIC_SEQ_CST)) {
            __atomic_sub_fetch(&spaces[s].readers, 1, __ATOMIC_ACQ_REL);
            return;
        }
    }
    for (u32 r = rnd(c) % (there ? 5 : 16); many--; h++) {
        if (h == UHOMES || h == HOMES) break;
        Map *m = &maps[s][h];
        lock(&m->lock);
        volatile u64 *pte = pte_at(s, h);
        u8 now = m->hist[m->last % HIST];
        c->why = CHANGE;
        if (r < 3)
            map_new(c, m, s, h);
        else if (r < 5) {
            map_none(c, m, s, h);
            c->why = CHANGE;
            map_new(c, m, s, h);
        } else if (r < 7)
            map_none(c, m, s, h);
        else if (now != NONE) { // nothing that matters to who runs it
            u64 v = *pte;
            if ((v ^ m->pte) & ~(A | D)) wrong(c, "entry read back", h, 0, v, m->pte, s);
            if (r < 10)
                v = (v & ~SOFT) | soft_bits(c) | (v & NX);
            else if (r < 13) {
                if (rnd(c) & 1)
                    __atomic_fetch_and(pte, ~A, __ATOMIC_SEQ_CST);
                else
                    __asm__ volatile("lock btrq $5, %0" : "+m"(*pte) : : "memory", "cc");
                v = m->pte & ~A;
            } else if (r < 15)
                v ^= W;
            else
                v |= A | D;
            if (r < 10 || r >= 13) *pte = v;
            m->pte = v;
        }
        unlock(&m->lock);
        c->changes++;
    }
    if (user) __atomic_sub_fetch(&spaces[s].readers, 1, __ATOMIC_ACQ_REL);
}
static void work(Cpu *c, u64 rounds) {
    enter(c);
    for (u64 n = 0; n < rounds; n++) {
        ack(c);
        if (spaces[c->space].closing || !(rnd(c) & 7)) enter(c);
        batch(c, KOWN || HVFLUSH || MIDWAY ? (rnd(c) & 3) != 0 : !(rnd(c) & 3));
        u32 r = rnd(c) % 64;
        if (r < (INTR ? CHANGES / 4 : CHANGES))
            change_number(c); // rarely with INTR: code that is written to belongs to one space again
        else if (r < 2 * CHANGES)
            change_map(c, 0);
        else if (r == 60) {
            u32 f = rnd(c) % FRAMES;
            lock(&c_lock[f]);
            if (!(refs[f] & OUT)) write_page(c, f);
            unlock(&c_lock[f]);
        } else if (r == 61)
            reuse(c);
        else if (KOWN && r == 63) {
            if (rnd(c) & 3)
                another_set(c);
            else
                new_set(c);
        } else if (r == 62 && (PROGRAMS || NEWS || !(rnd(c) & 3))) {
            another_process(c);
            enter(c);
        }
    }
    while (c->limbo) {
        u32 was = c->limbo;
        reuse(c);
        if (c->limbo == was) relax();
    }
    leave(c);
    __atomic_store_n(&c->over, 1, __ATOMIC_SEQ_CST);
}
static struct {
    u16 limit;
    u64 base;
} __attribute__((packed)) gdtr, idtr;
static void gate(int v, void *h, int dpl) {
    u64 a = (u64)h;
    idt[v].off0 = (u16)a;
    idt[v].sel = 8;
    idt[v].attr = (u8)(0x8E | dpl << 5);
    idt[v].off1 = (u16)(a >> 16);
    idt[v].off2 = (u32)(a >> 32);
}
#if VM
static u64 tsc(void) {
    u32 a, d;
    __asm__ volatile("lfence; rdtsc" : "=a"(a), "=d"(d));
    return (u64)d << 32 | a;
}
static void start_others(void) { // common/start.s has their first instructions
    outb(0x21, 0xFF);
    outb(0xA1, 0xFF);
    memcpy((void *)(PHYSMAP + 0x8000), (void *)(PHYSMAP + 0x100200), 0x200);
    for (int i = 0; i < 3 && ncpus > 1; i++) {
        wrmsr(0x830, i ? 0xC4608 : 0xC4500);
        u64 t = tsc();
        while (tsc() - t < 40000000) pause();
    }
}
#endif
void kmain(u64 ram, u64 id) {
#if VM
    wrmsr(0x1B, rdmsr(0x1B) | 0xC00);
    id = (u32)rdmsr(0x802);
#endif
    if (!id) {
        ncpus = VM ? VM : inl(0xF5);
        if (ncpus == 0xFFFFFFFF) ncpus = 1; // the harness that plays QEMU
        if (ncpus > CPUS) ncpus = CPUS;
        boot_root = read_cr3() & ADDR;
        gdt[1] = 0x00AF9A000000FFFFULL;
        gdt[2] = 0x00CF92000000FFFFULL;
        gdt[3] = 0x00CFFA000000FFFFULL;
        gdt[4] = 0x00CFF2000000FFFFULL;
        gdt[5] = 0x00AFFA000000FFFFULL;
        if (INTR) {
            gate(TELL, isr64, 0);
            gate(TICK, isr64, 0);
        }
        gate(255, isr255, 0);
        gate(3, isr3, 0);
        gate(6, isr6, 0);
        gate(13, isr13, 0);
        gate(14, isr14, 0);
        gate(128, isr128, 3);
        gdtr.limit = sizeof gdt - 1;
        gdtr.base = (u64)gdt;
        idtr.limit = sizeof idt - 1;
        idtr.base = (u64)idt;
#if VM
        start_others();
#endif
        for (u32 i = 0; i < CPUS; i++) {
            cpus[i].id = i;
            cpus[i].space = SPACES;
            cpus[i].kstack = (u64)stacks[i] + sizeof stacks[i];
            cpus[i].seed = SEED * 1000003ULL + i;
            for (u32 k = 0; k < 3; k++) cpus[i].udata[k] = frame_alloc();
        }
    } else
        while (!__atomic_load_n(&ready, __ATOMIC_ACQUIRE)) pause();
    if (id >= CPUS)
        for (;;) __asm__("hlt");
    u64 t = (u64)&tss[id];
    gdt[8 + 2 * id] = ((t & 0xffff) << 16) | ((t >> 16 & 0xff) << 32) | (0x89ULL << 40) | ((t >> 24 & 0xff) << 56) | (sizeof tss[0] - 1);
    gdt[9 + 2 * id] = t >> 32;
    __asm__ volatile("lgdt %0\n lidt %1\n mov %3, %%ds\n mov %3, %%es\n mov %2, %%ss"
        :
        : "m"(gdtr), "m"(idtr), "r"(0x10), "r"(0x23)); // ds and es: what 32-bit code in ring 3 needs
    tss[id].rsp[0] = cpus[id].kstack;
    __asm__ volatile("ltr %%ax" : : "a"(0x40 + 16 * (u32)id));
    wrmsr(0xC0000080, rdmsr(0xC0000080) | 0x801);
    wrmsr(0xC0000101, (u64)&cpus[id]);
    wrmsr(0xC0000102, PROGRAMS ? TEB : 0);
    __asm__ volatile("mov %%cr0, %%rax\n or $0x10000, %%rax\n mov %%rax, %%cr0" : : : "rax"); // WP
#if VM
    __asm__ volatile(
        "mov %%cr4, %%rax\n or $0x40600, %%rax\n mov %%rax, %%cr4\n xorl %%ecx, %%ecx\n xorl %%edx, %%edx\n movl $7, %%eax\n xsetbv"
        :
        :
        : "rax", "rcx", "rdx"); // AVX on, as every Windows has it: without, the engine shares no code
#endif
    Cpu *c = &cpus[id];
#if INTR
    intr_on(c);
#endif
    if (!id) {
        design(c);
        for (u32 h = 0; h < HOMES; h++) build(c->page, h, h * VARIANTS, true); // where everything is
        for (u32 k = 0; k < SNAP; k++) c_last[k] = c_told[k] = 1;
#if INTR
        for (u32 h = 0; h < HOMES; h++)
            for (u32 i = 0; i < SLOTS; i++)
                for (u32 k = 0; k < 2; k++)
                    if (!k || fn[h][i].kind == CALL || fn[h][i].kind == CALL_IND) {
                        u32 at = fn[h][i].imm[k] + 4;
                        loaded[h][at / 8] |= (u8)(1u << (at & 7));
                    }
#endif
        for (u32 f = 0; f < FRAMES; f++) {
            frames[f] = frame_alloc();
            build(c->page, f / VARIANTS, f, true);
            memcpy(phys(frames[f]), c->page, 4096);
        }
        driver_frame = frame_alloc();
        static const u8 driver[] = {0xAD, 0x85, 0xC0, 0x74, 0x04, 0xFF, 0xD0, 0xEB, 0xF7, 0xCD,
            0x80}; // lodsl; test; jz out; call *; jmp back; out: int $0x80. In 32-bit code the same bytes
        static const u8 driver64[] = {
            0x48, 0xAD, 0x48, 0x85, 0xC0, 0x74, 0x04, 0xFF, 0xD0, 0xEB, 0xF5, 0xCD, 0x80}; // the same with 64-bit addresses in the script
        if (HIGH)
            memcpy(phys(driver_frame), driver64, sizeof driver64);
        else
            memcpy(phys(driver_frame), driver, sizeof driver);
        for (u32 i = 0; i <= PROGRAMS; i++) { // the last one doesn't say
            program_frame[i] = frame_alloc();
            u64 *b = phys(program_frame[i]);
            b[6] = i < PROGRAMS ? TEB : 0;
            b[12] = TEB + 0x800;
            b[0x102] = 0x7FF600000000ULL + ((u64)i << 20);
        }
        for (pool_n = 0; pool_n < POOL; pool_n++) pool[pool_n] = frame_alloc();
        if (HVFLUSH) { // who this is, which nobody knows, and where the hypervisor puts its call
            for (u32 i = 0; i < CPUS; i++) hv_input[i] = frame_alloc();
            hv_page = frame_alloc();
            wrmsr(0x40000000, WINDOWS ? 0x0001040A00000000ULL : 0x8100000000000001ULL);
            wrmsr(0x40000001, hv_page | 1);
        }
        if (KOWN)
            for (u32 k = 0; k < KSETS; k++) {
                for (u32 i = 0; i < 3; i++) ksets[k].tab[i] = table_take();
                phys(ksets[k].tab[0])[(KX >> 30) & 511] = ksets[k].tab[1] | P | W | A;
                phys(ksets[k].tab[1])[(KX >> 21) & 511] = ksets[k].tab[2] | P | W | A;
            }
        u64 l = boot_root; // tables for the kernel's pages, before anybody copies the root
        if (!KOWN)
            for (int v = 3; v > 0; v--) {
                u64 *e = phys(l) + ((KX >> (12 + 9 * v)) & 511);
                if (!(*e & P)) *e = frame_alloc() | P | W | A;
                l = *e & ADDR;
            }
        for (u32 s = 0; s <= SPACES; s++)
            for (u32 h = 0; h < HOMES; h++) maps[s][h].hist[0] = NONE;
        for (u32 k = 0; k < (KOWN ? KSETS : 1); k++)
            for (u32 h = UHOMES; h < HOMES; h++) map_new(c, &maps[KOWN ? k : SPACES][h], KOWN ? k : SPACES, h);
        for (u32 s = 0; s < SPACES; s += 1 + TWINS) space_new(c, s);
        __atomic_store_n(&ready, 1, __ATOMIC_RELEASE);
    }
    work(c, ROUNDS);
    __atomic_add_fetch(&done, 1, __ATOMIC_SEQ_CST);
    if (id)
        for (;;) __asm__("hlt");
    while (__atomic_load_n(&done, __ATOMIC_ACQUIRE) < ncpus) pause();
    u64 batches = 0, checked = 0, changes = 0, faults = 0, bad = 0, skipped = 0, news = 0, reused = 0;
    for (u32 i = 0; i < ncpus; i++) {
        Cpu *p = &cpus[i];
        batches += p->batches;
        checked += p->checked;
        changes += p->changes;
        faults += p->faults;
        bad += p->wrong;
        skipped += p->skipped;
        news += p->news;
        reused += p->reused;
    }
    puts_(bad ? "FAIL " : "PASS ");
    dec(batches);
    puts_(" batches on ");
    dec(ncpus);
    puts_(" processor(s), ");
    dec(checked);
    puts_(" functions checked (");
    dec(skipped);
    puts_(" not against the mappings), ");
    dec(changes);
    puts_(" changes, ");
    dec(faults);
    puts_(" faults, ");
    dec(news);
    puts_(" new spaces, ");
    dec(reused);
    puts_(" frames reused, ");
    if (KOWN) {
        dec(switches);
        puts_(" switches and ");
        dec(renewals);
        puts_(" renewals of parts, ");
    }
#if NOTES
    u64 waits = 0, strict = 0, under = 0;
    for (u32 i = 0; i < ncpus; i++) {
        waits += cpus[i].waits;
        strict += cpus[i].strict;
        under += cpus[i].under;
    }
    dec(waits);
    puts_(INTR ? " interrupts, " : " waits, ");
    dec(strict);
    puts_(" changes in them, ");
    if (INTR) {
        dec(under);
        puts_(" right where they came, ");
    }
#endif
    dec(bad);
    puts_(" wrong\n");
    outl(0xF4, bad ? 1 : 0);
    for (;;) __asm__("hlt");
}
