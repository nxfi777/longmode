// Page tables changed at random, in every way a store can be made, against a plain model of what each access must then do: the value read,
// the fault and its error code, and the accessed and dirty bits. RAM, devices in the middle of RAM's address range, tables, code. One or
// more processors on one table, each with entries of its own, plus software bits that all of them change in shared entries.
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
#define G 0x100ULL
#define NX (1ULL << 63)
#define ADDR 0x000FFFFFFFFFF000ULL
#define SOFT (7ULL << 9 | 0x7FULL << 52)
#define APIC_VA 0xFFFFC00000000000ULL
#define UWIN 0x40000000ULL         // the user window: a table of its own
#define KWIN 0xFFFF900000000000ULL // and the kernel's
#define UCODE 0x400000ULL
#define USTACK 0x7000000000ULL
#define CPUS 8
#define FRAMES 48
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
static inline void invlpg(u64 va) { __asm__ volatile("invlpg (%0)" : : "r"(va) : "memory"); }
static inline void pause(void) { __asm__ volatile("pause"); }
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
    while (__atomic_exchange_n(l, 1, __ATOMIC_ACQUIRE)) pause();
}
static void unlock(u32 *l) { __atomic_store_n(l, 0, __ATOMIC_RELEASE); }

static inline u64 *phys(u64 pa) { return (u64 *)(PHYSMAP + pa); }
static u64 next_frame = 64ULL << 20, high_base;
static u64 frame_alloc(void) {
    u64 f = next_frame;
    next_frame += 4096;
    memset(phys(f), 0, 4096);
    return f;
}
static u64 *slot(u64 root, u64 va, int to) { // the entry at level to, 0 being the last
    u64 t = root;
    for (int l = 3; l > to; l--) {
        u64 *e = phys(t) + ((va >> (12 + 9 * l)) & 511);
        if (!(*e & P)) *e = frame_alloc() | P | W | U | A;
        t = *e & ADDR;
    }
    return phys(t) + ((va >> (12 + 9 * to)) & 511);
}

typedef struct {
    u64 kstack, urax; // gs:0, gs:8
    u64 leave;        // gs:16, where to go on after ring 3
    u64 fix;          // gs:24, where to go on after a fault in ring 0
    u64 vector, err, cr2, id, value, seed, ops, faults, notes, wrong;
    u64 pad[2];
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

// Ring 0 accesses with a way out, ring 3 ones that end in int 0x80 or a fault. All return with cpu->vector: 0 when nothing was wrong.
extern u64 load0(u64 va), store0(u64 va, u64 v), call0(u64 va), user(u64 rip, u64 rdi, u64 rsi, u64 rsp);
extern char u_load[], u_store[], u_code[], u_code_end[], isr6[], isr13[], isr14[], isr128[], isr64[];
__asm__(
    ".text\n"
    ".globl _kstart\n_kstart:\n movq %rsi, %rax\n incq %rax\n shlq $14, %rax\n leaq _boot_stacks(%rip), %rsp\n addq %rax, %rsp\n call _kmain\n1: hlt\n jmp 1b\n"
    ".globl _load0\n_load0: leaq 1f(%rip), %rax\n movq %rax, %gs:24\n movq (%rdi), %rax\n1: ret\n"
    ".globl _store0\n_store0: leaq 1f(%rip), %rax\n movq %rax, %gs:24\n movq %rsi, (%rdi)\n1: ret\n"
    ".globl _call0\n_call0: leaq 1f(%rip), %rax\n movq %rax, %gs:24\n movq %rsp, %gs:16\n call *%rdi\n1: movq %gs:16, %rsp\n ret\n"
    ".globl _user\n_user: pushq %rbx\n pushq %rbp\n pushq %r12\n pushq %r13\n pushq %r14\n pushq %r15\n movq %rsp, %gs:16\n movq %rdi, %rax\n movq %rsi, %rdi\n movq %rdx, %rsi\n"
    "pushq $0x23\n pushq %rcx\n pushq $2\n pushq $0x2B\n pushq %rax\n swapgs\n iretq\n"
    "_left: popq %r15\n popq %r14\n popq %r13\n popq %r12\n popq %rbp\n popq %rbx\n ret\n"
    ".globl _isr6\n_isr6: pushq $0\n pushq $6\n jmp fault\n.globl _isr13\n_isr13: pushq $13\n jmp fault\n.globl _isr14\n_isr14: pushq $14\n"
    "fault: testb $3, 24(%rsp)\n jnz 3f\n" // from ring 0: vector, error, rip, cs, flags, rsp, ss
    "pushq %rax\n movq 8(%rsp), %rax\n movq %rax, %gs:32\n movq 16(%rsp), %rax\n movq %rax, %gs:40\n movq %cr2, %rax\n movq %rax, %gs:48\n movq %gs:24, %rax\n testq %rax, %rax\n jz _dead\n"
    "movq %rax, 24(%rsp)\n movq $0, %gs:24\n popq %rax\n addq $16, %rsp\n iretq\n"
    "3: swapgs\n movq (%rsp), %rax\n movq %rax, %gs:32\n movq 8(%rsp), %rax\n movq %rax, %gs:40\n movq %cr2, %rax\n movq %rax, %gs:48\n movq %gs:16, %rsp\n xorl %eax, %eax\n jmp _left\n"
    ".globl _isr128\n_isr128: swapgs\n movq %gs:16, %rsp\n jmp _left\n" // rax: what it found
    ".globl _isr64\n_isr64: pushq %rax\n movabsq $0xFFFFC000000000B0, %rax\n movl $0, (%rax)\n popq %rax\n iretq\n"
    ".globl _u_code, _u_load, _u_store, _u_code_end\n.p2align 6\n_u_code:\n_u_load: movq (%rdi), %rax\n int $0x80\n.p2align 6\n_u_store: movq %rsi, (%rdi)\n int $0x80\n_u_code_end:\n");
void dead(void) {
    Cpu *c = me();
    lock(&out_lock);
    puts_("FAIL processor ");
    dec(c->id);
    puts_(": fault ");
    dec(c->vector);
    puts_(" error ");
    hex(c->err);
    puts_(" at ");
    hex(c->cr2);
    puts_("\n");
    outl(0xF4, 9);
    for (;;) __asm__("hlt");
}

static u64 frames[FRAMES], root, *utable, *ktable, *utable2, *ptes[CPUS][2], shared_frame;
static u32 ncpus, ready, done;
static bool hole;
static u32 rnd(Cpu *c) {
    c->seed = c->seed * 6364136223846793005ULL + 1442695040888963407ULL;
    return (u32)(c->seed >> 33);
}
static u64 tag_of(u64 pa) { return 0x7A60000000000000ULL ^ pa; }
static bool in_ram(u64 pa) { return hole ? pa < (1ULL << 30) || (pa >= 1ULL << 32 && pa < high_base + (1ULL << 30)) : pa < high_base; }

// One entry changed from what it is to v, in one of the ways there are. How: for the message.
static u32 put(Cpu *c, volatile u64 *e, u64 v) {
    u64 old = *e, was = old;
    for (;;) {
        u32 how = rnd(c) % 10;
        switch (how) {
        case 0:
        case 1: *e = v; return how;
        case 2: __asm__ volatile("xchgq %0, %1" : "+r"(v), "+m"(*e) : : "memory"); return how;
        case 3: { // compare and exchange, first with a value it hasn't got
            u64 wrong = old ^ 0x200, x = wrong;
            bool z;
            __asm__ volatile("lock cmpxchgq %3, %1\n setz %2" : "+a"(x), "+m"(*e), "=q"(z) : "r"(v ^ 0x400) : "memory", "cc");
            if (z) {
                c->wrong++;
                return 90;
            }
            do {
                x = old = *e;
                __asm__ volatile("lock cmpxchgq %3, %1\n setz %2" : "+a"(x), "+m"(*e), "=q"(z) : "r"(v) : "memory", "cc");
            } while (!z);
            return how;
        }
        case 4:
            __asm__ volatile("lock xorq %1, %0" : "+m"(*e) : "r"(old ^ v) : "memory", "cc");
            return how; // (nobody else changes this entry but the processor's own walks, which only set A and D of a present one)
        case 5: {
            u64 d = v - old;
            __asm__ volatile("lock xaddq %0, %1" : "+r"(d), "+m"(*e) : : "memory", "cc");
            return how;
        }
        case 6: // two halves, the one with the present bit last when it appears and first when it goes
            if (v & P) {
                if (old & P) continue;
                ((volatile u32 *)e)[1] = (u32)(v >> 32);
                ((volatile u32 *)e)[0] = (u32)v;
            } else {
                ((volatile u32 *)e)[0] = (u32)v;
                ((volatile u32 *)e)[1] = (u32)(v >> 32);
            }
            return how;
        case 7: // one bit
            if (!(was ^ v) || ((was ^ v) & ((was ^ v) - 1))) continue;
            {
                u64 b = (u64)__builtin_ctzll(was ^ v);
                if (v >> b & 1)
                    __asm__ volatile("lock btsq %1, %0" : "+m"(*e) : "r"(b) : "memory", "cc");
                else
                    __asm__ volatile("lock btrq %1, %0" : "+m"(*e) : "r"(b) : "memory", "cc");
            }
            return how;
        case 8: {
            void *di = (void *)e;
            u64 n = 1;
            __asm__ volatile("rep stosq" : "+D"(di), "+c"(n) : "a"(v) : "memory");
            return how;
        }
        default: {
            u64 from = v;
            const void *si = &from;
            void *di = (void *)e;
            u64 n = 1;
            __asm__ volatile("rep movsq" : "+S"(si), "+D"(di), "+c"(n) : : "memory");
            return how;
        }
        }
    }
}
static u64 new_value(Cpu *c, u64 old) {
    u32 r = rnd(c) % 100;
    u64 soft = ((u64)rnd(c) << 9 & (7ULL << 9)) | ((u64)rnd(c) << 52 & (0x7FULL << 52));
    if (r < 22) return 0;
    if (r < 28) return ((u64)rnd(c) << 12 & ADDR) | soft; // not present, as an entry that says where a page went
    if (r < 40 && (old & P)) return (old & ~SOFT) | soft;
    if (r < 48 && (old & P)) return old & ~A;
    if (r < 52 && (old & P)) return old & ~D;
    if (r < 57 && (old & P)) return old ^ W;
    if (r < 60 && (old & P)) return old ^ NX;
    u64 pa;
    u32 kind = rnd(c) % 16;
    if (kind == 0)
        pa = hole ? 0x40000000ULL + ((u64)(rnd(c) % 0x9F000) << 12)
                  : high_base + ((u64)(rnd(c) % 256) << 12); // a device, below the top of RAM where there is a hole
    else if (kind == 1)
        pa = (hole ? high_base + (1ULL << 30) : high_base + (1ULL << 24)) + ((u64)(rnd(c) % 256) << 12); // beyond RAM
    else
        pa = frames[c->id * (FRAMES / CPUS) + rnd(c) % (FRAMES / CPUS)]; // each processor writes to frames of its own
    u64 v = pa | P | soft;
    if (rnd(c) & 3) v |= W;
    if (rnd(c) & 3) v |= U;
    if (rnd(c) & 1) v |= A;
    if (rnd(c) & 1) v |= D | A;
    if (rnd(c) & 1) v |= NX;
    if (!(rnd(c) & 7)) v |= G;
    return v;
}
static void wrong(Cpu *c, const char *what, u64 va, u64 pte, u64 now, u64 got, u64 want, u32 how, u32 ring) {
    if (c->wrong++ > 3) return;
    lock(&out_lock);
    puts_("FAIL ");
    puts_(what);
    puts_(" at ");
    hex(va);
    puts_(" ring ");
    dec(ring);
    puts_(" entry ");
    hex(pte);
    puts_(" now ");
    hex(now);
    puts_(" got ");
    hex(got);
    puts_(" instead of ");
    hex(want);
    puts_(" stored by ");
    dec(how);
    puts_(" vector ");
    dec(c->vector);
    puts_(" error ");
    hex(c->err);
    puts_(" processor ");
    dec(c->id);
    puts_(" operation ");
    dec(c->ops);
    puts_("\n");
    unlock(&out_lock);
}
static void one_access(Cpu *c, u64 va, volatile u64 *e, u64 pte, u32 how) {
    u32 kind = rnd(c) % 5, ring = (rnd(c) & 1) ? 3 : 0; // read, read, write, write, run
    kind = kind < 2 ? 0 : kind < 4 ? 1 : 2;
    u64 pa = pte & ADDR, got = 0, val = c->seed ^ 0x1234567;
    bool ram = in_ram(pa) || !(pte & P);
    if (kind == 2 && !ram) kind = 0; // running from a device goes to the host
    bool wr = kind == 1, ex = kind == 2;
    u64 err = (wr ? 2 : 0) | (ring ? 4 : 0) | (ex ? 16 : 0);
    bool faults = !(pte & P);
    if (!faults && ((ring && !(pte & U)) || (wr && !(pte & W)) || (ex && (pte & NX)))) faults = true, err |= 1;
    c->vector = 0;
    if (!ring) {
        if (kind == 0)
            got = load0(va);
        else if (kind == 1)
            store0(va + 0x100, val);
        else
            got = call0(va + 0x900);
    } else {
        u64 sp = USTACK - 4096 * 2 * c->id - 64;
        if (kind == 0)
            got = user(UCODE + (u64)(u_load - u_code), va, 0, sp);
        else if (kind == 1)
            user(UCODE + (u64)(u_store - u_code), va + 0x100, val, sp);
        else
            got = user(va + 0x800, 0, 0, sp);
    }
    u64 now = *e;
    u64 touched = va + (kind == 1 ? 0x100 : kind == 2 ? (ring ? 0x800 : 0x900) : 0);
    if (faults) {
        c->faults++;
        if (c->vector != 14 || c->err != err || c->cr2 != touched) {
            wrong(c, "no such fault", touched, pte, now, c->err, err, how, ring);
            return;
        }
        if ((now ^ pte) & ~A) wrong(c, "entry after a fault", touched, pte, now, now, pte, how, ring);
        return;
    }
    if (c->vector) {
        wrong(c, "fault", touched, pte, now, c->vector, 0, how, ring);
        return;
    }
    u64 want = pte | A | (wr ? D : 0);
    if (now != want) wrong(c, "accessed and dirty", touched, pte, now, now, want, how, ring);
    if (kind == 1) {
        if (ram && *(volatile u64 *)((u64)phys(pa) + 0x100) != val)
            wrong(c, "stored value", touched, pte, now, *(volatile u64 *)((u64)phys(pa) + 0x100), val, how, ring);
        if (!ram && hole && phys(0x3000)[0] != val)
            wrong(c, "value stored to a device", touched, pte, now, phys(0x3000)[0], val, how, ring);
    } else {
        u64 w = kind == 2 ? (u32)tag_of(pa) : ram ? tag_of(pa) : hole ? pa * 3 : 0;
        if (kind == 0 && !ram && hole && pa >> 12 == 0xD0000) return; // its interrupt controller
        if (got != w) wrong(c, kind == 2 ? "code" : "value", touched, pte, now, got, w, how, ring);
    }
}
static void work(Cpu *c, u32 rounds) {
    u32 first = 8 + (u32)c->id * 24, n = 24; // of each table's 512 entries
    u64 model[2][24], bits = 0;
    for (u32 t = 0; t < 2; t++)
        for (u32 i = 0; i < n; i++) model[t][i] = 0;
    for (u32 r = 0; r < rounds; r++) {
        c->ops++;
        u32 t = rnd(c) & 1, i = rnd(c) % n;
        volatile u64 *e = &(t ? ktable : utable)[first + i];
        u64 va = (t ? KWIN : UWIN) + ((u64)(first + i) << 12), was = *e, how = 99;
        if (rnd(c) % 4) {
            u64 v = new_value(c, was);
            how = put(c, e, v);
            u64 sees = *e;
            // Another reading of the entry may find A set at once, as a processor may walk to a present entry whenever it likes. Never D.
            if (sees != v && !((sees ^ v) == A && (v & P))) wrong(c, "entry just stored", va, v, sees, sees, v, (u32)how, 0);
            if (sees != v) c->notes++;
            model[t][i] = v;
            if (was & P) {
                if (rnd(c) % 8)
                    invlpg(va);
                else if (t || (v & G) || (was & G))
                    invlpg(va);
                else
                    write_cr3(read_cr3());
            }
        }
        u64 pte = *e;
        if ((pte ^ model[t][i]) & ~(A | D)) wrong(c, "entry", va, model[t][i], pte, pte, model[t][i], (u32)how, 0);
        if (rnd(c) % 4) one_access(c, va, e, pte, (u32)how);
        // A software bit of this processor's own, in entries that all of them change and use.
        if (!(rnd(c) & 7)) {
            u32 k = rnd(c) % 8;
            u64 bit = 1ULL << (52 + c->id % 7);
            volatile u64 *s = &utable[400 + k];
            if (c->id < 7) {
                if (!!(*s & bit) != (bits >> k & 1))
                    wrong(c, "somebody else's change took this one's back", UWIN + ((400 + k) << 12), bits, *s, *s, bits, 0, 0);
                switch (rnd(c) & 3) {
                case 0: __asm__ volatile("lock xorq %1, %0" : "+m"(*s) : "r"(bit) : "memory", "cc"); break;
                case 1: {
                    u64 o;
                    do o = *s;
                    while (!__sync_bool_compare_and_swap(s, o, o ^ bit));
                    break;
                }
                case 2:
                    if (bits >> k & 1)
                        __asm__ volatile("lock andq %1, %0" : "+m"(*s) : "r"(~bit) : "memory", "cc");
                    else
                        __asm__ volatile("lock orq %1, %0" : "+m"(*s) : "r"(bit) : "memory", "cc");
                    break;
                default: {
                    u64 b = 52 + c->id % 7;
                    __asm__ volatile("lock btcq %1, %0" : "+m"(*s) : "r"(b) : "memory", "cc");
                }
                }
                bits ^= 1ULL << k;
            }
            u64 got = load0(UWIN + ((u64)(400 + k) << 12));
            if (got != tag_of(shared_frame)) wrong(c, "shared page", UWIN + ((400 + k) << 12), *s, *s, got, tag_of(shared_frame), 0, 0);
        }
        // The whole user table swapped for its twin, by processor 0 when it is alone: same entries, elsewhere.
        if (ncpus == 1 && !(rnd(c) & 1023)) {
            u64 *pd = slot(root, UWIN, 1), other = (u64)utable2 - PHYSMAP;
            memcpy(utable2, utable, 4096);
            *pd = other | P | W | U | A;
            u64 *x = utable;
            utable = utable2;
            utable2 = x;
            write_cr3(read_cr3());
            invlpg(UWIN);
            for (u32 k = 0; k < 512; k++) invlpg(UWIN + ((u64)k << 12));
        }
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
    if (!id) {
        ncpus = inl(0xF5);
        hole = ncpus == 0xFFFFFFFF; // the harness that plays QEMU: 1 GB, a hole up to 4 GB, 1 GB more
        if (hole) ncpus = 1;
        if (ncpus > CPUS) ncpus = CPUS;
        high_base = hole ? 1ULL << 32 : ram;
        root = read_cr3() & ADDR;
        gdt[1] = 0x00AF9A000000FFFFULL;
        gdt[2] = 0x00CF92000000FFFFULL;
        gdt[3] = gdt[4] = 0x00CFF2000000FFFFULL;
        gdt[5] = 0x00AFFA000000FFFFULL;
        gate(6, isr6, 0);
        gate(13, isr13, 0);
        gate(14, isr14, 0);
        gate(128, isr128, 3);
        gate(64, isr64, 0);
        gdtr.limit = sizeof gdt - 1;
        gdtr.base = (u64)gdt;
        idtr.limit = sizeof idt - 1;
        idtr.base = (u64)idt;
        *slot(root, APIC_VA, 0) = 0xFEE00000ULL | P | W | NX | A | D;
        u64 code = frame_alloc();
        memcpy(phys(code), u_code, (u64)(u_code_end - u_code));
        *slot(root, UCODE, 0) = code | P | U | A;
        for (u32 i = 0; i < CPUS * 2; i++) *slot(root, USTACK - 4096 * (i + 1), 0) = frame_alloc() | P | W | U | NX | A | D;
        for (u32 i = 0; i <= FRAMES; i++) {
            u64 f = i % 5 == 4 && hole ? high_base + (4ULL << 20) + (u64)i * 4096 : frame_alloc();
            u8 *p = (u8 *)phys(f);
            memset(p, 0, 4096);
            *(u64 *)p = tag_of(f);
            for (u32 k = 0; k < 2; k++) {
                u8 *q = p + 0x800 + k * 0x100;
                q[0] = 0xB8;
                *(u32 *)(q + 1) = (u32)tag_of(f);
                q[5] = k ? 0xC3 : 0xCD;
                q[6] = 0x80;
            } // mov $tag, %eax; int $0x80, or ret
            if (i < FRAMES)
                frames[i] = f;
            else
                shared_frame = f;
        }
        utable = (u64 *)((u64)slot(root, UWIN, 0) & ~0xFFFULL);
        ktable = (u64 *)((u64)slot(root, KWIN, 0) & ~0xFFFULL);
        utable2 = phys(frame_alloc());
        for (u32 k = 0; k < 8; k++) utable[400 + k] = shared_frame | P | W | U | A | D;
        for (u32 i = 0; i < CPUS; i++) {
            cpus[i].id = i;
            cpus[i].kstack = (u64)stacks[i] + sizeof stacks[i];
            cpus[i].seed = SEED * 1000003ULL + i;
        }
        __atomic_store_n(&ready, 1, __ATOMIC_RELEASE);
    } else
        while (!__atomic_load_n(&ready, __ATOMIC_ACQUIRE)) pause();
    if (id >= CPUS)
        for (;;) __asm__("hlt");
    u64 t = (u64)&tss[id];
    gdt[8 + 2 * id] = ((t & 0xffff) << 16) | ((t >> 16 & 0xff) << 32) | (0x89ULL << 40) | ((t >> 24 & 0xff) << 56) | (sizeof tss[0] - 1);
    gdt[9 + 2 * id] = t >> 32;
    __asm__ volatile("lgdt %0\n lidt %1\n mov %2, %%ds\n mov %2, %%es\n mov %2, %%ss" : : "m"(gdtr), "m"(idtr), "r"(0x10));
    tss[id].rsp[0] = cpus[id].kstack;
    __asm__ volatile("ltr %%ax" : : "a"(0x40 + 16 * (u32)id));
    wrmsr(0xC0000080, rdmsr(0xC0000080) | 0x801);
    wrmsr(0xC0000101, (u64)&cpus[id]);
    wrmsr(0xC0000102, 0);
    __asm__ volatile("mov %%cr0, %%rax\n or $0x10000, %%rax\n mov %%rax, %%cr0\n mov %%cr4, %%rax\n or $0x80, %%rax\n mov %%rax, %%cr4"
        :
        :
        : "rax"); // WP, global pages
    if (hole && !id) *(volatile u64 *)phys(0x3000) = 0;
    work(&cpus[id], ROUNDS);
    __atomic_add_fetch(&done, 1, __ATOMIC_SEQ_CST);
    if (id)
        for (;;) __asm__("hlt");
    while (__atomic_load_n(&done, __ATOMIC_ACQUIRE) < ncpus) pause();
    u64 ops = 0, faults = 0, notes = 0, bad = 0;
    for (u32 i = 0; i < ncpus; i++) ops += cpus[i].ops, faults += cpus[i].faults, notes += cpus[i].notes, bad += cpus[i].wrong;
    puts_(bad ? "FAIL " : "PASS ");
    dec(ops);
    puts_(" steps on ");
    dec(ncpus);
    puts_(hole ? " processor(s), devices below the top of RAM: " : " processor(s): ");
    dec(faults);
    puts_(" faults, ");
    dec(notes);
    puts_(" entries read back with A set, ");
    dec(bad);
    puts_(" wrong\n");
    outl(0xF4, bad ? 1 : 0);
    for (;;) __asm__("hlt");
}
