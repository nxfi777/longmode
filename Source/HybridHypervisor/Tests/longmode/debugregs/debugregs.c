// What debuggers need of the processor: the trap flag and the debug registers. Runs on engine-run --kernel, on QEMU with the engine, and on
// plain QEMU (REF=1), the reference.
//
// First the cases written by hand, each with the traps a real processor gives (Intel's manual, volume 3, chapters 6 and 18). Then random
// programs, 64 and 32-bit. Each runs freely, then an instruction at a time, which must end the same way. The states seen on the way say
// exactly where up to four random breakpoints on code, writes and accesses have to stop it, with which registers, and how often: the third
// run is compared with that. With TICK=n timer interrupts come in between every n microseconds.
#define kmain project_main
#define trap_dispatch project_trap
#include "kernel.c"
#undef kmain
#undef trap_dispatch
#ifndef MANY
#define MANY 0 // several processors at once: see many.h
#endif
#if MANY
#include "many.h"
#define trap_dispatch trap_in_c
#endif
#ifndef REF
#define REF 0 // plain QEMU: what it does differently from a real processor is let through
#endif
#ifndef HYBRID
#define HYBRID 0 // on QEMU, with the engine or without
#endif
#ifndef SEED
#define SEED 1
#endif
#ifndef PROGRAMS
#define PROGRAMS 1000
#endif
#ifndef TICK
#define TICK 0
#endif
#ifndef FAST
#define FAST 0 // flags that nobody reads may be stale at a data breakpoint
#endif
#ifndef ONLY
#define ONLY 0 // 1: only the hand-written cases, 2: only the programs, 3: only the speeds, 4: only the stops while code is written (MANY=1)
#endif
#define TF 0x100ULL
#define RF 0x10000ULL
#define BS 0x4000u
#ifndef HIGH
#define HIGH 0 // 1: at addresses where the engine shares code between address spaces, as it does with Windows' libraries
#endif
#if HIGH
#define CODE_AT 0x60000000
#else
#define CODE_AT 0x20000000
#endif
#define TEXT_(x) #x
#define TEXT(x) TEXT_(x)
#define CODE (CODE_AT + 0ULL)     // two pages, read only
#define CODE2 (CODE + 0x02000000) // the same two, writable
#if MANY == 2
static u64 my_data;
#define DATA my_data
#else
#define DATA (CODE + 0x01000000) // two pages, rbx points at their middle
#endif
#define STACK (DATA + 0x10000)   // the end of two more
#define LATE (CODE + 0x03000000) // a page that comes and goes
#define MASK 0xCC5ULL            // the flags that always have a defined value here: all but AF
typedef int32_t i32;
typedef int64_t i64;
#if MANY // one line at a time
static bool line_open;
#define kprintf(f, ...)                                                                                                                    \
    do {                                                                                                                                   \
        if (!line_open) {                                                                                                                  \
            only_me(true);                                                                                                                 \
            kprintf("%d| ", (u64)cpu);                                                                                                     \
        }                                                                                                                                  \
        kprintf(f, ##__VA_ARGS__);                                                                                                         \
        line_open = (f)[sizeof(f) - 2] != '\n';                                                                                            \
        if (!line_open) only_me(false);                                                                                                    \
    } while (0)
#else
static void together(void) {}
#endif
void __bzero(void *p, unsigned long n) { memset(p, 0, n); }
static u64 rs = SEED;
static u32 rnd(u32 n) {
    rs ^= rs << 13;
    rs ^= rs >> 7;
    rs ^= rs << 17;
    return (u32)((rs * 0x2545F4914F6CDD1DULL >> 32) % n);
}
typedef struct {
    u64 r[16], rip, flags, cs, ss;
} Start; // registers in x86's order
typedef struct {
    u64 rip, flags, r[16], sum;
    u32 dr6, vec, ring, pad;
} Event; // sum: of all data
static Event *ev, *steps, *want, last;
static u32 evs, n_steps, wants;
enum { MOST = 12000 };
static u64 root, code_pa[2], data_pa[2], stack_pa[2], late_pa, d[4], d7, passed, passed_at;
static int hide, over, passing, hand, no_rf, quick;
enum { STEP, BREAK } static how;
static u32 bad, odd;
static u64 rdr(int n) {
    u64 v = 0;
    switch (n) {
#define X(i)                                                                                                                               \
    case i: __asm__ volatile("mov %%dr" #i ", %0" : "=r"(v)); break;
        X(0) X(1) X(2) X(3) X(6) X(7)
#undef X
    }
    return v;
}
static void wdr(int n, u64 v) {
    switch (n) {
#define X(i)                                                                                                                               \
    case i: __asm__ volatile("mov %0, %%dr" #i : : "r"(v)); break;
        X(0) X(1) X(2) X(3) X(6) X(7)
#undef X
    }
}
static void arm(void) {
    for (int i = 0; i < 4; i++) wdr(i, d[i]);
    wdr(7, d7);
}
extern void go(const Start *s);
extern char isr1[];
__asm__(
    ".globl _go\n_go:\n pushq %rbx\n pushq %rbp\n pushq %r12\n pushq %r13\n pushq %r14\n pushq %r15\n movq %rsp, %gs:16\n pushq 152(%rdi)\n pushq 32(%rdi)\n pushq 136(%rdi)\n pushq 144(%rdi)\n pushq 128(%rdi)\n"
#if MANY == 2
    " movq %gs:32, %rax\n movq %rax, %cr3\n"
#endif
    " movq (%rdi), %rax\n movq 8(%rdi), %rcx\n movq 16(%rdi), %rdx\n movq 24(%rdi), %rbx\n movq 40(%rdi), %rbp\n movq 48(%rdi), %rsi\n movq 64(%rdi), %r8\n movq 72(%rdi), %r9\n movq 80(%rdi), %r10\n"
    " movq 88(%rdi), %r11\n movq 96(%rdi), %r12\n movq 104(%rdi), %r13\n movq 112(%rdi), %r14\n movq 120(%rdi), %r15\n movq 56(%rdi), %rdi\n swapgs\n iretq\n"
    ".globl _isr1\n_isr1:\n pushq $0\n pushq $1\n pushq %rax\n pushq %rbx\n pushq %rcx\n pushq %rdx\n pushq %rbp\n pushq %rsi\n pushq %rdi\n pushq %r8\n pushq %r9\n pushq %r10\n pushq %r11\n pushq %r12\n pushq %r13\n"
    " pushq %r14\n pushq %r15\n testb $3, 144(%rsp)\n jz 1f\n swapgs\n1: movq %rsp, %rdi\n cld\n call _trap_dispatch\n testb $3, 144(%rsp)\n jz 2f\n swapgs\n2: popq %r15\n popq %r14\n popq %r13\n popq %r12\n popq %r11\n"
    " popq %r10\n popq %r9\n popq %r8\n popq %rdi\n popq %rsi\n popq %rbp\n popq %rdx\n popq %rcx\n popq %rbx\n popq %rax\n addq $16, %rsp\n iretq\n");
static void take(Event *e, const Frame *f, u32 dr6) {
    u64 r[16] = {
        f->rax, f->rcx, f->rdx, f->rbx, f->rsp, f->rbp, f->rsi, f->rdi, f->r8, f->r9, f->r10, f->r11, f->r12, f->r13, f->r14, f->r15};
    bool narrow = f->cs == 0x43;
    for (int i = 0; i < 16; i++) e->r[i] = narrow ? i < 8 ? (u32)r[i] : 0 : r[i];
    e->rip = f->rip;
    e->flags = f->rflags;
    e->dr6 = dr6;
    e->vec = (u32)f->vector;
    e->ring = f->cs & 3;
    if (quick) return;
    u64 sum = 0;
    for (int k = 0; k < 2; k++) {
        const u64 *p = phys(data_pa[k]);
        for (int i = 0; i < 512; i++) sum = (sum ^ p[i]) * 0x9E3779B97F4A7C15ULL;
    }
    e->sum = sum ^ sum >> 32;
}
static void note(const Frame *f, u32 dr6) {
    if (evs == MOST) {
        kprintf("FAIL: it traps without an end, last at %x\n", f->rip);
        kexit(3);
    }
    take(&ev[evs++], f, dr6);
}
static u32 code_bits(u64 rip) {
    u32 b = 0;
    for (int i = 0; i < 4; i++)
        if ((d7 >> 2 * i & 3) && !(d7 >> (16 + 4 * i) & 3) && d[i] == rip) b |= 1u << i;
    return b;
}
static void on_db(Frame *f) {
    u32 six = (u32)rdr(6) & 0xE00F;
    wdr(6, 0);
    if (how == STEP) {
        note(f, six);
        if (!(six & BS) && (six & 15) && !no_rf) f->rflags |= RF;
        if (no_rf) no_rf--;
        return;
    }              // the trap flag stays as it is in the frame
    if (passing) { // this was the one instruction with its breakpoint taken off
        passing = 0;
        d7 |= passed;
        if (!hide) wdr(7, d7);
        f->rflags &= ~TF;
        if ((passed_at - CODE < 8192 ? ((u8 *)phys(code_pa[passed_at - CODE >> 12]))[passed_at & 4095] : *(u8 *)passed_at) == 0x9C) {
            u64 o = STACK - 1 - (f->rsp + 1);
            ((u8 *)phys(stack_pa[o >> 12]))[4095 - (o & 4095)] &= ~1;
        } // a pushf: a debugger takes the trap flag out of what it has pushed
        if (!(six & BS)) {
            odd++;
            kprintf("a step without BS: %x at %x\n", (u64)six, f->rip);
        }
        if (!(six & 15)) return;
        six &= ~BS;
    }
    note(f, six);
    u32 code = six & code_bits(f->rip);
    if (!code || (six & BS)) return;
    if (no_rf) {
        no_rf--;
        return;
    }
    if (!over) {
        f->rflags |= RF;
        return;
    }
    passing = 1;
    passed_at = f->rip;
    passed = 0;
    for (int i = 0; i < 4; i++)
        if (code >> i & 1) passed |= d7 & 3ULL << 2 * i;
    d7 &= ~passed;
    if (!hide) wdr(7, d7);
    f->rflags |= TF;
}
static u32 pf_seen, pf_rf, tick_n;
static struct {
    u64 rip, flags, evs;
} tick_at[64]; // where interrupts came in this run
void trap_dispatch(Frame *f) {
    bool user = f->cs & 3;
    if (hide && user) wdr(7, 0);
    if (f->vector == 32) {
        ticks++;
        if (tick_n < 64 && user) {
            tick_at[tick_n].rip = f->rip;
            tick_at[tick_n].flags = f->rflags;
            tick_at[tick_n++].evs = evs;
        }
#if MANY
        apic_wr(0xB0, 0);
#endif
    } else if (f->vector == 1)
        on_db(f);
    else if (f->vector == 128 && !(hand && (u32)f->rax == 0x55)) {
        take(&last, f, 0);
        wdr(7, 0);
        return_from_user();
    } else if (f->vector == 128)
        f->rax = 0;
    else if (hand && f->vector == 14) {
        u64 a = read_cr2();
        pf_seen++;
        pf_rf = f->rflags >> 16 & 1;
        map4k(root, a & ~0xFFFULL, late_pa, P | W | U);
        note(f, 0);
    } else if (hand && f->vector == 6) {
        note(f, 0);
        f->rip += 2;
        f->rflags &= ~RF;
    } else if (hand && f->vector == 0) {
        note(f, 0);
        f->rip += 2;
        f->rflags &= ~RF;
    } else if (hand && f->vector == 3)
        note(f, 0);
    else {
        kprintf("FAIL: vector %d error %x at %x, cr2 %x, seen %d\n", f->vector, f->err, f->rip, read_cr2(), (u64)evs);
        kexit(4);
    }
    if (hide && user) arm();
}
static void *grab(u64 n) {
    void *p = phys(next_frame);
    next_frame += (n + 4095) & ~4095ULL;
    if (next_frame > ram_size) kexit(90);
    memset(p, 0, n);
    return p;
}
static int same_mem(const void *a, const void *b, u32 n) {
    const u64 *x = a, *y = b;
    for (u32 i = 0; i < n / 8; i++)
        if (x[i] != y[i]) return 0;
    return 1;
}

// ---- By hand ----
extern char hand_code[], hand_end[];
#define L(x) (CODE + (u64)((x) - hand_code))
#define T(...) #__VA_ARGS__ "\n"
extern char h1[], h1b[], h1c[], h1d[], h1e[], h1f[], h2[], h2a[], h2b[], h2c[], h3[], h3a[], h3c[], h3d[], h4[], h4a[], h5[], h5a[], h5c[],
    h5d[], h6[], h6i[], h6a[], h6b[], h6c[], h7[], h7a[], h7b[], h7c[], h8[], h8a[], h8b[], h9[], h9a[], h10[], h10a[], h11[], h11a[],
    h12[], h12a[], h12b[], h13[], h13a[], h13b[], h14[], h14a[], h14b[], h14c[], hall[], hall_end[], hall32[], hall32_end[], hfar[],
    hfar1[], hfar2[], hfar3[], hfar4[], hfar5[], hfar6[], h16[], h16a[], h16b[], h17[], h17a[], h17b[], h18[], h18a[], hs[], hs1[], hs2[],
    hs3[], hs4[], hf[], hf1[], hf2[], hf3[], hf4[], hf5[], hq[], hq1[], h19[], h19a[], h19b[], h20[], h20a[], h20b[], h20c[], h20d[],
    h20e[], h20f[], h21[];
__asm__(
    ".p2align 12, 0xCC\n.globl _hand_code, _hand_end\n_hand_code:\n"
    "_h1: pushfq\n orl $0x100, (%rsp)\n popfq\n nop\n_h1b: nop\n_h1c: pushfq\n_h1d: andl $~0x100, (%rsp)\n_h1e: popfq\n_h1f: nop\n nop\n int $0x80\n"
    "_h2: xorl %eax, %eax\n_h2a: syscall\n_h2b: nop\n_h2c: int $0x80\n"
    "_h3: movl $0x55, %eax\n_h3a: int $0x80\n nop\n_h3c: nop\n_h3d: int $0x80\n"
    "_h4: movq (%rsi), %rax\n_h4a: int $0x80\n"
    "_h5: movl %ss, %eax\n_h5a: movl %eax, %ss\n nop\n_h5c: nop\n_h5d: int $0x80\n"
    "_h6: movq %rsp, %rax\n movl %ss, %ecx\n pushq %rcx\n pushq %rax\n pushfq\n orl $0x100, (%rsp)\n movl %cs, %ecx\n pushq %rcx\n leaq _h6a(%rip), %rcx\n pushq %rcx\n_h6i: iretq\n_h6a: nop\n_h6b: nop\n_h6c: int $0x80\n"
    "_h7: nop\n_h7a: addl $5, %eax\n_h7b: xorl %ecx, %ecx\n_h7c: int $0x80\n"
    "_h8: movl $3, %ecx\n_h8a: decl %ecx\n jnz _h8a\n_h8b: int $0x80\n"
    "_h9: nop\n_h9a: int3\n nop\n xorl %eax, %eax\n int $0x80\n"
    "_h10: nop\n_h10a: ud2\n nop\n int $0x80\n"
    "_h11: xorl %edx, %edx\n_h11a: divl %ecx\n nop\n int $0x80\n"
    "_h12: xorl %eax, %eax\n syscall\n_h12a: nop\n_h12b: int $0x80\n"
    "_h13: movb $0xC1, 1(%rdi)\n_h13a: addl $1, %eax\n_h13b: int $0x80\n" // makes the addl one of ecx
    "_h14: movl $3, %ecx\n movq %rbx, %rsi\n leaq 64(%rbx), %rdi\n_h14a: rep movsb\n_h14b: nop\n_h14c: int $0x80\n"
    "_h16: jmpq *%rsi\n_h16a: nop\n_h16b: int $0x80\n"
    "_h17: movl $4, %ecx\n movq %rbx, %rsi\n movq %rbx, %rdi\n incl %edi\n_h17a: repe cmpsb\n_h17b: int $0x80\n"
    "_h19: stc\n std\n_h19a: lock incl 14(%rsi)\n_h19b: pushfq\n popq %rax\n cld\n int $0x80\n"
    "_h20: movq %rax, (%rdi)\n_h20a: movl $0x6000, %eax\n xchgq %rax, (%rdi)\n_h20b: movl $0x6000, %eax\n lock cmpxchgq %rcx, (%rdi)\n_h20c: lock btsq $5, (%rdi)\n_h20d: addq $0x1000, (%rdi)\n_h20e: movq (%rdi), %rdx\n_h20f: int $0x80\n"
    "_h21: movl $1, (%rsi)\n1: pause\n cmpl $0, 4(%rsi)\n je 1b\n jmpq *%r8\n"
    "_h18: jmp _h18\n_h18a: int $0x80\n"
    "_hs: call _hs3\n_hs1: call _hs3\n_hs2: int $0x80\n_hs3: nop\n_hs4: ret\n"
    "_hf: fxsave64 (%rdi)\n_hf1: fxrstor64 (%rdi)\n_hf2: movdqu (%rdi), %xmm0\n_hf3: pcmpistri $0, 32(%rdi), %xmm0\n_hf4: lddqu 64(%rdi), %xmm1\n_hf5: movl $1, %eax\n int $0x80\n"
    "_hq: int3\n_hq1: movl $7, %eax\n int $0x80\n");
// Every kind of instruction once: one trap each, at the next one's address. The macro keeps a list of those.
__asm__(
    ".macro I x:vararg\n \\x\n 98:\n .pushsection __DATA,__steps\n .quad 98b - _hand_code\n .popsection\n .endm\n"
#if HYBRID || REF
    ".macro Q x:vararg\n I \\x\n .endm\n" // those that the engine always leaves to QEMU
#else
    ".macro Q x:vararg\n .endm\n"
#endif
    ".macro J to:req, x:vararg\n \\x\n .pushsection __DATA,__steps\n .quad \\to - _hand_code\n .popsection\n .endm\n" // one that jumps
    ".pushsection __DATA,__steps\n.globl _step_at\n_step_at:\n.popsection\n"
    "_hall:\n I movl $1, %eax\n I cpuid\n I rdtsc\n I leaq _hand_data(%rip), %rbx\n I movq %rdi, %rbx\n I stmxcsr 512(%rbx)\n I ldmxcsr 512(%rbx)\n I fxsave64 1024(%rbx)\n I fxrstor64 1024(%rbx)\n I pcmpistri $12, 1024(%rbx), %xmm0\n I pcmpistrm $0, %xmm1, %xmm0\n"
    " I pushfq\n I popfq\n I lahf\n I sahf\n I cld\n I std\n I cld\n I cmc\n I clc\n I stc\n I movl $100, %eax\n I movl $7, %ecx\n I xorl %edx, %edx\n I divl %ecx\n I mulq %rcx\n I imulq %rcx, %rax\n I movw $900, %ax\n I divb %cl\n I mulb %cl\n"
    " I shldq $3, %rax, %rdx\n I shrdl %cl, %eax, %edx\n I rclb $3, %al\n I rcrw %cl, %ax\n I bsfl %ecx, %eax\n I popcntq %rax, %rax\n I bswapq %rax\n I xlatb\n I leaq 32(%rbx), %rsi\n I leaq 64(%rbx), %rdi\n I movsb\n I movsq\n I stosl\n I lodsw\n I scasb\n I cmpsl\n"
    " I lock cmpxchg16b 128(%rbx)\n I lock xaddq %rax, 128(%rbx)\n I btsl %ecx, 128(%rbx)\n I btq $5, %rax\n I fninit\n I fldpi\n Q fsin\n I fstpt 160(%rbx)\n I fnstcw 160(%rbx)\n I fldcw 160(%rbx)\n I fnstsw %ax\n I fld1\n I fistpl 160(%rbx)\n I movd %eax, %mm0\n I paddb %mm0, %mm0\n I emms\n"
    " I pushq $5\n I pushw $5\n I addq $2, %rsp\n I popq %rax\n I enter $16, $0\n I enter $16, $1\n I leave\n I leave\n J 1f, call 1f\n nop\n 1: I popq %rax\n I leaq 2f(%rip), %rax\n J 2f, jmpq *%rax\n nop\n 2: I nop\n I leaq 3f(%rip), %rax\n I pushq %rax\n J 3f, ret\n nop\n 3: I nop\n"
    " I xorl %ecx, %ecx\n J 4f, jrcxz 4f\n nop\n 4: I nop\n I movl $2, %ecx\n 5: J 5b, loop 5b\n .pushsection __DATA,__steps\n .quad 6f - _hand_code\n .popsection\n 6: I pause\n I mfence\n I sfence\n I prefetcht0 (%rbx)\n I clflush (%rbx)\n I crc32q %rax, %rcx\n I movl %gs, %eax\n I movl %ds, %eax\n I movl %eax, %ds\n"
    " I rdpid %rax\n I sidt 512(%rbx)\n I str %eax\n I movbew 512(%rbx), %ax\n I cmpxchgb %cl, 512(%rbx)\n I xchgl %eax, 512(%rbx)\n I andnl %eax, %ecx, %edx\n I sarxl %eax, %ecx, %edx\n I rorxl $5, %ecx, %edx\n I endbr64\n I cwtl\n I cltq\n I cqto\n I maskmovdqu %xmm1, %xmm0\n I movntiq %rax, 512(%rbx)\n"
    "_hall_end: int $0x80\n _hand_data: .quad 0\n .pushsection __DATA,__steps\n .quad 0\n .popsection\n"
    ".pushsection __DATA,__steps\n.globl _step32_at\n_step32_at:\n.popsection\n.code32\n"
    "_hall32:\n I movl $1, %eax\n I cpuid\n I movl %edi, %ebx\n I pushal\n I popal\n I pushfl\n I popfl\n Q aaa\n Q daa\n Q aam\n Q aad\n I lahf\n I sahf\n I pushl %ss\n popl %ss\n I nop\n I movl %ss, %eax\n movl %eax, %ss\n I nop\n I pushl %ds\n I popl %ds\n I pushl %es\n I popl %es\n I pushw $5\n I popw %ax\n"
    " I fninit\n I fldpi\n I fld1\n I faddp\n I fstpl 160(%ebx)\n I fildl 160(%ebx)\n I fistpll 160(%ebx)\n I movl $2, %ecx\n 5: J 5b, loop 5b\n .pushsection __DATA,__steps\n .quad 6f - _hand_code\n .popsection\n 6: I xorl %ecx, %ecx\n J 7f, jecxz 7f\n nop\n 7: I leal 32(%ebx), %esi\n I leal 64(%ebx), %edi\n I movsb\n I movsl\n"
    " Q salc\n Q bound %eax, 512(%ebx)\n I movl $100, %eax\n I movl $7, %ecx\n I xorl %edx, %edx\n I divl %ecx\n I lock cmpxchg8b 128(%ebx)\n I enter $16, $0\n I leave\n I xchgl %eax, 128(%ebx)\n I movb %ah, 128(%ebx)\n I incl %eax\n I decw %ax\n I pushl 128(%ebx)\n I popl 128(%ebx)\n"
    "_hall32_end: int $0x80\n .pushsection __DATA,__steps\n .quad 0\n .popsection\n"
    "_hfar: nop\n_hfar1: ljmp $0x2B, $" TEXT(CODE_AT) " + (_hfar2 - _hand_code)\n .code64\n_hfar2: nop\n_hfar3: pushq $0x43\n_hfar4: pushq $" TEXT(
        CODE_AT) " + (_hfar6 - _hand_code)\n_hfar5: lretq\n .code32\n_hfar6: nop\n int $0x80\n.code64\n"
                 ".p2align 12, 0xCC\n_hand_end:\n");
extern u64 step_at[], step32_at[];
static Start hs0(char *at, u64 flags, bool narrow) {
    Start s = {.rip = L(at), .flags = 2 | flags | (TICK ? 0x200 : 0), .cs = narrow ? 0x43 : 0x2B, .ss = 0x23};
    s.r[3] = s.r[7] = DATA + 4096;
    s.r[4] = STACK - 256;
    return s;
}
static u32 fails_before;
static void hrun(const char *what, Start s) {
    fails_before = fails;
    evs = 0;
    pf_seen = 0;
    passing = 0;
    last = (Event){0};
    hand = 1;
    arm();
    go(&s);
    wdr(7, 0);
    wdr(6, 0);
    hand = 0;
    (void)what;
}
static void hend(const char *what) {
    if (fails == fails_before) {
        kprintf("PASS %s\n", what);
        return;
    }
    kprintf("  that was: %s; %d traps:", what, (u64)evs);
    for (u32 i = 0; i < evs && i < 12; i++)
        kprintf(" [%d at +%x dr6 %x flags %x]", (u64)ev[i].vec, ev[i].rip - CODE, (u64)ev[i].dr6, ev[i].flags);
    kprintf("\n");
}
#define SEEN(n) CHECK(evs == (n), "%d traps, not %d", (u64)evs, (u64)(n))
#define TRAP(i, v, at, bits)                                                                                                               \
    CHECK(evs > (i) && ev[i].vec == (v) && ev[i].rip == (at) && ev[i].dr6 == (bits), "trap %d: vector %d at +%x, dr6 %x; expected at +%x", \
        (u64)(i), (u64)ev[i].vec, ev[i].rip - CODE, (u64)ev[i].dr6, (u64)(at) - CODE)
static void set(int i, u64 at, u32 type, u32 len) { // type 0 code, 1 writes, 3 accesses
    d[i] = at;
    d7 |= 1ULL << (2 * i + rnd(2)) | (u64)(type | (len == 1 ? 0 : len == 2 ? 1 : len == 4 ? 3 : 2) << 2) << (16 + 4 * i);
}
static void none(void) {
    d7 = 0;
    for (int i = 0; i < 4; i++) d[i] = 0;
}
// The same address in several address spaces, with one frame or with others: which blocks the engine has for it from before, and for whom,
// must not matter.
static u64 late2_pa;
static void space(u64 r, u64 late) {
    for (u32 i = 0; i < 2; i++) {
        map4k(r, CODE + 4096 * i, code_pa[i], P | U);
        map4k(r, CODE2 + 4096 * i, code_pa[i], P | W | U);
        map4k(r, DATA + 4096 * i, data_pa[i], P | W | U);
        map4k(r, STACK - 4096 * (i + 1), stack_pa[i], P | W | U);
    }
    *pte_slot(r, LATE, true) = late ? late | P | U : 0;
}
static void go_in(u64 r, const Start *s, bool set_now) { // the breakpoints are set in one space and the program runs in another; or the
                                                         // caller has set them. (They go when the program ends.)
    fails_before = fails;
    evs = 0;
    pf_seen = 0;
    passing = 0;
    last = (Event){0};
    hand = 1;
    if (set_now) arm();
#if MANY == 2
    u64 was = area[4];
    area[4] = r;
    go(s);
    area[4] = was;
#else
    u64 mine = root;
    root = r;
    write_cr3(r);
    go(s);
    root = mine;
    write_cr3(mine);
#endif
    hand = 0;
}
static void spaces(void) {
    static const u8 body[] = {0x90, 0x83, 0xC0, 0x05, 0x90, 0xFF, 0xE7}; // nop, add $5,%eax, nop, jmp *%rdi
    static u64 sp[3];
    if (!sp[0]) {
        for (int i = 0; i < 3; i++) sp[i] = new_space();
        late2_pa = frame_alloc();
    }
    u8 *x = (u8 *)phys(late_pa), *y = (u8 *)phys(late2_pa);
    memcpy(x + 0x700, body, sizeof body);
    memcpy(y + 0x700, body, sizeof body);
    y[0x703] = 7;
    Start a = hs0(h16, 0, 0);
    a.r[6] = LATE + 0x700;
    a.r[7] = L(h16a);
#define ADDED(n) CHECK((u32)last.r[0] == (n), "eax %d, not %d", last.r[0], (u64)(n))
    *pte_slot(root, LATE, true) = 0;
    invlpg(LATE);
    space(sp[0], late_pa);
    space(sp[1], late_pa);
    space(sp[2], 0);
    none();
    for (int i = 0; i < 6; i++) {
        go_in(sp[i & 1], &a, true);
        SEEN(0);
        ADDED(5);
    } // both run it: from the second on its blocks are common to them
    set(0, LATE + 0x701, 0, 1);
    go_in(sp[2], &a, true);
    SEEN(2);
    TRAP(0, 14, LATE + 0x700, 0);
    TRAP(1, 1, LATE + 0x701, 1);
    ADDED(5);
    hend("on a page that comes later, after it has run in two other address spaces");
    for (int i = 0; i < 2; i++) {
        go_in(sp[i], &a, true);
        SEEN(1);
        TRAP(0, 1, LATE + 0x701, 1);
        ADDED(5);
    }
    hend("and there too, though it was set elsewhere");
    wdr(7, 0);
    none();
    for (int i = 0; i < 3; i++) {
        go_in(sp[i], &a, true);
        SEEN(0);
        ADDED(5);
    }
    set(0, LATE + 0x701, 0, 1);
    for (int i = 0; i < 3; i++) {
        go_in(sp[i], &a, true);
        SEEN(1);
        ADDED(5);
    }
    hend("taken off everywhere, and set again");
    wdr(7, 0);
    none();
    space(sp[0], late2_pa);
    space(sp[1], late2_pa);
    *pte_slot(root, LATE, true) = late_pa | P | U;
    invlpg(LATE);
    for (int i = 0; i < 6; i++) {
        go_in(sp[i & 1], &a, true);
        SEEN(0);
        ADDED(7);
    }
    set(0, LATE + 0x701, 0, 1);
    for (int i = 0; i < 2; i++) {
        go_in(sp[i], &a, true);
        SEEN(1);
        TRAP(0, 1, LATE + 0x701, 1);
        ADDED(7);
    }
    hend("set where one frame is, run where another is");
    wdr(7, 0);
    none();
    go_in(sp[2], &a, true);
    SEEN(0);
    ADDED(5); // (the first frame is there since the fault)
    set(0, LATE + 0x701, 0, 1);
    u64 mine = root;
    root = sp[2];
    write_cr3(root);
    arm();
    *pte_slot(root, LATE, true) = late2_pa | P | U;
    invlpg(LATE);
    go_in(sp[2], &a, false);
    SEEN(1);
    TRAP(0, 1, LATE + 0x701, 1);
    ADDED(7);
    hend("the frame exchanged while it was set");
    arm();
    *pte_slot(root, LATE, true) = late_pa | P | U;
    invlpg(LATE);
    go_in(sp[2], &a, false);
    SEEN(1);
    TRAP(0, 1, LATE + 0x701, 1);
    ADDED(5);
    hend("and exchanged back");
    root = mine;
    write_cr3(root);
    wdr(7, 0);
    wdr(6, 0);
    none();
    *pte_slot(root, LATE, true) = 0;
    invlpg(LATE);
}

#if MANY == 2
// The same when another processor brings the page, and the one with the breakpoint stays in ring 3 all the time: nothing tells it that the
// address has a frame now.
static void from_another(void) {
    static const u8 body[] = {0x90, 0x83, 0xC0, 0x05, 0x90, 0xFF, 0xE7};
    Meet *m = meet();
    static u64 sp[2];
    if (!cpu) {
        for (int i = 0; i < 2; i++) {
            memcpy(phys(code_pa[i]), hand_code + 4096 * i, 4096);
            sp[i] = new_space();
            space(sp[i], late_pa);
        }
        memcpy((u8 *)phys(late_pa) + 0x700, body, sizeof body);
        m->late = late_pa;
        m->flag = (u64)phys(data_pa[0]);
    }
    for (u32 round = 0; round < 40; round++) {
        volatile u32 *flag = (volatile u32 *)m->flag;
        if (!cpu) {
            flag = (volatile u32 *)phys(data_pa[0]);
            flag[0] = flag[1] = 0;
            *pte_slot(m->space, LATE, true) = 0;
        }
        together();
        write_cr3(read_cr3()); // (the common space's page tables are read anew at the way to ring 3 in any case)
        if (!cpu) {
            Start a = hs0(h16, 0, 0);
            a.r[6] = LATE + 0x700;
            a.r[7] = L(h16a);
            none();
            for (int i = 0; i < 4; i++) {
                go_in(sp[i & 1], &a, true);
                SEEN(0);
                ADDED(5);
            }
            set(0, LATE + 0x701, 0, 1);
            a = hs0(h21, 0, 0);
            a.r[6] = DATA;
            a.r[7] = L(h16a);
            a.r[8] = LATE + 0x700;
            together();
            go_in(m->space, &a, true);
            SEEN(1);
            TRAP(0, 1, LATE + 0x701, 1);
            ADDED(5);
            if (round == 39 || fails != fails_before) hend("on a page that another processor brings");
            wdr(7, 0);
            none();
        } else {
            together();
            if (cpu == 1) {
                while (!((volatile u32 *)m->flag)[0]) __asm__ volatile("pause");
                *pte_slot(m->space, LATE, true) = m->late | P | U;
                ((volatile u32 *)m->flag)[1] = 1;
            }
        }
        together();
    }
    if (!cpu) *pte_slot(m->space, LATE, true) = 0;
    together();
    write_cr3(read_cr3());
    together();
}
#endif

// Repeated moves whose count is known when they are translated: the engine does them in larger pieces, and the registers move only at their
// end. With a watched place anywhere in them each round has to look like one of its own.
static u8 *byte_at(u64 va) { return (u8 *)phys(data_pa[(va - DATA) >> 12]) + (va & 4095); }
static void copies(void) {
    static const i32 apart[] = {
        -65, -33, -32, -17, -16, -15, -9, -8, -7, -4, -3, -2, -1, 0, 1, 2, 3, 4, 7, 8, 9, 15, 16, 17, 32, 33, 64, 80};
    static u8 model[512];
    const u64 base = DATA + 4096 - 256;
    u8 *c = (u8 *)phys(late_pa) + 0x800;
    u32 wrong = 0, runs = 0, stops = 0;
    fails_before = fails;
    quick = 1;
    *pte_slot(root, LATE, true) = late_pa | P | U;
    invlpg(LATE);
    for (u32 z = 1; z <= 8; z = z == 1 ? 4 : z * 2)
        for (u32 n = 1; n * z <= 80; n += 1 + n / 8)
            for (u32 k = 0; k < 3 * sizeof apart / 4; k++) {
                i32 way = rnd(5) ? 1 : -1, src = 208 + (i32)rnd(40), dst = src + apart[k / 3], len = 1 << rnd(4),
                    at = ((rnd(2) ? src : dst) + way * (i32)rnd(n * z)) & -len;
                u32 type = rnd(2) ? 1 : 3, o = 0, e = 0;
                c[o++] = 0xB9;
                c[o++] = (u8)n;
                c[o++] = 0;
                c[o++] = 0;
                c[o++] = 0;
                u32 rep = o;
                c[o++] = 0xF3;
                if (z == 8) c[o++] = 0x48;
                c[o++] = z == 1 ? 0xA4 : 0xA5;
                u32 end = o;
                c[o++] = 0xCD;
                c[o++] = 0x80;
                for (u32 i = 0; i < 512; i++) *byte_at(base + i) = model[i] = (u8)rnd(256);
                none();
                set(0, base + at, type, len);
                Start a = hs0(h16, way < 0 ? 0x400 : 0, 0);
                a.rip = LATE + 0x800;
                a.r[6] = base + src;
                a.r[7] = base + dst;
                hrun("copy", a);
                fails_before = fails;
                bool ok = true;
                for (u32 i = 0; i < n; i++) {
                    i32 step = way * (i32)z, f = src + step * (i32)i, t = dst + step * (i32)i;
                    u8 v[8];
                    memcpy(v, model + f, z);
                    memcpy(model + t, v, z);
                    if (!((t < at + len && t + (i32)z > at) || (type == 3 && f < at + len && f + (i32)z > at))) continue;
                    const Event *x = &ev[e];
                    ok &= e < evs && x->vec == 1 && x->dr6 == 1 && x->r[1] == n - i - 1 && x->r[6] == base + f + step &&
                          x->r[7] == base + t + step && x->rip == LATE + 0x800 + (i == n - 1 ? end : rep);
                    e++;
                }
                ok &=
                    e == evs && !last.r[1] && last.r[6] == base + src + way * (i32)(n * z) && last.r[7] == base + dst + way * (i32)(n * z);
                for (u32 i = 0; i < 512; i++) ok &= *byte_at(base + i) == model[i];
                runs++;
                stops += e;
                if (!ok && !wrong++)
                    kprintf("%d times %d bytes %s from +%d to +%d, watched: %d at +%d (%s): %d stops, not %d\n", (u64)n, (u64)z,
                        way < 0 ? "down" : "up", (u64)src, (u64)dst, (u64)len, (u64)at, type == 1 ? "writes" : "all", (u64)evs, (u64)e);
            }
    quick = 0;
    none();
    *pte_slot(root, LATE, true) = 0;
    invlpg(LATE);
    CHECK(!wrong, "%d of %d copies wrong", (u64)wrong, (u64)runs);
    if (fails == fails_before) kprintf("PASS %d copies of a known length with a watched place, %d stops\n", (u64)runs, (u64)stops);
}

// An entry of a page table that ring 3 may write: the monitor does such stores itself, and the chip doesn't see them.
static void watched_table(void) {
    u64 slot = (u64)pte_slot(root, DATA + 0x100000, true) - (u64)phys(0);
    *phys(slot) = 0;
    *pte_slot(root, LATE, true) = (slot & ~0xFFFULL) | P | W | U;
    invlpg(LATE);
    quick = 1;
    for (u32 type = 1; type < 4; type += 2) {
        Start a = hs0(h20, 0, 0);
        a.r[0] = 0x2000;
        a.r[1] = 0x4000;
        a.r[7] = LATE + (slot & 0xFFF);
        none();
        set(2, a.r[7], type, 8);
        hrun("table", a);
        u32 n = type == 1 ? 5 : 6;
        SEEN(n);
        TRAP(0, 1, L(h20a), 4);
        TRAP(1, 1, L(h20b), 4);
        TRAP(2, 1, L(h20c), 4);
        TRAP(3, 1, L(h20d), 4);
        TRAP(4, 1, L(h20e), 4);
        if (n > 5) TRAP(5, 1, L(h20f), 4);
        CHECK(*phys(slot) == 0x5020 && last.r[2] == 0x5020, "the entry is %x, read as %x", *phys(slot), last.r[2]);
        *phys(slot) = 0;
        hend(type == 1 ? "writes to a watched entry of a page table" : "all accesses to one");
    }
    quick = 0;
    none();
    *pte_slot(root, LATE, true) = 0;
    invlpg(LATE);
}

static void by_hand(void) {
    u32 n = (u32)(hand_end - hand_code);
    if (n > 8192) {
        kprintf("FAIL: %d bytes of code\n", (u64)n);
        kexit(5);
    }
    for (u32 i = 0; i < 2; i++) memcpy(phys(code_pa[i]), hand_code + 4096 * i, 4096);
    for (hide = 0; hide < 2; hide++) {
        how = STEP;
        over = 0;
        none();
        hrun("popf", hs0(h1, 0, 0));
        SEEN(5);
        TRAP(0, 1, L(h1b), BS);
        TRAP(1, 1, L(h1c), BS);
        TRAP(2, 1, L(h1d), BS);
        TRAP(3, 1, L(h1e), BS);
        TRAP(4, 1, L(h1f), BS);
        CHECK((ev[0].flags & TF) && !(ev[4].flags & TF), "flags %x %x", ev[0].flags, ev[4].flags);
        hend("popf turns the trap flag on and off");
        hrun("syscall", hs0(h2, TF, 0));
        SEEN(3);
        TRAP(0, 1, L(h2a), BS);
        TRAP(1, 1, L(h2b), BS);
        TRAP(2, 1, L(h2c), BS);
        CHECK(ev[1].r[0] == 42, "rax %x", ev[1].r[0]);
        hend("a step over syscall ends right behind it");
        hrun("int", hs0(h3, TF, 0));
        SEEN(3);
        TRAP(0, 1, L(h3a), BS);
        TRAP(1, 1, L(h3c), BS);
        TRAP(2, 1, L(h3d), BS);
        hend("a step over int n");
        Start s = hs0(h4, TF, 0);
        s.r[6] = LATE + 8;
        *pte_slot(root, LATE, true) = 0;
        invlpg(LATE);
        hrun("fault", s);
        SEEN(2);
        TRAP(0, 14, L(h4), 0);
        TRAP(1, 1, L(h4a), BS);
        CHECK(ev[0].flags & TF, "flags %x", ev[0].flags);
        CHECK(pf_seen == 1, "%d faults", (u64)pf_seen);
        hend("a step over an access that faults first");
        hrun("mov ss", hs0(h5, TF, 0));
        SEEN(3);
        TRAP(0, 1, L(h5a), BS);
        TRAP(1, 1, L(h5c), BS);
        TRAP(2, 1, L(h5d), BS);
        hend("a load of ss holds the trap back by one instruction");
        hrun("iret", hs0(h6, 0, 0));
        SEEN(2);
        TRAP(0, 1, L(h6b), BS);
        TRAP(1, 1, L(h6c), BS);
        hend("iret in ring 3 turns the trap flag on");
        hrun("iret", hs0(h6, TF, 0));
        {
            u32 k = 0;
            while (k < evs && ev[k].rip != L(h6i)) k++;
            CHECK(k + 1 < evs && ev[k + 1].rip == L(h6a), "after iretq at +%x", ev[k + 1].rip - CODE);
            SEEN(13);
        }
        hend("a step over iret in ring 3");
        for (int wide = 0; wide < 2; wide++) {
            const u64 *at = wide ? step_at : step32_at;
            Start a = hs0(wide ? hall : hall32, TF, !wide);
            a.r[7] = DATA + 1024;
            for (int i = 0; i < 1024; i++) phys(data_pa[0])[i % 512] = 0x0101010101010101ULL * (u64)(i & 127);
            phys(data_pa[0])[192] = 0x7FFFFFFF00000000ULL;
            if (!wide) {
                phys(data_pa[0])[(1024 + 512) / 8] = 0x7FFFFFFF80000000ULL;
            }
            hrun("all", a);
            u32 k = 0, wrong = 0;
            for (; at[k]; k++)
                if (k < evs && ev[k].rip != CODE + at[k] && !wrong++)
                    kprintf("trap %d at +%x, not at +%x (vector %d)\n", (u64)k, ev[k].rip - CODE, at[k], (u64)ev[k].vec);
            CHECK(!wrong, "%d wrong", (u64)wrong);
            SEEN(k);
            hend(wide ? "one trap for each instruction, 64-bit" : "one trap for each instruction, 32-bit");
        }
        hrun("far", hs0(hfar, TF, 1));
        SEEN(7);
        TRAP(6, 1, L(hfar6) + 1, BS);
        TRAP(0, 1, L(hfar1), BS);
        TRAP(1, 1, L(hfar2), BS);
        TRAP(2, 1, L(hfar3), BS);
        TRAP(3, 1, L(hfar4), BS);
        TRAP(4, 1, L(hfar5), BS);
        TRAP(5, 1, L(hfar6), BS);
        hend("steps from 32-bit code to 64-bit code and back");
        hrun("rep", hs0(h14, TF, 0));
        SEEN(REF ? 8 : 7);
        TRAP(3, 1, L(h14a), BS);
        TRAP(4, 1, L(h14a), BS);
        if (!REF) TRAP(5, 1, L(h14b), BS);
        CHECK(ev[3].r[1] == 2 && ev[4].r[1] == 1 && ev[5].r[1] == 0, "rcx %d %d %d", ev[3].r[1], ev[4].r[1], ev[5].r[1]);
        hend("one trap for each round of a repeated instruction");
        {
            Start a = hs0(h17, TF, 0);
            u8 *p = (u8 *)phys(data_pa[1]);
            p[0] = p[1] = 1;
            p[2] = 2;
            hrun("repe", a);
        }
        SEEN(6);
        TRAP(4, 1, L(h17a), BS);
        TRAP(5, 1, L(h17b), BS);
        CHECK(ev[5].r[1] == 2 && !(ev[5].flags & 0x40), "rcx %d flags %x", ev[5].r[1], ev[5].flags);
        hend("repe cmpsb ends where they differ");
        hrun("int3", hs0(hq, TF, 0));
        SEEN(2);
        TRAP(0, 3, L(hq1), 0);
        CHECK(ev[0].flags & TF, "flags %x", ev[0].flags);
        hend("int3 with the trap flag on");
        hrun("div", hs0(h11, TF, 0));
        SEEN(3);
        TRAP(1, 0, L(h11a), 0);
        hend("a division by zero with the trap flag on");

        for (over = 0; over < 2; over++) {
            how = BREAK;
            none();
            set(0, L(h7a), 0, 1);
            hrun("code", hs0(h7, 0, 0));
            SEEN(1);
            TRAP(0, 1, L(h7a), 1);
            CHECK((u32)ev[0].r[0] == 0 && (u32)last.r[0] == 5, "eax %d, then %d", ev[0].r[0], last.r[0]);
            hend("a breakpoint on code stops before the instruction");
            if (!over) {
                no_rf = 2;
                hrun("again", hs0(h7, 0, 0));
                SEEN(3);
                TRAP(1, 1, L(h7a), 1);
                TRAP(2, 1, L(h7a), 1);
                CHECK((u32)last.r[0] == 5, "eax %d", last.r[0]);
                hend("and again until RF is set");
            }
            none();
            set(0, L(h7a), 0, 1);
            set(2, L(h7a), 0, 1);
            set(3, L(h7b), 0, 1);
            hrun("two", hs0(h7, 0, 0));
            SEEN(2);
            TRAP(0, 1, L(h7a), 5);
            TRAP(1, 1, L(h7b), 8);
            hend("two breakpoints on one address, a third behind it");
            none();
            set(1, L(h7a) + 1, 0, 1);
            hrun("inside", hs0(h7, 0, 0));
            SEEN(0);
            hend("an address inside an instruction never stops");
            none();
            d[0] = L(h7a);
            hrun("off", hs0(h7, 0, 0));
            SEEN(0);
            hend("not enabled, no stop");
            none();
            set(0, L(h8a), 0, 1);
            hrun("loop", hs0(h8, 0, 0));
            SEEN(3);
            CHECK(ev[2].r[1] == 1, "ecx %d", ev[2].r[1]);
            hend("each round of a loop");
            none();
            set(0, L(hs1), 0, 1);
            set(1, L(hs3), 0, 1);
            set(2, L(hs2), 0, 1);
            hrun("calls", hs0(hs, 0, 0));
            SEEN(4);
            TRAP(0, 1, L(hs3), 2);
            TRAP(1, 1, L(hs1), 1);
            TRAP(2, 1, L(hs3), 2);
            TRAP(3, 1, L(hs2), 4);
            hend("behind calls");
            none();
            set(0, L(h9a), 0, 1);
            hrun("int3", hs0(h9, 0, 0));
            SEEN(2);
            TRAP(0, 1, L(h9a), 1);
            TRAP(1, 3, L(h9a) + 1, 0);
            hend("on an int3");
            d7 &= ~passed;
            passing = 0;
            none();
            set(0, L(h10a), 0, 1);
            hrun("ud2", hs0(h10, 0, 0));
            TRAP(0, 1, L(h10a), 1);
            TRAP(1, 6, L(h10a), 0);
            if (!over) {
                SEEN(2);
                CHECK(ev[1].flags & RF, "RF isn't set in the frame of the fault: %x", ev[1].flags);
            }
            hend("on an instruction that faults");
            none();
            set(0, L(h12a), 0, 1);
            hrun("sysret", hs0(h12, 0, 0));
            SEEN(1);
            TRAP(0, 1, L(h12a), 1);
            CHECK(ev[0].r[0] == 42, "rax %x", ev[0].r[0]);
            hend("where a syscall returns to");
            none();
            set(0, L(h13a), 0, 1);
            {
                Start a = hs0(h13, 0, 0);
                a.r[7] = CODE2 + (u64)(h13a - hand_code);
                ((u8 *)phys(code_pa[0]))[h13a - hand_code + 1] = 0xC0;
                hrun("smc", a);
            }
            SEEN(1);
            TRAP(0, 1, L(h13a), 1);
            CHECK((u32)last.r[0] == 0 && (u32)last.r[1] == 1, "eax %d ecx %d", last.r[0], last.r[1]);
            hend("on an instruction the program has just changed");
            if (!(REF && over)) {
                none();
                set(0, L(h14a), 0, 1);
                hrun("rep", hs0(h14, 0, 0));
                SEEN(1);
                TRAP(0, 1, L(h14a), 1);
                CHECK(ev[0].r[1] == 3 && last.r[1] == 0, "rcx %d %d", ev[0].r[1], last.r[1]);
                hend("on a repeated instruction: once");
            } // QEMU doesn't set RF behind a round
            // Code on a page that isn't there yet, whose frame has run before at the same address
            u8 *late = (u8 *)phys(late_pa);
            static const u8 body[] = {0x90, 0x83, 0xC0, 0x05, 0x90, 0xFF, 0xE7};
            memcpy(late + 0x700, body, sizeof body); // nop, add $5,%eax, nop, jmp *%rdi
            none();
            {
                Start a = hs0(h16, 0, 0);
                a.r[6] = LATE + 0x700;
                a.r[7] = L(h16a);
                *pte_slot(root, LATE, true) = late_pa | P | U;
                invlpg(LATE);
                hrun("late", a);
                SEEN(0);
                CHECK((u32)last.r[0] == 5, "eax %d", last.r[0]);
                *pte_slot(root, LATE, true) = 0;
                invlpg(LATE);
                set(0, LATE + 0x701, 0, 1);
                hrun("late", a);
                SEEN(2);
                TRAP(0, 14, LATE + 0x700, 0);
                TRAP(1, 1, LATE + 0x701, 1);
                CHECK((u32)last.r[0] == 5, "eax %d", last.r[0]);
            }
            hend("on a page that comes later");
            // An instruction over a page's end, and the first behind it
            u8 *a0 = (u8 *)phys(code_pa[0]), *a1 = (u8 *)phys(code_pa[1]);
            u8 keep[16];
            memcpy(keep, a0 + 4092, 4);
            memcpy(keep + 4, a1, 8);
            static const u8 over_end[] = {0x90, 0xB8, 0x07, 0x00, 0x00, 0x00, 0x83, 0xC0, 0x01, 0xCD, 0x80};
            memcpy(a0 + 4092, over_end, 4);
            memcpy(a1, over_end + 4, 7);
            none();
            set(0, CODE + 4093, 0, 1);
            set(1, CODE + 4096, 0, 1);
            set(2, CODE + 4098, 0, 1);
            {
                Start a = hs0(h1, 0, 0);
                a.rip = CODE + 4092;
                hrun("over", a);
            }
            SEEN(2);
            TRAP(0, 1, CODE + 4093, 1);
            TRAP(1, 1, CODE + 4098, 4);
            CHECK((u32)last.r[0] == 8, "eax %d", last.r[0]);
            hend("on an instruction over the end of a page");
            memcpy(a0 + 4092, keep, 4);
            memcpy(a1, keep + 4, 8);
            // Data
            if (!REF) {
                none();
                set(0, DATA + 4096 + 65, 1, 1);
                set(1, DATA + 4096 + 2, 3, 2);
                set(2, DATA + 4096 + 1, 1, 1);
                hrun("rep", hs0(h14, 0, 0));
                SEEN(2);
                TRAP(0, 1, L(h14a), 1);
                TRAP(1, 1, L(h14b), 2);
                CHECK(ev[0].r[1] == 1 && ev[1].r[1] == 0, "rcx %d %d", ev[0].r[1], ev[1].r[1]);
                hend("data in the middle of a repeated instruction");
            } // QEMU stops only at its end
            none();
            set(0, STACK - 256 - 8, 1, 8);
            hrun("push", hs0(hs, 0, 0));
            SEEN(2);
            TRAP(0, 1, L(hs3), 1);
            TRAP(1, 1, L(hs3), 1);
            hend("the return address a call writes");
            none();
            set(0, STACK - 256 - 4, 3, 4);
            hrun("push", hs0(hs, 0, 0));
            SEEN(4);
            TRAP(0, 1, L(hs3), 1);
            TRAP(1, 1, L(hs1), 1);
            TRAP(2, 1, L(hs3), 1);
            TRAP(3, 1, L(hs2), 1);
            hend("and reads");
            none();
            set(0, DATA + 4096 + 400, 1, 8);
            set(1, DATA + 4096 + 400, 3, 1);
            set(2, DATA + 4096 + 40, 3, 1);
            set(3, DATA + 4096 + 72, 1, 8);
            hrun("fxsave", hs0(hf, 0, 0));
            SEEN(3);
            TRAP(0, 1, L(hf1), REF ? ev[0].dr6 & 15 : 15);
            TRAP(1, 1, L(hf2), REF ? ev[1].dr6 & 6 : 6);
            TRAP(2, 1, L(hf4), 4);
            hend("state saved and loaded whole, and text searches"); // QEMU reports only one of several
        }
        over = 0;
        how = BREAK;
        none();
#if HYBRID || REF // (alone the engine doesn't do these)
        {
            Start a = hs0(h19, 0, 0);
            a.r[6] = LATE;
            *pte_slot(root, LATE, true) = 0;
            invlpg(LATE);
            hrun("locked", a);
            SEEN(1);
            TRAP(0, 14, L(h19a), 0);
            CHECK((ev[0].flags & 0x401) == 0x401 && (last.r[0] & 0x401) == 0x401, "flags %x at the fault, %x behind it", ev[0].flags,
                last.r[0]);
            hend("a locked instruction over a 16-byte line that faults first keeps the carry and direction flags");
        }
        {
            Start a = hs0(h19, 0, 0);
            a.r[6] = LATE + 4096 - 16;
            *pte_slot(root, LATE, true) = late_pa | P | W | U;
            *pte_slot(root, LATE + 4096, true) = 0;
            invlpg(LATE);
            invlpg(LATE + 4096);
            hrun("locked over a page end", a);
            SEEN(1);
            TRAP(0, 14, L(h19a), 0);
            CHECK((ev[0].flags & 0x401) == 0x401 && (last.r[0] & 0x401) == 0x401, "flags %x at the fault, %x behind it", ev[0].flags,
                last.r[0]);
            *pte_slot(root, LATE + 4096, true) = 0;
            invlpg(LATE + 4096);
            hend("the same when the second of two pages is missing");
        }
#endif
        if (!hide) { // the kernel's own access to a watched address, and to the registers themselves
            fails_before = fails;
            none();
            set(0, DATA + 4096 + 64, 1, 8);
            evs = 0;
            arm();
            u64 next;
            __asm__ volatile("leaq 1f(%%rip), %0\n movl $5, (%1)\n1: nop\n" : "=&r"(next) : "r"(DATA + 4096 + 68) : "memory");
            wdr(7, 0);
            SEEN(1);
            CHECK(ev[0].rip == next && ev[0].dr6 == 1 && !ev[0].ring, "at %x, not %x, dr6 %x", ev[0].rip, next, (u64)ev[0].dr6);
            hend("the kernel writes to a watched address");
            fails_before = fails;
            none();
            wdr(0, 0x1234567890ULL);
            wdr(6, 0);
            wdr(7, 0x2A00);
            evs = 0;
            {
                u64 v;
                __asm__ volatile("mov %%dr0, %0" : "=r"(v));
                CHECK(v == 0x1234567890ULL, "dr0 %x", v);
            }
            SEEN(1);
            CHECK(ev[0].dr6 & 0x2000, "dr6 %x", (u64)ev[0].dr6);
            CHECK(rdr(7) == 0x400 || !(rdr(7) & 0x2000), "dr7 %x", rdr(7));
            wdr(7, 0);
            CHECK(rdr(7) == 0x400, "dr7 %x", rdr(7));
            wdr(6, 0);
            CHECK((rdr(6) & 0xFFFF0FF0ULL) == 0xFFFF0FF0ULL && !(rdr(6) & 0xE00F), "dr6 %x", rdr(6));
            hend("the registers themselves, and the general detect bit");
        }
        spaces();
        watched_table();
        if (!REF) copies(); // (plain QEMU stops only behind the last round)
    }
    hide = 0;
}

// ---- Random programs ----
typedef struct {
    i32 disp;
    u8 base, size, how;
} Mem; // how: 1 read, 2 write, 3 both
typedef struct {
    u8 len, rep, n;
    Mem m[2];
} Ins;
static Ins ins[8192];
static u8 code[8192];
static u32 co, at_ins, fn[3];
static int m32;
static u32 ws;
static void b(u32 x) { code[co++] = (u8)x; }
static void w4(u32 v) {
    b(v);
    b(v >> 8);
    b(v >> 16);
    b(v >> 24);
}
static void begin(void) {
    at_ins = co;
    ins[co] = (Ins){0};
}
static void end(void) { ins[at_ins].len = (u8)(co - at_ins); }
static void mem(u32 base, i32 disp, u32 size, u32 h) {
    Ins *i = &ins[at_ins];
    i->m[i->n++] = (Mem){disp, (u8)base, (u8)size, (u8)h};
}
static u32 size(void) { return 1u << rnd(m32 ? 3 : 4); }
static u32 wide(void) { return 2u << rnd(m32 ? 2 : 3); }
static u32 dst(u32 z) {
    static const u8 low[] = {0, 1, 2, 4, 5, 6}, all[] = {0, 1, 2, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15};
    return z == 1 ? low[rnd(6)] : all[rnd(m32 ? 6 : 14)];
}
static u32 src(u32 z) { return z > 1 && !rnd(8) ? 3 : dst(z); }
static i32 where(void) { return rnd(4) ? (i32)rnd(160) - 80 : (i32)rnd(3000) - 1500; }
static void pre(u32 z, u32 reg, u32 rm, int lock, u32 must) {
    if (lock) b(0xF0);
    if (z == 2) b(0x66);
    if (must) b(must);
    if (!m32 && (z == 8 || reg > 7 || rm > 7)) b(0x40 | (z == 8) << 3 | (reg >> 3) << 2 | rm >> 3);
}
static void at(u32 reg, i32 a) {
    b(0x83 | (reg & 7) << 3);
    w4((u32)a);
} // [rbx + a]
static void at_bp(u32 reg, i32 a) {
    b(0x45 | (reg & 7) << 3);
    b((u32)a);
} // [rbp + a]
// The chip can't do an atomic access over a 16-byte line. The engine has QEMU do those, so alone it can't.
static i32 whole(i32 a, u32 z) { return !REF && !HYBRID && (a & 15) + z > 16 ? a & ~15 : a; }
static void simple(void) {
    u32 z = size(), r = dst(z), s = src(z), o = rnd(8), x = rnd(4), t = rnd(2);
    i32 a = where();
    begin();
    switch (rnd(29)) {
    case 0:
    case 1:
        pre(z, s, r, 0, 0);
        b(o << 3 | (z > 1));
        b(0xC0 | (s & 7) << 3 | (r & 7));
        break;
    case 2:
        z = wide();
        r = dst(z);
        pre(z, 0, r, 0, 0);
        b(0x83);
        b(0xC0 | o << 3 | (r & 7));
        b(rnd(256));
        break;
    case 3:
    case 4:
        pre(z, r, 0, 0, 0);
        b(0x8A | (z > 1));
        at(r, a);
        mem(3, a, z, 1);
        break;
    case 5:
    case 6:
        pre(z, s, 0, 0, 0);
        b(0x88 | (z > 1));
        at(s, a);
        mem(3, a, z, 2);
        break;
    case 7:
    case 27:
        if (o != 7 && t) a = whole(a, z);
        pre(z, s, 0, o != 7 && t, 0);
        b(o << 3 | (z > 1));
        at(s, a);
        mem(3, a, z, o == 7 ? 1 : 3);
        break;
    case 8:
        pre(z, r, 0, 0, 0);
        b(o << 3 | 2 | (z > 1));
        at(r, a);
        mem(3, a, z, 1);
        break;
    case 9:
        o = rnd(4);
        if (t) a = whole(a, z);
        pre(z, 0, 0, t, 0);
        b((o < 2 ? 0xFE : 0xF6) | (z > 1));
        at(o, a);
        mem(3, a, z, 3);
        break;
    case 10:
        pre(z, 0, 0, 0, 0);
        b(0xC6 | (z > 1));
        at(0, a);
        if (z == 1)
            b(rnd(256));
        else if (z == 2) {
            b(rnd(256));
            b(rnd(256));
        } else
            w4(rnd(0x7FFFFFFF));
        mem(3, a, z, 2);
        break;
    case 11:
        z = m32 ? 4 : 8;
        r = dst(z);
        s = rnd(3);
        pre(z, r, 0, 0, 0);
        b(0x8D);
        b(0x84 | (r & 7) << 3);
        b(rnd(4) << 6 | s << 3 | 3);
        w4((u32)a);
        break;
    case 12:
        z = m32 ? 4 : 4u << rnd(2);
        r = dst(z);
        pre(z, r, 0, 0, 0);
        b(0x0F);
        b(0xB6 | t | rnd(2) << 3);
        at(r, a);
        mem(3, a, 1 + t, 1);
        break;
    case 13:
        pre(z, s, 0, 0, 0);
        b(0x84 | (z > 1));
        at(s, a);
        mem(3, a, z, 1);
        break;
    case 14:
        b(0x0F);
        b(0x10 | t);
        at(x, a);
        mem(3, a, 16, 1 + t);
        break;
    case 15:
        o = rnd(2);
        b(o ? 0xF2 : 0xF3);
        b(0x0F);
        b(0x10 | t);
        at(x, a);
        mem(3, a, o ? 8 : 4, 1 + t);
        break;
    case 16:
        a &= ~15;
        b(0x66);
        b(0x0F);
        b(t ? 0x7F : 0x6F);
        at(x, a);
        mem(3, a, 16, 1 + t);
        break;
    case 17:
        if (t) {
            b(0x66);
            b(0x0F);
            b(0xD6);
        } else {
            b(0xF3);
            b(0x0F);
            b(0x7E);
        }
        at(x, a);
        mem(3, a, 8, 1 + t);
        break;
    case 18:
        a = whole(a, z);
        pre(z, r, 0, 0, 0);
        b(0x86 | (z > 1));
        at(r, a);
        mem(3, a, z, 3);
        break;
    case 19:
        a = whole(a, z);
        pre(z, r, 0, t, 0);
        b(0x0F);
        b(0xC0 | (z > 1));
        at(r, a);
        mem(3, a, z, 3);
        break;
    case 20:
        a = whole(a, z);
        pre(z, s, 0, t, 0);
        b(0x0F);
        b(0xB0 | (z > 1));
        at(s, a);
        mem(3, a, z, 3);
        break;
    case 21: {
        static const u8 k[] = {4, 5, 7};
        o = k[rnd(3)];
        if (t) {
            pre(z, 0, r, 0, 0);
            b(0xD0 | (z > 1));
            b(0xC0 | o << 3 | (r & 7));
        } else {
            pre(z, 0, 0, 0, 0);
            b(0xD0 | (z > 1));
            at(o, a);
            mem(3, a, z, 3);
        }
        break;
    }
    case 22:
        if (t) {
            b(0x0F);
            b(0x90 | rnd(16));
            b(0xC0 | dst(1));
        } else {
            b(0x0F);
            b(0x90 | rnd(16));
            at(0, a);
            mem(3, a, 1, 2);
        }
        break;
    case 23:
        z = wide();
        r = dst(z);
        pre(z, r, 0, 0, 0);
        b(0x0F);
        b(0x40 | rnd(16));
        at(r, a);
        mem(3, a, z, 1);
        break;
    case 24:
        if (m32 || t) {
            a &= ~7;
            b(0xF0);
            b(0x0F);
            b(0xC7);
            at(1, a);
            mem(3, a, 8, 3);
        } else {
            a &= ~15;
            b(0xF0);
            b(0x48);
            b(0x0F);
            b(0xC7);
            at(1, a);
            mem(3, a, 16, 3);
        }
        break;
    case 25:
        b(0x66);
        b(0x0F);
        b(0xFE);
        b(0xC0 | x << 3 | rnd(4));
        break;
    case 26:
        if (t)
            b(0x90);
        else {
            b(0x0F);
            b(0x18);
            at(1, a);
        }
        break;
    case 28:
        z = 4;
        r = dst(z);
        pre(z, 0, r, 0, 0);
        b(0xB8 | (r & 7));
        w4(rnd(0x7FFFFFFF));
        break;
    }
    end();
}
static void imm32(u32 r, u32 v) {
    begin();
    pre(4, 0, r, 0, 0);
    b(0xB8 | (r & 7));
    w4(v);
    end();
}
static void some(u32 n) {
    while (n--) simple();
}
static void point(u32 r) { // at the data
#if MANY
    begin();
    pre(m32 ? 4 : 8, r, 0, 0, 0);
    b(0x8D);
    at(r, where());
    end();
#else
    imm32(r, (u32)DATA + 4096 + (u32)where());
#endif
}
static void jump(u32 op, u32 back) {
    begin();
    if (op < 0x80 && co + 2 - back < 120) {
        b(op);
        b(back - (co + 1));
    } else {
        b(0x0F);
        b(op + 0x10);
        w4(back - (co + 4));
    }
    end();
}
static void push(void) {
    u32 r = src(4);
    i32 a = where();
    begin();
    switch (rnd(4)) {
    default:
        pre(4, 0, r, 0, 0);
        b(0x50 | (r & 7));
        break;
    case 1:
        b(0x6A);
        b(rnd(256));
        break;
    case 2:
        b(0xFF);
        at(6, a);
        mem(3, a, ws, 1);
        break;
    }
    mem(4, -(i32)ws, ws, 2);
    end();
}
static void pop(void) {
    u32 r = dst(4);
    i32 a = where();
    begin();
    if (rnd(4)) {
        pre(4, 0, r, 0, 0);
        b(0x58 | (r & 7));
    } else {
        b(0x8F);
        at(0, a);
        mem(3, a, ws, 2);
    }
    mem(4, 0, ws, 1);
    end();
}
static void string(void) {
    static const u8 ops[] = {0xA4, 0xA6, 0xAA, 0xAC, 0xAE};
    u32 k = rnd(5), op = ops[k], z = size(), rep = rnd(3), back = !rnd(4), n = rnd(3) ? rnd(7) : rnd(90);
    if (rep) imm32(1, n);
    point(6);
    point(7);
    if (back) {
        begin();
        b(0xFD);
        end();
    }
    begin();
    if (rep) b(k == 1 || k == 4 ? 0xF2 | rnd(2) : 0xF3);
    if (z == 2) b(0x66);
    if (z == 8) b(0x48);
    b(op | (z > 1));
    ins[at_ins].rep = rep != 0;
    if (op != 0xAA && op != 0xAE) mem(6, 0, z, 1);
    if (op != 0xAC) mem(7, 0, z, op == 0xA4 || op == 0xAA ? 2 : 1);
    end();
    if (back) {
        begin();
        b(0xFC);
        end();
    }
}
static void item(void) {
    u32 k, l, r;
    i32 a = where();
    switch (rnd(24)) {
    default: simple(); break;
    case 0:
    case 1: {
        u32 far = rnd(3) == 0;
        begin();
        if (far) {
            b(0x0F);
            b(0x80 | rnd(16));
            w4(0);
        } else {
            b(0x70 | rnd(16));
            b(0);
        }
        end();
        k = co;
        some(rnd(4));
        if (far) {
            l = co - k;
            code[k - 4] = (u8)l;
            code[k - 3] = (u8)(l >> 8);
        } else
            code[k - 1] = (u8)(co - k);
        break;
    }
    case 2:
    case 3:
        begin();
        b(0xC7);
        at(0, 0x7F0);
        w4(1 + rnd(4));
        mem(3, 0x7F0, 4, 2);
        end();
        l = co;
        some(1 + rnd(5));
        begin();
        b(0xFF);
        at(1, 0x7F0);
        mem(3, 0x7F0, 4, 3);
        end();
        jump(0x75, l);
        break;
    case 4:
    case 5:
        k = rnd(3);
        if (k == 2) push();
        begin();
        b(0xE8);
        w4(fn[k] - (co + 4));
        mem(4, -(i32)ws, ws, 2);
        end();
        break;
    case 6:
        r = dst(4);
        imm32(r, (u32)CODE + fn[rnd(2)]);
        if (rnd(2)) {
            begin();
            pre(4, 0, r, 0, 0);
            b(0xFF);
            b(0xD0 | (r & 7));
            mem(4, -(i32)ws, ws, 2);
            end();
        } else {
            begin();
            pre(ws, r, 0, 0, 0);
            b(0x89);
            at(r, 0x7D0);
            mem(3, 0x7D0, ws, 2);
            end();
            begin();
            b(0xFF);
            at(2, 0x7D0);
            mem(3, 0x7D0, ws, 1);
            mem(4, -(i32)ws, ws, 2);
            end();
        }
        break;
    case 7:
        k = 1 + rnd(4);
        if (rnd(2)) {
            begin();
            b(0xEB);
            b(k);
            end();
        } else {
            r = dst(4);
            l = co;
            imm32(r, 0);
            begin();
            pre(4, 0, r, 0, 0);
            b(0xFF);
            b(0xE0 | (r & 7));
            end();
            u32 v = (u32)CODE + co + k;
            for (u32 i = 0; i < 4; i++) code[l + (r > 7) + 1 + i] = (u8)(v >> 8 * i);
        }
        while (k--) b(0xCC);
        break;
    case 8:
    case 9:
        k = 1 + rnd(4);
        for (u32 i = 0; i < k; i++) push();
        some(rnd(3));
        for (u32 i = 0; i < k; i++) pop();
        break;
    case 10:
    case 11:
    case 12: string(); break;
    case 13: {
        static const u8 ld[] = {0xD9, 0, 4, 0xDD, 0, 8, 0xDB, 0, 4, 0xDF, 5, 8}, st[] = {0xD9, 3, 4, 0xDD, 3, 8, 0xDB, 3, 4, 0xDF, 7, 8};
        k = 3 * rnd(4);
        begin();
        b(ld[k]);
        at(ld[k + 1], a);
        mem(3, a, ld[k + 2], 1);
        end();
        k = 3 * rnd(4);
        a = where();
        begin();
        b(st[k]);
        at(st[k + 1], a);
        mem(3, a, st[k + 2], 2);
        end();
        break;
    }
    case 14:
    case 15:
        begin();
        b(0xC8);
        b(32);
        b(0);
        b(0);
        mem(4, -(i32)ws, ws, 2);
        end();
        for (k = 2 + rnd(6); k; k--) {
            u32 z = size();
            a = -(i32)z - (i32)rnd(24);
            do r = dst(z);
            while (r == 5 && z > 1);
            begin();
            pre(z, r, 0, 0, 0);
            l = rnd(3);
            b(0x88 | (z > 1) | (l ? 2 : 0));
            at_bp(r, a);
            mem(5, a, z, l ? 1 : 2);
            end();
        }
        begin();
        b(0xC9);
        mem(5, 0, ws, 1);
        end();
        break;
    case 16:
        begin();
        b(0x9C);
        mem(4, -(i32)ws, ws, 2);
        end();
        begin();
        b(0x9D);
        mem(4, 0, ws, 1);
        end();
        begin();
        b(0xC7);
        b(0x44);
        b(0x24);
        b(-(i32)ws);
        w4(rnd(0x7FFFFFFF));
        mem(4, -(i32)ws, 4, 2);
        end();
        break; // the flags on the stack have the trap flag in them while it is stepped: nobody may read them later
    }
}
static u32 starts[4096], n_starts, stop_at;
static void generate(void) {
    memset(code, 0xCC, sizeof code);
    memset(ins, 0, sizeof ins);
    ws = m32 ? 4 : 8;
    co = rnd(3) ? rnd(200) : 3300 + rnd(700);
    u32 limit = co + 120 + rnd(700);
    for (u32 i = 0; i < 3; i++) {
        fn[i] = co;
        some(1 + rnd(4));
        begin();
        if (i == 2) {
            b(0xC2);
            b(ws);
            b(0);
        } else
            b(0xC3);
        mem(4, 0, ws, 1);
        end();
    }
    stop_at = co;
    for (u32 i = 0; i < 4; i++) {
        begin();
        b(0x0F);
        b(0x10);
        at(i, (i32)i * 16);
        mem(3, (i32)i * 16, 16, 1);
        end();
    }
    u32 entry = stop_at;
    while (co < limit) item();
    begin();
    b(0xCD);
    b(0x80);
    end();
    stop_at = at_ins;
    n_starts = 0;
    for (u32 i = 0; i < 8192; i++)
        if (ins[i].len) starts[n_starts++] = i;
    at_ins = entry;
}
static u8 *data0, *after;
static void run(const Start *s, u64 flags) {
#if MANY
    if (TICK) poke_others();
#endif
    for (u32 i = 0; i < 2; i++) memcpy(phys(data_pa[i]), data0 + 4096 * i, 4096);
    for (u32 i = 256; i < 512; i++)
        phys(stack_pa[0])[i] = 0x0123456789ABCDEFULL * i; // programs read places on the stack that they haven't written
    Start x = *s;
    x.flags |= flags;
    evs = tick_n = 0;
    passing = 0;
    last = (Event){0};
    arm();
    go(&x);
    wdr(7, 0);
    wdr(6, 0);
}
static int differ(const Event *x, const Event *y, u64 mask) { // 0, or what: 1 rip, 2 flags, 3 + n a register, 19 the data
    if (x->rip != y->rip) return 1;
    for (int i = 0; i < (m32 ? 8 : 16); i++)
        if (m32 ? (u32)x->r[i] != (u32)y->r[i] : x->r[i] != y->r[i]) return 3 + i;
    return x->sum != y->sum ? 19 : (x->flags ^ y->flags) & mask ? 2 : 0;
}
static void show(void) {
    static const char *const kind[] = {"code", "write", "io", "access"};
    kprintf("  dr7 %x (%s, %s), code from +%x, end +%x\n", d7, hide ? "off in the kernel" : "left on", over ? "taken off for a step" : "RF",
        (u64)starts[0], (u64)stop_at);
    for (int i = 0; i < 4; i++)
        if (d7 >> 2 * i & 3) {
            u32 l = d7 >> (18 + 4 * i) & 3;
            kprintf("  dr%d: %s %x, %d bytes\n", (u64)i, kind[d7 >> (16 + 4 * i) & 3], d[i],
                (u64)(l == 0   ? 1
                      : l == 1 ? 2
                      : l == 3 ? 4
                               : 8));
        }
}
static void bytes(u64 rip) {
    u32 o = (u32)(rip - CODE);
    if (o >= 8192) return;
    kprintf("  +%x:", (u64)o);
    for (u32 i = 0; i < ins[o].len; i++) kprintf(" %x", (u64)code[o + i]);
    kprintf("\n");
}
static const Event *state(u32 k, const Event *first) { return k ? &steps[k - 1] : first; }
static u32 data_bits(const Event *s) { // which breakpoints on data the instruction at this state meets
    const Ins *in = &ins[s->rip - CODE];
    u32 hit = 0;
    if (in->rep && !(m32 ? (u32)s->r[1] : s->r[1])) return 0;
    for (u32 i = 0; i < in->n; i++) {
        u64 a = s->r[in->m[i].base] + (u64)(i64)in->m[i].disp;
        if (m32) a = (u32)a;
        for (int k = 0; k < 4; k++) {
            u32 t = d7 >> (16 + 4 * k) & 3, l = d7 >> (18 + 4 * k) & 3;
            l = l == 0 ? 1 : l == 1 ? 2 : l == 3 ? 4 : 8;
            if ((d7 >> 2 * k & 3) && t && (in->m[i].how & 2 || t == 3) && a < d[k] + l && d[k] < a + in->m[i].size) hit |= 1u << k;
        }
    }
    return hit;
}
static u64 total_steps, total_code, total_data, total_both, stale;
static void program(u64 seed) {
    rs = seed * 0x9E3779B97F4A7C15ULL | 1;
    for (int i = 0; i < 8; i++) rnd(2);
    m32 = (int)(seed & 1);
    generate();
    u32 entry = at_ins;
    together(); // all have the same code. Whoever is first at it writes over what the others have run until now
    for (u32 i = 0; i < 2; i++) memcpy(phys(code_pa[i]), code + 4096 * i, 4096);
    together();
#if MANY
    rs ^= (cpu + 1) * 0xD6E8FEB86659FD93ULL; // from here on each has its own
#endif
    for (u32 i = 0; i < 8192 / 8; i++)
        ((u64 *)data0)[i] = rnd(4) ? (u64)rnd(1u << 30) << 34 ^ rnd(1u << 30) : 0x3FF0000000000000ULL + ((u64)rnd(1000) << 40);
#ifdef SHOW // MORE=-DSHOW=0x1e2: the instruction at that place in each program
    kprintf("program %d:\n", seed);
    bytes(CODE + SHOW);
#endif
    Start s = {.rip = CODE + entry, .flags = 2 | (rnd(0x1000) & 0x8D5) | (TICK ? 0x200 : 0), .cs = m32 ? 0x43 : 0x2B, .ss = 0x23};
    for (int i = 0; i < 16; i++) s.r[i] = (u64)rnd(1u << 30) << (m32 ? 1 : 33) ^ rnd(1u << 30);
    if (m32)
        for (int i = 0; i < 16; i++) s.r[i] = i < 8 ? (u32)s.r[i] : 0;
    s.r[3] = DATA + 4096;
    s.r[4] = STACK - 512;
    s.r[5] = DATA + 4096 + 100;
    Event first = {.rip = s.rip, .flags = s.flags};
    memcpy(first.r, s.r, sizeof first.r);
    {
        Frame f = {0};
        for (u32 i = 0; i < 2; i++) memcpy(phys(data_pa[i]), data0 + 4096 * i, 4096);
        Event e;
        take(&e, &f, 0);
        first.sum = e.sum;
    }
    none();
    hide = (int)rnd(2);
    over = (int)rnd(2);
    how = BREAK;
    run(&s, 0);
    Event free = last;
    for (u32 i = 0; i < 2; i++) memcpy(after + 4096 * i, phys(data_pa[i]), 4096);
    if (evs) {
        kprintf("FAIL program %d: %d traps without a breakpoint\n", seed, (u64)evs);
        bad++;
        return;
    }
    // an instruction at a time
    how = STEP;
    run(&s, TF);
    int w = differ(&last, &free, MASK);
    int m = same_mem(phys(data_pa[0]), after, 4096) && same_mem(phys(data_pa[1]), after + 4096, 4096);
    if (w || !m) {
        kprintf("FAIL program %d (%d-bit), an instruction at a time: %s %d is different at the end: %x %x, not %x %x\n", seed,
            (u64)(m32 ? 32 : 64), m ? "register" : "memory", (u64)w, w > 2 && w < 19 ? last.r[w - 3] : last.rip, last.flags,
            w > 2 && w < 19 ? free.r[w - 3] : free.rip, free.flags);
        bad++;
        return;
    }
    n_steps = 0;
    for (u32 i = 0; i < evs; i++) {
        const Event *was = n_steps ? &steps[n_steps - 1] : &first;
        u64 o = ev[i].rip - CODE;
        if (REF && ins[was->rip - CODE].rep && ev[i].rip == was->rip + ins[was->rip - CODE].len && n_steps &&
            steps[n_steps - 1].rip == (n_steps > 1 ? steps[n_steps - 2].rip : first.rip) && !(m32 ? (u32)was->r[1] : was->r[1])) {
            steps[n_steps - 1] = ev[i];
            continue;
        } // QEMU's extra one
        if (ev[i].vec != 1 || ev[i].dr6 != BS || o >= 8192 || !ins[o].len) {
            kprintf("FAIL program %d: step %d ends at +%x with dr6 %x, vector %d\n", seed, (u64)i, o, (u64)ev[i].dr6, (u64)ev[i].vec);
            bytes(was->rip);
            bad++;
            return;
        }
        steps[n_steps++] = ev[i];
    }
    if (!n_steps || steps[n_steps - 1].rip != CODE + stop_at) {
        kprintf("FAIL program %d: the last of %d steps is at +%x, not +%x\n", seed, (u64)n_steps,
            n_steps ? steps[n_steps - 1].rip - CODE : 0, (u64)stop_at);
        bad++;
        return;
    }
    total_steps += n_steps;
#ifdef STEPS // MORE=-DSTEPS: what ran, for a single program
    for (u32 i = 0; i < n_steps; i++) {
        const Event *e = state(i, &first);
        kprintf("step %d flags %x rcx %x rsp %x rsi %x rdi %x rax %x rdx %x r10 %x", (u64)i, e->flags, e->r[1], e->r[4], e->r[6], e->r[7],
            e->r[0], e->r[2], e->r[10]);
        bytes(e->rip);
    }
#endif
    for (int round = 0; round < 3; round++) {
        none();
        hide = (int)rnd(2);
        over = (int)rnd(2);
        int both = !REF && round == 2; // the trap flag as well
        for (int i = 0; i < 4; i++) {
            if (!rnd(6)) continue;
            if (rnd(5) < 2) {
                u64 at = rnd(4) ? state(rnd(n_steps + 1), &first)->rip : CODE + starts[rnd(n_starts)];
                if (REF && ins[at - CODE].rep) continue;
                set(i, at, 0, 1);
                continue;
            }
            u32 l = 1u << rnd(4);
            u64 a = DATA + 4096 + (u64)(i64)where();
            for (int k = 0; k < 20; k++) {
                const Event *e = state(rnd(n_steps), &first);
                const Ins *in = &ins[e->rip - CODE];
                if (!in->n) continue;
                const Mem *q = &in->m[rnd(in->n)];
                a = e->r[q->base] + (u64)(i64)q->disp + rnd(q->size + 6) - 3;
                if (m32) a = (u32)a;
                break;
            }
            set(i, a & ~(u64)(l - 1), rnd(2) ? 1 : 3, l);
        }
        d7 |= rnd(4) << 8;
        wants = 0;
        int skip = 0;
        if (REF && d7 & 0x11110000) over = 0; // QEMU mixes up a step and a hit on data by the same instruction
        for (u32 k = 0; k <= n_steps; k++) {
            const Event *e = state(k, &first);
            u32 c = code_bits(e->rip);
            if (c && !(k && ins[e->rip - CODE].rep && state(k - 1, &first)->rip == e->rip)) {
                want[wants] = *e;
                want[wants++].dr6 = c;
            }
            if (k == n_steps) break;
            c = data_bits(e);
            skip |= REF && c && (ins[e->rip - CODE].rep || code[e->rip - CODE] == 0x9C);
            if (c || both) {
                want[wants] = steps[k];
                want[wants++].dr6 = c | (both ? BS : 0);
            }
        }
        if (skip) continue; // QEMU stops only when all rounds of the instruction are done, and loses the flags at a pushf that hits
        how = both ? STEP : BREAK;
        u64 armed = d7;
        run(&s, both ? TF : 0);
        d7 = armed;
        w = 0;
        u32 k = 0;
        u32 e = 0;
        for (; k < wants && e < evs && !w; k++, e++) {
            const Event *a = &ev[e], *z = &want[k];
            bool code = z->dr6 & 15 && !(z->dr6 & BS) && code_bits(z->rip) & z->dr6;
            w = differ(a, z, MASK);
            if (w == 2 && !REF && !code && !both) {
                stale++;
                w = 0;
            }
            if (!w && !both && (a->flags & TF)) w = 21;
            if (!w && a->dr6 != z->dr6) {
                w = 20;
                if (REF && !code && a->dr6 & z->dr6) {
                    w = 0;
                    if (k + 1 < wants && z[1].rip == z->rip && a->dr6 & z[1].dr6 & code_bits(z->rip)) k++;
                } // QEMU reports one of several, old ones too, and a breakpoint on the next instruction along with it
            }
            if (code)
                total_code++;
            else if (both)
                total_both++;
            else
                total_data++;
        }
        if (w || k != wants || e != evs) {
            if (w) k--, e--;
            kprintf("FAIL program %d (%d-bit) round %d: %d stops, not %d; the first wrong one is number %d, not %d (what: %d)\n", seed,
                (u64)(m32 ? 32 : 64), (u64)round, (u64)evs, (u64)wants, (u64)e, (u64)k, (u64)w);
            show();
            if (e < evs) {
                kprintf("  got +%x dr6 %x flags %x ring %d", ev[e].rip - CODE, (u64)ev[e].dr6, ev[e].flags, (u64)ev[e].ring);
                if (w > 2 && w < 19) kprintf(" r%d %x", (u64)(w - 3), ev[e].r[w - 3]);
                kprintf("\n");
            }
            for (u32 i = 0; i < tick_n && i < 24; i++)
                kprintf("  an interrupt at +%x with flags %x after %d stops\n", tick_at[i].rip - CODE, tick_at[i].flags, tick_at[i].evs);
            if (k < wants) {
                kprintf("  not +%x dr6 %x flags %x", want[k].rip - CODE, (u64)want[k].dr6, want[k].flags);
                if (w > 2 && w < 19) kprintf(" r%d %x", (u64)(w - 3), want[k].r[w - 3]);
                kprintf("\n");
                for (u32 i = 0; i < n_steps; i++)
                    if (!differ(&steps[i], &want[k], MASK)) {
                        bytes(state(i, &first)->rip);
                        break;
                    }
            }
            bad++;
            return;
        }
        w = differ(&last, &free, MASK);
        m = same_mem(phys(data_pa[0]), after, 4096) && same_mem(phys(data_pa[1]), after + 4096, 4096);
        if (w || !m) {
            kprintf("FAIL program %d round %d: with breakpoints it ends another way (%d)\n", seed, (u64)round, (u64)w);
            show();
            bad++;
            return;
        }
    }
    none();
    how = BREAK;
    run(&s, 0);
    if (evs || differ(&last, &free, MASK)) {
        kprintf("FAIL program %d: without breakpoints again, %d traps\n", seed, (u64)evs);
        bad++;
    }
}
// ---- How fast ----
static u64 mhz = 1000;        // of the time stamp counter: nanoseconds in the engine alone
static void calibrate(void) { // by QEMU's timer chip, 10 ms
#if HYBRID || REF
#define OUT(p, v) __asm__ volatile("outb %0, %1" : : "a"((u8)(v)), "Nd"((unsigned short)(p)))
    u8 x;
    __asm__ volatile("inb $0x61, %0" : "=a"(x));
    OUT(0x61, (x & ~2) | 1);
    OUT(0x43, 0xB0);
    OUT(0x42, 11932 & 255);
    OUT(0x42, 11932 >> 8);
    u64 t = rdtsc();
    do __asm__ volatile("inb $0x61, %0" : "=a"(x));
    while (!(x & 0x20));
    mhz = (rdtsc() - t) / 10000;
    kprintf("time stamp counter: %d MHz\n", mhz);
#endif
}
static void speeds(void) {
    calibrate();
    quick = 1;
    static const u8 loop[] = {0x8B, 0x03, 0x01, 0xC8, 0x89, 0x43, 0x08, 0x48, 0xFF, 0xC9, 0x75, 0xF4, 0xCD,
        0x80}; // mov (%rbx),%eax; add %ecx,%eax; mov %eax,8(%rbx); dec %rcx; jnz; int $0x80
    memcpy(phys(code_pa[0]) + 64, loop, sizeof loop);
    Start s = {.rip = CODE + 512, .flags = 2, .cs = 0x2B, .ss = 0x23};
    s.r[3] = DATA + 4096;
    s.r[4] = STACK - 512;
    hide = over = 0;
    u64 plain = 0;
    static const char *const what[] = {
        "nothing", "code on the same page", "a write elsewhere", "a write on the same page", "an access on the same page"};
    for (int k = 0; k < 5; k++) {
        none();
        if (k == 1) set(0, CODE + 512 + 13, 0, 1);
        if (k == 2) set(0, STACK - 4096, 1, 8);
        if (k == 3) set(0, DATA + 4096 + 16, 1, 8);
        if (k == 4) set(0, DATA + 4096 + 16, 3, 4);
        u64 best = ~0ULL, n = k && (HYBRID || REF) ? 300000 : 3000000;
        s.r[1] = n;
        for (int i = 0; i < 5; i++) {
            how = BREAK;
            evs = 0;
            passing = 0;
            arm();
            u64 t = rdtsc();
            go(&s);
            t = rdtsc() - t;
            wdr(7, 0);
            if (t < best) best = t;
        }
        best = best * 1000000 / mhz / n;
        if (!k) plain = best;
        kprintf("armed: %s: %d ps a round, %d percent of the speed without\n", what[k], best, plain * 100 / best);
    }
    for (int k = 0; k < 3; k++) {
        none();
        how = k ? BREAK : STEP;
        if (k == 1) set(0, CODE + 512, 0, 1);
        if (k == 2) set(0, DATA + 4096 + 8, 1, 4);
        u64 best = ~0ULL, n = 400;
        s.r[1] = n;
        for (int i = 0; i < 9; i++) {
            evs = 0;
            passing = 0;
            arm();
            Start x = s;
            if (!k) x.flags |= TF;
            u64 t = rdtsc();
            go(&x);
            t = (rdtsc() - t) / evs;
            wdr(7, 0);
            if (t < best) best = t;
        }
        kprintf("%s: %d ns each\n", k == 0 ? "a step" : k == 1 ? "a hit on code" : "a hit on data", best * 1000 / mhz);
    }
}
#if MANY
static void speeds_of_others(void) { // the first processor is debugged, the others run a loop at the same time: what does that do to them?
    static const u8 loop[] = {0x8B, 0x03, 0x01, 0xC8, 0x89, 0x43, 0x08, 0x48, 0xFF, 0xC9, 0x75, 0xF4, 0xCD, 0x80};
    Meet *m = meet();
    quick = 1;
    if (!cpu) {
        calibrate();
        m->ticks = mhz;
        memcpy(phys(code_pa[0]) + 64, loop, sizeof loop);
    }
    Start s = {.rip = CODE + 512, .flags = 2, .cs = 0x2B, .ss = 0x23};
    s.r[3] = DATA + 4096;
    s.r[4] = STACK - 512;
    hide = over = 0;
    u64 plain = 0;
    static const char *const what[] = {"nothing", "steps", "breakpoints on code", "breakpoints on data"};
    for (int k = 0; k < 4; k++) {
        together();
        mhz = m->ticks;
        m->laps = 0;
        together();
        none();
        if (cpu) {
            u64 n = 100000, laps = 200;
            s.r[1] = n;
            how = BREAK;
            arm();
            u64 t = rdtsc();
            for (u64 i = 0; i < laps; i++) {
                evs = 0;
                go(&s);
                if (rdtsc() - t > mhz * 2000000) laps = i + 1;
            }
            t = (rdtsc() - t) * 1000000 / mhz / (n * laps);
            __atomic_add_fetch(&m->laps, 1, __ATOMIC_SEQ_CST);
            if (!k) plain = t;
            kprintf("while the first processor has %s: %d ps a round, %d percent of the speed without\n", what[k], t, plain * 100 / t);
        } else {
            how = k == 1 ? STEP : BREAK;
            if (k == 2) set(0, CODE + 512, 0, 1);
            if (k == 3) set(0, DATA + 4096 + 8, 1, 4);
            u64 n = 0, t = rdtsc();
            s.r[1] = 400;
            while (m->laps < CPUS - 1) {
                if (!k) {
                    __asm__ volatile("pause");
                    continue;
                }
                evs = 0;
                passing = 0;
                arm();
                Start x = s;
                if (k == 1) x.flags |= TF;
                go(&x);
                wdr(7, 0);
                n += evs;
            }
            if (k) kprintf("%s: %d ns each\n", what[k], (rdtsc() - t) * 1000 / mhz / n);
        }
    }
}
// ONLY=4: one processor makes QEMU stop all the others again and again (a locked instruction over a 16-byte line that meets a breakpoint on
// data), some write into code, the rest run that code all the time. So a processor that is about to write often leaves for QEMU right then,
// and nobody may wait for its store for ever. What the code returns only goes up.
#ifndef SECONDS
#define SECONDS 5
#endif
static void parked(void) {
#if HYBRID || REF
    static const u8 locked[] = {
        0xF0, 0x0F, 0xC1, 0x46, 0x0E, 0xFF, 0xC9, 0x75, 0xF7, 0xCD, 0x80}; // 1: lock xadd %eax, 14(%rsi); dec %ecx; jnz 1b; int $0x80
#else
    static const u8 locked[] = {0x90, 0x01, 0x46, 0x0E, 0x90, 0xFF, 0xC9, 0x75, 0xF7, 0xCD,
        0x80}; // the engine alone has nobody to stop it: 1: add %eax, 14(%rsi) and so on
#endif
    enum { WRITERS = CPUS < 4 ? 1 : CPUS / 2 - 1 };
    Meet *m = meet();
    u8 *page = (u8 *)phys(code_pa[0]);
    u64 n = 0, wrong = 0, news = 0;
    quick = 1;
    if (!cpu) {
        calibrate();
        m->ticks = mhz;
        for (u32 w = 0; w < WRITERS; w++) {
            u8 *f = page + 67 + 128 * w;
            f[0] = 0xB8;
            *(u32 *)(f + 1) = 0;
            f[5] = 0xC3;
        }
        memcpy((u8 *)phys(code_pa[1]) + 64, locked, sizeof locked);
        m->laps = 0;
    } // mov $n, %eax; ret
    together();
    mhz = m->ticks;
    none();
    u64 t = rdtsc();
    if (!cpu) {
        Start s = {.rip = CODE + 4096 + 64, .flags = 2, .cs = 0x2B, .ss = 0x23};
        s.r[4] = STACK - 512;
        s.r[6] = DATA + 4096;
        hide = over = passing = 0;
        how = BREAK;
        set(0, DATA + 4096 + 14, 1, 4);
        while (rdtsc() - t < mhz * 1000000 * SECONDS) {
            s.r[1] = 4;
            evs = 0;
            arm();
            go(&s);
            wdr(7, 0);
            n += evs;
        }
        m->laps = 1;
    } else if (cpu <= WRITERS) {
        volatile u32 *at = (volatile u32 *)(page + 68 + 128 * (cpu - 1));
        while (!m->laps) {
            *at = (u32)++n;
            if (!(n & 7))
                for (int i = 0; i < 200; i++) __asm__ volatile("pause");
        }
    } else {
        u32 last_seen[WRITERS] = {0};
        while (!m->laps)
            for (u32 w = 0; w < WRITERS; w++) {
                u32 v = ((u32 (*)(void))(CODE + 67 + 128 * w))();
                if (v < last_seen[w]) wrong++;
                news += v != last_seen[w];
                last_seen[w] = v;
                n++;
            }
    }
    t = rdtsc() - t;
    kprintf("%s: %d a second", !cpu ? "stops on data" : cpu <= WRITERS ? "writes into code" : "calls", n * 1000000 / (t / mhz));
    if (cpu > WRITERS) kprintf(", %d times a second something new", news * 1000000 / (t / mhz));
    if (wrong) {
        fails++;
        kprintf(", FAIL: old code came back");
    }
    kprintf("\n");
    together();
    __asm__ volatile("cpuid" : : "a"(0) : "rbx", "rcx", "rdx", "memory");
    if (cpu > WRITERS)
        for (u32 w = 0; w < WRITERS; w++) {
            u32 v = ((u32 (*)(void))(CODE + 67 + 128 * w))(), last = *(u32 *)(page + 68 + 128 * w);
            if (v != last) {
                kprintf("FAIL: the code gives %d, but %d was written last\n", (u64)v, (u64)last);
                fails++;
            }
        }
}
void kmain(u64 ram, u64 id) {
#else
void kmain(u64 ram) {
#endif
    u64 cr4;
    __asm__ volatile("mov %%cr4, %0" : "=r"(cr4));
    cr4 |= 0x600;
    __asm__ volatile("mov %0, %%cr4" : : "r"(cr4));
    if (HIGH) {
        cr4 |= 0x40000;
        __asm__ volatile("mov %0, %%cr4" : : "r"(cr4));
        __asm__ volatile("xsetbv" : : "c"(0), "a"(7), "d"(0));
    } // as Windows does. The engine shares no code of a system that has AVX and leaves it off
#if MANY
    cpu = (u32)id;
    next_frame = OWN(id) + (8 << 20);
    ram_size = ram < OWN(id + 1) ? ram : OWN(id + 1);
#else
    ram_size = ram;
    next_frame = 32ULL << 20;
#endif
    setup_tables();
    set_gate(1, isr1, 0, 0);
    set_gate(3, isr3, 3, 0);
    static u64 gdt2[10] __attribute__((aligned(16)));
    memcpy(gdt2, gdt, sizeof gdt);
    gdt2[8] = 0x00CFFA000000FFFFULL;
    struct {
        u16 limit;
        u64 base;
    } __attribute__((packed)) g = {sizeof gdt2 - 1, (u64)gdt2};
    __asm__ volatile("lgdt %0; mov %1, %%ds; mov %1, %%es" : : "m"(g), "r"(0x23)); // flat data segments, as 32-bit code needs them
#if MANY
    many_descriptors(gdt2, sizeof gdt2);
#if HYBRID || REF
    if (!id) start_others();
#endif
#if MANY == 2
    my_data = CODE + 0x01000000 + (id << 20);
#endif
#endif
    memcpy(kernel_pml4, phys(read_cr3() & ADDR), 4096);
    root = new_space();
    switch_to(root, 0, false);
    for (u32 i = 0; i < 2; i++) {
        code_pa[i] = frame_alloc();
        map4k(root, CODE + 4096 * i, code_pa[i], P | U);
        map4k(root, CODE2 + 4096 * i, code_pa[i], P | W | U);
        data_pa[i] = frame_alloc();
        map4k(root, DATA + 4096 * i, data_pa[i], P | W | U);
        stack_pa[i] = frame_alloc();
        map4k(root, STACK - 4096 * (i + 1), stack_pa[i], P | W | U);
    }
#if MANY
    Meet *m = meet();
    if (!id) {
        m->code[0] = frame_alloc();
        m->code[1] = frame_alloc();
        m->space = frame_alloc();
        for (int i = 256; i < 512; i++) phys(m->space)[i] = phys(m->boot)[i];
        for (u32 i = 0; i < 2; i++) {
            map4k(m->space, CODE + 4096 * i, m->code[i], P | U);
            map4k(m->space, CODE2 + 4096 * i, m->code[i], P | W | U);
        }
    }
    together();
    area[3] = area[4] = root;
#if MANY == 2 // the own space has nothing where the code is: the breakpoints are set before their page is seen
    only_me(true);
    for (u32 i = 0; i < 2; i++) {
        code_pa[i] = m->code[i];
        *pte_slot(root, CODE + 4096 * i, true) = *pte_slot(root, CODE2 + 4096 * i, true) = 0;
        map4k(m->space, DATA + 4096 * i, data_pa[i], P | W | U);
        map4k(m->space, STACK - 4096 * (i + 1), stack_pa[i], P | W | U);
    }
    only_me(false);
    area[4] = m->space;
    write_cr3(read_cr3());
    together();
#endif
#endif
    late_pa = frame_alloc();
    ev = grab(MOST * sizeof *ev);
    steps = grab(MOST * sizeof *steps);
    want = grab(2 * MOST * sizeof *want);
    data0 = grab(8192);
    after = grab(8192);
    if (TICK) outl(0xF0, TICK);
    if (MANY < 2 && (!ONLY || ONLY == 1)) by_hand();
#if MANY == 2
    if (!ONLY || ONLY == 1) from_another();
#endif
#if MANY == 1 // by hand each had its code in frames of its own, as it changes some of it
    together();
    for (u32 i = 0; i < 2; i++) {
        code_pa[i] = m->code[i];
        map4k(root, CODE + 4096 * i, code_pa[i], P | U);
        map4k(root, CODE2 + 4096 * i, code_pa[i], P | W | U);
    }
    write_cr3(read_cr3());
#endif
    u32 done = 0;
#if MANY
    if (!ONLY || ONLY == 2)
        for (; done < PROGRAMS; done++) {
            together();
            if (m->stop) break;
            program(SEED + done);
            if (bad >= 5) m->stop = 1;
        }
#else
    if (!ONLY || ONLY == 2)
        for (; done < PROGRAMS && bad < 5; done++) program(SEED + done);
#endif
    if (TICK) outl(0xF0, 0);
    if (done)
        kprintf("%s: %d of %d programs wrong, %d steps, %d stops on code, %d on data, %d with the trap flag as well", bad ? "FAIL" : "PASS",
            (u64)bad, (u64)done, total_steps, total_code, total_data, total_both);
    if (done && stale) kprintf(", flags that the program never reads are old at %d of those on data", stale);
    if (done) kprintf("; %d ticks\n", ticks);
#if MANY
    if (ONLY == 3) speeds_of_others();
    if (ONLY == 4) parked();
#else
    if (ONLY == 3) speeds();
#endif
    if (ONLY < 3)
        kprintf("%s: %d checks by hand failed, %d of %d programs, %d odd steps\n", fails || bad || odd ? "FAIL" : "PASS", (u64)fails,
            (u64)bad, (u64)done, (u64)odd);
#if MANY
    __atomic_add_fetch(&m->bad, fails + bad + odd, __ATOMIC_SEQ_CST);
    together();
    if (id)
        for (;;) __asm__ volatile("hlt");
    bad = m->bad;
    fails = odd = 0;
    (kprintf)("END\n");
#else
    kprintf("END\n");
#endif
    kexit(fails || bad || odd ? 1 : 0);
}
