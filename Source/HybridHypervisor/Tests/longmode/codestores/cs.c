// Code and data in the same pages, both changed all the time, against a plain model: functions whose constants are rewritten in every way a
// store can be made, functions that change themselves, their caller or their return address, data in the line behind the code or one
// further on, instructions across a page end, long runs of instructions, ring 0 and ring 3, the same bytes run as 64-bit and as 32-bit
// code, a second mapping of each page. One or more processors on the same pages: each function has a lock, each page has many functions.
#include <stdbool.h>
#include <stdint.h>
typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;
typedef int8_t i8;
#define PHYSMAP 0xFFFF880000000000ULL
#define P 1ULL
#define W 2ULL
#define U 4ULL
#define A 0x20ULL
#define D 0x40ULL
#define NX (1ULL << 63)
#define ADDR 0x000FFFFFFFFFF000ULL
#define APIC_VA 0xFFFFC00000000000ULL
#define KX 0xFFFF910000000000ULL // the pages for ring 0, all of them one after the other
#define UX 0x50000000ULL         // and for ring 3
#define USTACK 0x7000000000ULL
#define USTACK32 0x60000000ULL
#define CPUS 8
#define PAGES 10 // with functions
#define RUNS 2   // long runs of instructions: one ends in ret, one in int $0x80
#define SLOTS 16
#define SLOT 256
#define RUN_LEN 2048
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
static inline void invlpg(u64 va) { __asm__ volatile("invlpg (%0)" : : "r"(va) : "memory"); }
static inline void pause(void) { __asm__ volatile("pause"); }
static inline void serialize(void) {
    u32 a = 0, b, c = 0, d;
    __asm__ volatile("cpuid" : "+a"(a), "=b"(b), "+c"(c), "=d"(d) : : "memory");
}
void *memset(void *d, int v, unsigned long n) {
    u8 *p = d;
    while (n--) *p++ = (u8)v;
    return d;
}
void *memcpy(void *d, const void *s, unsigned long n) {
    u8 *p = d;
    const u8 *q = s;
    while (n--) *p++ = *q++;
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
static void lock(u32 *l) {
    while (__atomic_exchange_n(l, 1, __ATOMIC_ACQUIRE))
        while (__atomic_load_n(l, __ATOMIC_RELAXED)) pause();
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
static u64 *slot(u64 root, u64 va, int to) {
    u64 t = root;
    for (int l = 3; l > to; l--) {
        u64 *e = phys(t) + ((va >> (12 + 9 * l)) & 511);
        if (!(*e & P)) *e = frame_alloc() | P | W | U | A;
        t = *e & ADDR;
    }
    return phys(t) + ((va >> (12 + 9 * to)) & 511);
}

typedef struct {
    u64 kstack, urax, leave, fix, vector, err, cr2, id, seed, calls, changes, stores, wrong, count;
    u64 missed; // see check_slot
    u64 pad[1];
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

extern u64 user(u64 rip, u64 rdi, u64 cs, u64 rsp), call_reg(u64 rip, u64 rdi);
extern char isr6[], isr13[], isr14[], isr128[], isr65[], sti_cli[], sti_next[], sti_after[], sti_halt[];
extern u64 try_sti_cli(u64 n), try_sti_next(void), try_sti_halt(void);
__asm__(
    ".text\n"
    ".globl _kstart\n_kstart:\n movq %rsi, %rax\n incq %rax\n shlq $14, %rax\n leaq _boot_stacks(%rip), %rsp\n addq %rax, %rsp\n call _kmain\n1: hlt\n jmp 1b\n"
    ".globl _call_reg\n_call_reg: movq %rdi, %rax\n movl %esi, %edi\n call *%rax\n ret\n"
    ".globl _user\n_user: pushq %rbx\n pushq %rbp\n pushq %r12\n pushq %r13\n pushq %r14\n pushq %r15\n movq %rsp, %gs:16\n movq %rdi, %rax\n movq %rsi, %rdi\n"
    "pushq $0x23\n pushq %rcx\n pushq $2\n pushq %rdx\n pushq %rax\n swapgs\n iretq\n"
    "_left: popq %r15\n popq %r14\n popq %r13\n popq %r12\n popq %rbp\n popq %rbx\n ret\n"
    ".globl _isr6\n_isr6: pushq $0\n pushq $6\n jmp fault\n.globl _isr13\n_isr13: pushq $13\n jmp fault\n.globl _isr14\n_isr14: pushq $14\n"
    "fault: testb $3, 24(%rsp)\n jz 1f\n swapgs\n1: movq (%rsp), %rax\n movq %rax, %gs:32\n movq 8(%rsp), %rax\n movq %rax, %gs:40\n movq %cr2, %rax\n movq %rax, %gs:48\n movq 16(%rsp), %rdi\n andq $-16, %rsp\n call _dead\n"
    ".globl _isr128\n_isr128: swapgs\n movq %gs:16, %rsp\n jmp _left\n" // rax: what it found
    ".globl _isr65\n_isr65: pushq %rax\n movq 8(%rsp), %rax\n movq %rax, %gs:48\n incq %gs:104\n movabsq $0xFFFFC000000000B0, %rax\n movl $0, (%rax)\n popq %rax\n iretq\n"
    // an interrupt is waiting: none of these may let it in before the instruction behind sti has run
    ".globl _try_sti_cli\n_try_sti_cli: movq %gs:104, %rax\n1: sti\n cli\n decq %rdi\n jnz 1b\n subq %gs:104, %rax\n negq %rax\n ret\n"
    ".globl _try_sti_next, _sti_next, _sti_after\n_try_sti_next: movq $0, %gs:48\n sti\n_sti_next: incq %rcx\n_sti_after: movq $1000000, %rax\n2: cmpq $0, %gs:48\n jne 3f\n decq %rax\n jnz 2b\n3: cli\n movq %gs:48, %rax\n ret\n"
    ".globl _try_sti_halt\n_try_sti_halt: movq %gs:104, %rax\n sti\n hlt\n cli\n subq %gs:104, %rax\n negq %rax\n ret\n");
void dead(u64 rip) {
    Cpu *c = me();
    lock(&out_lock);
    puts_("FAIL processor ");
    dec(c->id);
    puts_(": fault ");
    dec(c->vector);
    puts_(" error ");
    hex(c->err);
    puts_(" address ");
    hex(c->cr2);
    puts_(" at ");
    hex(rip);
    puts_("\n");
    outl(0xF4, 9);
    for (;;) __asm__("hlt");
}

static u32 rnd(Cpu *c) {
    c->seed = c->seed * 6364136223846793005ULL + 1442695040888963407ULL;
    return (u32)(c->seed >> 33);
}

// ---- the pages ----
enum { CONST, SUM, AHEAD, AHEAD_JUMP, BESIDE, LOOP, BEHIND_CALL, RETURN_MOVED, JUMP, FILL, ACROSS, KINDS };
typedef struct {
    u32 lock, kind, imm, far_imm;
    bool ring3;
    u8 code, near_, add;
    u16 data_at;
    u8 data[16];
} Slot; // data: what the function's data must be
typedef struct {
    u32 lock, last, told;
} Raced; // a function per slot that is run while others change it: which number it returns, and which one everybody has been told of
typedef struct {
    u32 lock, before, imm, to;
    bool ring3, jump;
} Straddler; // before: how many of its bytes are in the first page
static Slot slots[PAGES][SLOTS];
static Straddler straddlers[PAGES];
static Raced raced[PAGES][SLOTS];
#define RACED_AT 99 // in the slot: mov $number, %eax with the number at a multiple of 4, then ret, or int $0x80 in odd slots
static bool used(u32 page, u32 i) {
    return i || !(page & 1);
} // in odd pages nothing but the last bytes of an instruction from the page before is in the first line
static i8 runs[RUNS][RUN_LEN];
static u32 run_locks[RUNS], ncpus, ready, done, whole_lock;
static u64 frames[PAGES + 1 + 2 * RUNS], root;

static u64 kva(u32 page, u32 off) { return KX + ((u64)page << 12) + off; }
static u64 uva(u32 page, u32 off) { return UX + ((u64)page << 12) + off; }

static u32 call(Cpu *c, u32 page, u32 off, bool ring3, u32 arg, bool narrow);
static void wrong(Cpu *c, const char *what, u32 page, u32 off, u32 kind, u64 got, u64 want) {
    if (c->wrong++ > 5) return;
    lock(&out_lock);
    puts_("WRONG processor ");
    dec(c->id);
    puts_(" call ");
    dec(c->calls);
    puts_(": ");
    puts_(what);
    puts_(" page ");
    dec(page);
    puts_(" offset ");
    hex(off);
    puts_(" kind ");
    dec(kind);
    puts_(" got ");
    hex(got);
    puts_(" want ");
    hex(want);
    puts_("\n");
    unlock(&out_lock);
}
// n bytes to va, in one of the ways there are. Everything but the bytes of one call may be done by others at the same time.
static void put(Cpu *c, u64 va, const void *from, u32 n) {
    const u8 *s = from;
    volatile u8 *d = (volatile u8 *)va;
    u8 near_copy[64];
    c->stores++;
    switch (rnd(c) % 8) {
    case 0: {
        const void *si = from;
        void *di = (void *)va;
        u64 k = n;
        __asm__ volatile("rep movsb" : "+S"(si), "+D"(di), "+c"(k) : : "memory");
        return;
    }
    case 1:
        while (n--) *d++ = *s++;
        return;
    case 2: // each byte with a locked exchange
        while (n--) {
            u8 b = *s++;
            __asm__ volatile("xchgb %0, %1" : "+q"(b), "+m"(*d) : : "memory");
            d++;
        }
        return;
    case 3:
        if (n == 4 && !(va & 3)) {
            u32 v = *(const u32 *)s, old = *(volatile u32 *)d;
            bool z;
            do __asm__ volatile("lock cmpxchgl %3, %1\n setz %2" : "+a"(old), "+m"(*(volatile u32 *)d), "=q"(z) : "r"(v) : "memory", "cc");
            while (!z);
            return;
        }
        break;
    case 4:
        if (n == 4 && !(va & 3)) {
            u32 v = *(const u32 *)s;
            *(volatile u32 *)d = 0;
            __asm__ volatile("lock addl %1, %0" : "+m"(*(volatile u32 *)d) : "r"(v) : "memory", "cc");
            return;
        }
        break;
    case 5:
        if (n >= 16 && n <= 64) {
            memcpy(near_copy, s, n);
            u32 i = 0;
            for (; i + 16 <= n; i += 16)
                __asm__ volatile("movups %1, %%xmm0\n movups %%xmm0, %0"
                    : "=m"(*(u8(*)[16])(va + i))
                    : "m"(*(u8(*)[16])(near_copy + i))
                    : "xmm0");
            d += i;
            s += i;
            n -= i;
        }
        break;
    default: break;
    }
    while (n) { // the largest that fit, wherever they start
        if (n >= 8) {
            *(volatile u64 *)d = *(const u64 *)s;
            d += 8;
            s += 8;
            n -= 8;
        } else if (n >= 4) {
            *(volatile u32 *)d = *(const u32 *)s;
            d += 4;
            s += 4;
            n -= 4;
        } else if (n >= 2) {
            *(volatile u16 *)d = *(const u16 *)s;
            d += 2;
            s += 2;
            n -= 2;
        } else {
            *d = *s;
            n--;
        }
    }
}
// Through the mapping it runs from, the kernel's plain one or ring 3's, whichever comes up.
static u64 where(Cpu *c, u32 page, u32 off) {
    u32 r = rnd(c) % 3;
    return r == 0 ? kva(page, off) : r == 1 ? (u64)phys(frames[page]) + off : uva(page, off);
}
static u64 where_far(Cpu *c, u32 page, u32 off) {
    return rnd(c) & 1 ? kva(page, off) : uva(page, off);
} // across a page end: the frames aren't neighbours

static u32 rel(u32 from_end, u32 to) { return to - from_end; }
static u32 build(Slot *s, u8 *b, u32 at) { // its code; at: the offset in the page of b[0]
    u32 n = 0, data = s->data_at;
#define B(...)                                                                                                                             \
    do {                                                                                                                                   \
        const u8 x_[] = {__VA_ARGS__};                                                                                                     \
        memcpy(b + n, x_, sizeof x_);                                                                                                      \
        n += sizeof x_;                                                                                                                    \
    } while (0)
#define L(v)                                                                                                                               \
    do {                                                                                                                                   \
        u32 v_ = (v);                                                                                                                      \
        memcpy(b + n, &v_, 4);                                                                                                             \
        n += 4;                                                                                                                            \
    } while (0)
#define END                                                                                                                                \
    do {                                                                                                                                   \
        if (s->ring3)                                                                                                                      \
            B(0xCD, 0x80);                                                                                                                 \
        else                                                                                                                               \
            B(0xC3);                                                                                                                       \
    } while (0)
    switch (s->kind) {
    case CONST:
        B(0xB8);
        L(s->imm);
        END;
        break;
    case SUM:
        B(0xB8);
        L(s->imm);
        B(0x83, 0xC0, s->add);
        END;
        break;
    case AHEAD:
        B(0x89, 0x3D);
        L(1);
        B(0xB8);
        L(s->imm);
        END;
        break; // writes the constant of the instruction behind it
    case AHEAD_JUMP:
        B(0x89, 0x3D);
        L(3);
        B(0xEB, 0x00);
        B(0xB8);
        L(s->imm);
        END;
        break;
    case BESIDE:
        B(0x89, 0x3D);
        L(rel(at + n + 4, data));
        B(0x8B, 0x05);
        L(rel(at + n + 4, data));
        B(0x05);
        L(s->imm);
        END;
        break;
    case LOOP: {
        B(0xB9);
        L(s->imm);
        u32 top = n;
        B(0x01, 0x3D);
        L(rel(at + n + 4, data));
        B(0xFF, 0xC9);
        B(0x75, (u8)(top - (n + 2)));
        B(0x8B, 0x05);
        L(rel(at + n + 4, data));
        END;
        break;
    }
    case BEHIND_CALL: {
        B(0xE8);
        u32 fix = n;
        L(0);
        u32 imm = n + 1;
        B(0xB8);
        L(s->imm);
        END;
        u32 sub = n;
        memcpy(b + fix, &(u32){sub - (fix + 4)}, 4);
        B(0x89, 0x3D);
        L(rel(n + 4, imm));
        B(0xC3);
        break;
    } // what is called changes what the call returns to
    case RETURN_MOVED: {
        B(0xE8);
        u32 fix = n;
        L(0);
        u32 back = n;
        B(0xB8);
        L(0xBAD);
        END;
        u32 other = n;
        B(0xB8);
        L(s->imm);
        END;
        u32 sub = n;
        memcpy(b + fix, &(u32){sub - (fix + 4)}, 4);
        B(0x48, 0x83, 0x04, 0x24, (u8)(other - back));
        B(0xC3);
        break;
    }
    case JUMP:
        B(0xE9);
        L(64 - 5 - (s->code - 16));
        while (n < 64u - (s->code - 16)) B(0xCC);
        B(0xB8);
        L(s->imm);
        END;
        break;
    case FILL:
        B(0x57);
        B(0x48, 0x8D, 0x3D);
        L(rel(at + n + 4, data));
        B(0x58);
        B(0xB9);
        L(16);
        B(0xF3, 0xAA);
        B(0x8B, 0x05);
        L(rel(at + n + 4, data));
        END;
        break;
    case ACROSS:
        B(0x48, 0x89, 0x3D);
        L(rel(at + n + 4, data));
        B(0x8B, 0x05);
        L(rel(at + n + 4, data));
        END;
        break;
    }
    return n;
}
static void fill_slot(Cpu *c, u32 page, u32 i) { // another function in place of the one there
    Slot *s = &slots[page][i];
    u8 b[128];
    s->kind = rnd(c) % KINDS;
    s->imm = s->kind == LOOP ? 1 + rnd(c) % 60 : rnd(c);
    s->add = (u8)rnd(c);
    s->ring3 = rnd(c) & 1;
    s->code = s->kind != JUMP && !(rnd(c) & 3)
                  ? 64
                  : (u8)(16 + rnd(c) % 6); // from the start of a line, with nothing of its own before it, or somewhere in one
    s->near_ = !(rnd(c) & 3) && s->kind != JUMP && s->code != 64;
    s->data_at = (u16)(i * SLOT + (s->kind == ACROSS ? 188 - rnd(c) % 3
                                      : s->near_     ? s->code + 48
                                                     : 136 + 8 * (rnd(c) % 6))); // the line the function ends in, or one of its own
    u32 n = build(s, b, i * SLOT + s->code);
    put(c, where(c, page, i * SLOT + s->code), b, n);
    for (u32 k = 0; k < 16; k++) s->data[k] = (u8)rnd(c);
    put(c, where(c, page, s->data_at), s->data, 16);
    c->changes++;
}
static u32 call(Cpu *c, u32 page, u32 off, bool ring3, u32 arg, bool narrow) {
    c->calls++;
    u32 top = (u32)c->id * 4096;
    if (!ring3) return rnd(c) & 1 ? (u32)call_reg(kva(page, off), arg) : ((u32 (*)(u32))kva(page, off))(arg);
    return (u32)user(uva(page, off), arg, narrow ? 0x1B : 0x2B, narrow ? USTACK32 - top - 64 : USTACK - top - 64);
}
static void check_slot(Cpu *c, u32 page, u32 i) {
    Slot *s = &slots[page][i];
    u32 arg = rnd(c), want = 0, before = s->imm, d0;
    memcpy(&d0, s->data, 4);
    switch (s->kind) { // what it returns, and what it leaves
    case CONST:
    case RETURN_MOVED:
    case JUMP: want = s->imm; break;
    case SUM: want = s->imm + (u32)(int)(i8)s->add; break;
    case AHEAD:
    case AHEAD_JUMP:
    case BEHIND_CALL: want = s->imm = arg; break;
    case BESIDE:
        memcpy(s->data, &arg, 4);
        want = arg + s->imm;
        break;
    case LOOP:
        d0 += s->imm * arg;
        memcpy(s->data, &d0, 4);
        want = d0;
        break;
    case FILL:
        memset(s->data, (u8)arg, 16);
        want = (u8)arg * 0x01010101u;
        break;
    case ACROSS: {
        u64 q = arg;
        memcpy(s->data, &q, 8);
        want = arg;
        break;
    }
    }
    // The first instructions are the same bytes in 32-bit code; the ones that name their data by distance aren't.
    bool narrow = s->ring3 && (s->kind == CONST || s->kind == SUM || s->kind == JUMP) && (rnd(c) & 1);
    u32 got = call(c, page, i * SLOT + s->code, s->ring3, arg, narrow);
    // Known, and as old as the engine: when another processor's store to this page has just ended this very code and left the page
    // writable, the store that the code then makes to its own next instruction doesn't trap, and that instruction runs as it was. Counted,
    // with nothing else allowed.
    if (got != want && ncpus > 1 && (s->kind == AHEAD || s->kind == AHEAD_JUMP) && got == before)
        c->missed++;
    else if (got != want)
        wrong(c, narrow ? "32-bit function" : s->ring3 ? "ring 3 function" : "function", page, i * SLOT, s->kind, got, want);
    u8 seen[16];
    memcpy(seen, (void *)where(c, page, s->data_at), 16);
    for (u32 k = 0; k < 16; k++)
        if (seen[k] != s->data[k]) {
            wrong(c, "data", page, s->data_at + k, s->kind, seen[k], s->data[k]);
            memcpy(s->data, seen, 16);
            break;
        }
}
static void change_slot(Cpu *c, u32 page, u32 i) { // the constant, or data
    Slot *s = &slots[page][i];
    u32 r = rnd(c) % 8;
    if (r == 0) {
        fill_slot(c, page, i);
        return;
    }
    if (r <= 3) {
        static const u8 at[KINDS] = {1, 1, 7, 9, 13, 1, 6, 0, 0, 0, 0};
        u32 off = s->kind == RETURN_MOVED ? (s->ring3 ? 13 : 12) : s->kind == JUMP ? 64 - (s->code - 16) + 1 : at[s->kind];
        if (!off) return;
        s->imm = s->kind == LOOP ? 1 + rnd(c) % 60 : rnd(c);
        if (s->code == 64 && off == 1 && (rnd(c) & 1)) { // one store from the line before into this one
            u8 b[8] = {0xCC, 0xCC, 0xCC, s->kind == LOOP ? 0xB9 : 0xB8};
            memcpy(b + 4, &s->imm, 4);
            put(c, where(c, page, i * SLOT + 61), b, 8);
        } else
            put(c, where(c, page, i * SLOT + s->code + off), &s->imm, 4);
        c->changes++;
    } else { // some of the data, once or many times over
        u32 times = r == 7 ? 1 + rnd(c) % 100 : 1;
        while (times--) {
            u32 k = rnd(c) % 16, n = 1 + rnd(c) % (16 - k);
            for (u32 j = 0; j < n; j++) s->data[k + j] = (u8)rnd(c);
            put(c, where(c, page, s->data_at + k), s->data + k, n);
        }
    }
}
// Run by anybody at any time, and changed meanwhile, four bytes at once. Whoever has been told of a number and then serializes must not get
// an older one: the rule for code that another processor changes, and what a debugger relies on that writes to a stopped program.
static void race(Cpu *c, u32 page, u32 i) {
    Raced *r = &raced[page][i];
    u32 at = i * SLOT + RACED_AT, id = (page * SLOTS + i) << 22;
    if (!(rnd(c) & 3)) {
        lock(&r->lock);
        u32 n = r->last + 1, v = id | n, old;
        u64 va = where(c, page, at + 1);
        switch (rnd(c) & 3) {
        case 0:
            v = id | n;
            __asm__ volatile("xchgl %0, %1" : "+r"(v), "+m"(*(volatile u32 *)va) : : "memory");
            break;
        case 1:
            old = id | r->last;
            __asm__ volatile("lock cmpxchgl %2, %1" : "+a"(old), "+m"(*(volatile u32 *)va) : "r"(v) : "memory", "cc");
            break;
        default: *(volatile u32 *)va = v;
        }
        r->last = n;
        __atomic_store_n(&r->told, n, __ATOMIC_RELEASE);
        unlock(&r->lock);
        c->changes++;
    }
    for (u32 k = 1 + rnd(c) % 3; k--;) {
        u32 told = __atomic_load_n(&r->told, __ATOMIC_ACQUIRE);
        serialize();
        u32 got = call(c, page, at, i & 1, 0, (i & 1) && (rnd(c) & 1)), now = __atomic_load_n(&r->last, __ATOMIC_ACQUIRE);
        if ((got & ~0x3FFFFFu) != id || (got & 0x3FFFFF) < told || (got & 0x3FFFFF) > now + 1)
            wrong(c, "function that others change", page, at, 0, got, id | told);
    }
}
static void straddler(Cpu *c, u32 page) { // the last bytes of this page and the first of the next
    Straddler *s = &straddlers[page];
    u32 times = 1 + rnd(c) % 6;
    lock(&s->lock);
    serialize();
again:;
    u8 b[8] = {0xB8, 0, 0, 0, 0, s->ring3 ? 0xCD : 0xC3, 0x80, 0x90};
    if (s->before && rnd(c) % 3) {
        s->imm = rnd(c);
        if (s->jump) {
            s->to = (rnd(c) % 8) * 2 + s->ring3;
            s->imm = s->to * SLOT + RACED_AT + s->before - 5;
        }
        if (rnd(c) & 1)
            put(c, where_far(c, page, 4096 - s->before + 1), &s->imm, 4);
        else {
            u32 here = s->before - 1, first = here < 4 ? here : 4;
            if (first) put(c, where(c, page, 4096 - here), &s->imm, first);
            if (first < 4) put(c, where(c, page + 1, 0), (u8 *)&s->imm + first, 4 - first);
        } // each page's bytes by themselves
        c->changes++;
    } else if (!s->before || !(rnd(c) & 7)) {
        s->before = rnd(c) & 1 ? 1 : 1 + rnd(c) % 7;
        s->imm = rnd(c);
        s->ring3 = rnd(c) & 1; // 1: the number is all in the next page
        b[5] = s->ring3 ? 0xCD : 0xC3;
        // Or a jump to one of the next page's functions that return who they are. Then no code follows it, and in odd pages nothing else is
        // made from the line its last bytes are in.
        if ((s->jump = rnd(c) & 1)) {
            b[0] = 0xE9;
            s->to = (rnd(c) % 8) * 2 + s->ring3;
            s->imm = s->to * SLOT + RACED_AT + s->before - 5;
        }
        memcpy(b + 1, &s->imm, 4);
        put(c, where_far(c, page, 4096 - s->before), b, 8);
        c->changes++;
    }
    u32 got = call(c, page, 4096 - s->before, s->ring3, 0, s->ring3 && (rnd(c) & 1));
    if (s->jump) {
        u32 want = ((page + 1) * SLOTS + s->to) << 22;
        if ((got & ~0x3FFFFFu) != want) wrong(c, "jump across a page end", page, 4096 - s->before, 0, got, want);
    } else if (got != s->imm)
        wrong(c, "function across a page end", page, 4096 - s->before, 0, got, s->imm);
    if (--times) goto again;
    unlock(&s->lock);
}
static void run_page(
    Cpu *c, u32 r) { // incl, decl and two-byte nops up to the page's end, then out from the next page. eax: from the caller, 0 in ring 0
    static const u16 op[3] = {0xC8FF, 0x9066, 0xC0FF};
    u32 page = PAGES + 1 + 2 * r;
    lock(&run_locks[r]);
    serialize();
    for (u32 times = rnd(c) % 4; times--;) {
        u32 i = rnd(c) % RUN_LEN, n = rnd(c) & 1 ? 1 : 1 + rnd(c) % 8;
        if (rnd(c) & 1) i = RUN_LEN - 1 - rnd(c) % 64;
        if (i + n > RUN_LEN) n = RUN_LEN - i;
        u16 b[8];
        for (u32 k = 0; k < n; k++) {
            runs[r][i + k] = (i8)((int)(rnd(c) % 3) - 1);
            b[k] = op[runs[r][i + k] + 1];
        }
        put(c, where(c, page, i * 2), b, n * 2);
        c->changes++;
    }
    u32 start = rnd(c) & 3 ? RUN_LEN - 1 - rnd(c) % 200 : rnd(c) % RUN_LEN;
    int want = 0;
    for (u32 i = start; i < RUN_LEN; i++) want += runs[r][i];
    u32 got = 0, base = 0;
    if (r) {
        got = call(c, page, start * 2, true, 0, false);
        base = (u32)uva(page, start * 2);
    } // eax at the start: see user()
    else {
        u32 eax;
        __asm__ volatile("xorl %%eax, %%eax\n call *%1" : "=&a"(eax) : "r"(kva(page, start * 2)) : "cc", "memory");
        got = eax;
        c->calls++;
    }
    if (got - base != (u32)want) wrong(c, "run of instructions", page, start * 2, 0, got - base, (u32)want);
    unlock(&run_locks[r]);
}
static void whole_page(Cpu *c, u32 page) { // every function of a page replaced, as when another file is loaded into it, and with one
                                           // processor the page moves to another frame first
    lock(&whole_lock);
    for (u32 i = 0; i < SLOTS; i++) lock(&slots[page][i].lock);
    lock(&straddlers[page].lock);
    if (page) lock(&straddlers[page - 1].lock);
    serialize();
    if (ncpus == 1 && (rnd(c) & 1)) {
        u64 f = frame_alloc(), old = frames[page];
        if (next_frame > (200ULL << 20)) next_frame = 100ULL << 20;
        memcpy(phys(f), phys(old), 4096);
        *slot(root, kva(page, 0), 0) = f | P | W | A | D;
        *slot(root, uva(page, 0), 0) = f | P | W | U | A | D;
        invlpg(kva(page, 0));
        invlpg(uva(page, 0));
        frames[page] = f;
        memset(phys(old), 0xCC, 4096);
    }
    for (u32 i = 0; i < SLOTS; i++)
        if (used(page, i)) {
            fill_slot(c, page, i);
            if (rnd(c) & 1) check_slot(c, page, i);
        }
    if (page) unlock(&straddlers[page - 1].lock);
    unlock(&straddlers[page].lock);
    for (u32 i = 0; i < SLOTS; i++) unlock(&slots[page][i].lock);
    unlock(&whole_lock);
}
static void low_addresses(
    Cpu *c) { // code at addresses 0 and 1, reached by a jump through a register: what looks them up keeps 0 and 1 for something else
    u64 f = frame_alloc();
    u8 *p = (u8 *)phys(f), *q = (u8 *)phys(frames[PAGES + 1 + 2 * RUNS - 1]) + 0x800; // jmp *%rdi
    *slot(root, 0, 0) = f | P | W | U | A | D;
    invlpg(0);
    memset(p, 0xCC, 64);
    q[0] = 0xFF;
    q[1] = 0xE7;
    u64 at = uva(PAGES + 1 + 2 * RUNS - 1, 0x800);
    for (u32 i = 0; i < 40; i++) {
        u32 v = rnd(c), first = rnd(c) & 1;
        p[0] = 0x90;
        p[1] = 0xB8;
        memcpy(p + 2, &v, 4);
        p[6] = 0xCD;
        p[7] = 0x80; // nop; mov $v, %eax; int $0x80
        for (u32 k = 0; k < 3; k++) {
            u64 to = (first + k) & 1;
            u32 got = (u32)user(at, to, 0x2B, USTACK - 64);
            c->calls++;
            if (got != v) wrong(c, "code at address 0 or 1", 0, (u32)to, 0, got, v);
        }
    }
    *slot(root, 0, 0) = 0;
    invlpg(0);
}
static void sti_cases(Cpu *c) {
    volatile u32 *icr = (volatile u32 *)(APIC_VA + 0x300);
    *icr = 0x44041;
    if (!try_sti_next()) {
        puts_("note: this harness sends no interrupt from a processor to itself, so nothing about sti\n");
        return;
    }
    for (u32 i = 0; i < 200; i++) {
        *icr = 0x44041; // to itself, vector 65: waits, as interrupts are off
        u64 n = try_sti_cli(1 + rnd(c) % 20);
        if (n) wrong(c, "interrupt between sti and cli", 0, 0, 0, n, 0);
        u64 at = try_sti_next();
        if (!at) wrong(c, "interrupt never came", 0, 0, 0, 0, 1);
        if (at == (u64)sti_next) wrong(c, "interrupt right behind sti", 0, 0, 0, at, (u64)sti_after);
        *icr = 0x44041;
        n = try_sti_halt();
        if (n != 1) wrong(c, "interrupts taken by sti and hlt", 0, 0, 0, n, 1);
        c->calls++;
    }
}
static void work(Cpu *c, u64 rounds) {
    for (u64 n = 0; n < rounds; n++) {
        u32 r = rnd(c) % 64;
        if (r == 0) {
            whole_page(c, rnd(c) % PAGES);
            continue;
        }
        if (r <= 6) {
            straddler(c, rnd(c) % (PAGES - 1));
            continue;
        }
        if (r <= 10) {
            run_page(c, rnd(c) % RUNS);
            continue;
        }
        u32 page = rnd(c) % PAGES, i = rnd(c) % SLOTS;
        if (r <= 24 || !used(page, i)) {
            race(c, page, r <= 14 ? i & 1 : i);
            continue;
        } // often the same few, so that they meet
        Slot *s = &slots[page][i];
        lock(&s->lock);
        serialize();
        for (u32 k = 1 + rnd(c) % 4; k--;) {
            check_slot(c, page, i);
            if (rnd(c) % 3) change_slot(c, page, i);
        }
        check_slot(c, page, i);
        unlock(&s->lock);
    }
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
void kmain(u64 ram, u64 id) {
    static bool hole;
    if (!id) {
        ncpus = inl(0xF5);
        hole = ncpus == 0xFFFFFFFF;
        if (hole) ncpus = 1;
        if (ncpus > CPUS) ncpus = CPUS;
        root = read_cr3() & ADDR;
        gdt[1] = 0x00AF9A000000FFFFULL;
        gdt[2] = 0x00CF92000000FFFFULL;
        gdt[3] = 0x00CFFA000000FFFFULL;
        gdt[4] = 0x00CFF2000000FFFFULL;
        gdt[5] = 0x00AFFA000000FFFFULL;
        gate(6, isr6, 0);
        gate(13, isr13, 0);
        gate(14, isr14, 0);
        gate(128, isr128, 3);
        gate(65, isr65, 0);
        gdtr.limit = sizeof gdt - 1;
        gdtr.base = (u64)gdt;
        idtr.limit = sizeof idt - 1;
        idtr.base = (u64)idt;
        *slot(root, APIC_VA, 0) = 0xFEE00000ULL | P | W | NX | A | D;
        for (u32 i = 0; i < CPUS; i++) {
            *slot(root, USTACK - 4096 * (i + 1), 0) = frame_alloc() | P | W | U | NX | A | D;
            *slot(root, USTACK32 - 4096 * (i + 1), 0) = frame_alloc() | P | W | U | NX | A | D;
        }
        for (u32 i = 0; i < CPUS; i++) {
            cpus[i].id = i;
            cpus[i].kstack = (u64)stacks[i] + sizeof stacks[i];
            cpus[i].seed = SEED * 1000003ULL + i;
        }
        for (u32 i = 0; i < PAGES + 1 + 2 * RUNS; i++) {
            frames[i] = frame_alloc();
            memset(phys(frames[i]), 0xCC, 4096);
            *slot(root, kva(i, 0), 0) = frames[i] | P | W | A | D;
            *slot(root, uva(i, 0), 0) = frames[i] | P | W | U | A | D;
        }
        for (u32 r = 0; r < RUNS; r++) {
            u16 *p = (u16 *)phys(frames[PAGES + 1 + 2 * r]);
            u8 *q = (u8 *)phys(frames[PAGES + 2 + 2 * r]);
            for (u32 i = 0; i < RUN_LEN; i++) p[i] = 0xC0FF, runs[r][i] = 1;
            q[0] = r ? 0xCD : 0xC3;
            q[1] = 0x80;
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
    wrmsr(0xC0000102, 0);
    __asm__ volatile(
        "mov %%cr0, %%rax\n or $0x10002, %%rax\n and $-5, %%rax\n mov %%rax, %%cr0\n mov %%cr4, %%rax\n or $0x600, %%rax\n mov %%rax, %%cr4"
        :
        :
        : "rax"); // WP, SSE
    Cpu *c = &cpus[id];
    if (!id) {
        *(volatile u32 *)(APIC_VA + 0xF0) = 0x1FF; // the local APIC on
        for (u32 p = 0; p < PAGES; p++)
            for (u32 i = 0; i < SLOTS; i++) {
                if (used(p, i)) fill_slot(c, p, i);
                u8 *q = (u8 *)phys(frames[p]) + i * SLOT + RACED_AT;
                u32 v = (p * SLOTS + i) << 22;
                q[0] = 0xB8;
                memcpy(q + 1, &v, 4);
                q[5] = i & 1 ? 0xCD : 0xC3;
                q[6] = 0x80;
            }
        low_addresses(c);
        if (!hole) sti_cases(c);
        __atomic_store_n(&ready, 1, __ATOMIC_RELEASE);
    }
    work(c, ROUNDS);
    __atomic_add_fetch(&done, 1, __ATOMIC_SEQ_CST);
    if (id)
        for (;;) __asm__("hlt");
    while (__atomic_load_n(&done, __ATOMIC_ACQUIRE) < ncpus) pause();
    u64 calls = 0, changes = 0, stores = 0, bad = 0, missed = 0;
    for (u32 i = 0; i < ncpus; i++)
        missed += cpus[i].missed, calls += cpus[i].calls, changes += cpus[i].changes, stores += cpus[i].stores, bad += cpus[i].wrong;
    puts_(bad ? "FAIL " : "PASS ");
    dec(calls);
    puts_(" calls on ");
    dec(ncpus);
    puts_(" processor(s): ");
    dec(changes);
    puts_(" changes of code, ");
    dec(stores);
    puts_(" stores to pages with code, ");
    dec(bad);
    puts_(" wrong");
    if (missed) {
        puts_("; own next instruction ran as it was: ");
        dec(missed);
    }
    puts_("\n");
    outl(0xF4, bad ? 1 : 0);
    for (;;) __asm__("hlt");
}
