// What one processor changes under another that is running it. The first goes round in a small loop with interrupts on, in ring 0 or 3. The
// second changes the constant in the loop's code, or maps the code page or a data page to another frame. In half of the rounds it runs the
// loop itself (which makes the entry of the old translation lead to the new one). Then it interrupts the first, whose handler flushes what
// an operating system would flush, and waits for the answer. The way back is IRET, so from then on the first has to see what is new. On the
// project's test kernel, two processors.
#define kmain project_main
#define trap_dispatch project_trap
#include "kernel.c"
#undef kmain
#undef trap_dispatch
#ifndef ROUNDS
#define ROUNDS 600
#endif
#define PCODE 0x20000000ULL
#define PDATA 0x20010000ULL
#define PCTL 0x20020000ULL
#define G 0x100ULL
typedef struct {
    volatile u32 code, data;
    volatile u64 count, stop, pad[5];
} Ctl;
static Ctl *ctl;
enum { CODE_BYTES, CODE_INVLPG, CODE_CR3, CODE_GLOBAL, DATA_INVLPG, DATA_CR3, MODES };
static const char *const names[] = {"code changed in place", "code page elsewhere, invlpg", "code page elsewhere, CR3",
    "global code page elsewhere, CR4.PGE", "data page elsewhere, invlpg", "data page elsewhere, CR3"};
static volatile u32 second_go, phase, mode_now, verdict; // (the first one ends the run: the harness waits for it)
static volatile u64 acks, came_at;
static u64 root_, code_pa[2], data_pa[2];
static struct {
    u16 limit;
    u64 base;
} __attribute__((packed)) gdt_at, idt_at;
static u64 gdt2[8] __attribute__((aligned(16)));
static typeof(tss) tss2;
static typeof(percpu) percpu2;
static u8 ist2[8192] __attribute__((aligned(16))), k2[8192] __attribute__((aligned(16)));
extern char xm_code[], xm_loop[], xm_imm[], xm_call[], xm_end[];
__asm__(
    ".data\n.p2align 6\n_xm_code: .byte 0x0f,0x1f,0x00\n" // (the constant is on a multiple of four, so that it changes in one go)
    "_xm_loop: movl $0, %eax\n.set _xm_imm, . - 4\n movl %eax, (%rdi)\n movl (%rsi), %eax\n movl %eax, 4(%rdi)\n incq 8(%rdi)\n cmpl $0, 16(%rdi)\n je _xm_loop\n int3\n"
    ".p2align 5\n_xm_call: call _xm_loop\n_xm_end:\n.text\n");
extern void enter(Frame *f);
__asm__(
    ".text\n.globl _enter\n_enter:\n pushq %rbx\n pushq %rbp\n pushq %r12\n pushq %r13\n pushq %r14\n pushq %r15\n movq %rsp, %gs:16\n movq %rdi, %rsp\n testb $3, 144(%rsp)\n jz 1f\n swapgs\n"
    "1: popq %r15\n popq %r14\n popq %r13\n popq %r12\n popq %r11\n popq %r10\n popq %r9\n popq %r8\n popq %rdi\n popq %rsi\n popq %rbp\n popq %rdx\n popq %rcx\n popq %rbx\n popq %rax\n addq $16, %rsp\n iretq\n");
static void loop_on(int cpu, u32 ring) {
    static Frame frames[2];
    Frame *f = &frames[cpu];
    memset(f, 0, sizeof *f);
    f->rip = PCODE + (u64)(xm_call - xm_code);
    f->rdi = PCTL + (u64)cpu * sizeof(Ctl);
    f->rsi = PDATA;
    f->cs = ring ? 0x2B : 8;
    f->ss = ring ? 0x23 : 0x10;
    f->rsp = PCTL + 2048 + 512 * (u64)cpu;
    f->rflags = cpu ? 2 : 0x202;
    enter(f);
}
static void pge(void) {
    u64 v;
    __asm__ volatile("mov %%cr4, %0\n xor $0x80, %0\n mov %0, %%cr4\n xor $0x80, %0\n mov %0, %%cr4" : "=r"(v));
}
void trap_dispatch(Frame *f) {
    if (f->vector == 3) return_from_user();
    if (f->vector != 32) {
        kprintf("vector %d at %x cr2 %x\n", f->vector, f->rip, read_cr2());
        kexit(1);
    }
    came_at = f->rip;
    switch (mode_now) {
    case CODE_INVLPG: invlpg(PCODE); break;
    case DATA_INVLPG: invlpg(PDATA); break;
    case CODE_CR3:
    case DATA_CR3: write_cr3(root_); break;
    case CODE_GLOBAL: pge(); break;
    }
    apic_wr(0xB0, 0);
    acks++;
}
static bool wait_for(volatile u64 *what, u64 least) {
    for (u64 i = 0; i < 400000000ULL; i++) {
        if (*what >= least) return true;
    }
    return false;
}
void second(void) {
    while (!second_go) __asm__ volatile("pause");
    memcpy(gdt2, gdt, sizeof gdt2 < sizeof gdt ? sizeof gdt2 : sizeof gdt);
    u64 t = (u64)&tss2;
    gdt2[6] = ((t & 0xffff) << 16) | ((t >> 16 & 0xff) << 32) | (0x89ULL << 40) | ((t >> 24 & 0xff) << 56) | (sizeof tss2 - 1);
    gdt2[7] = t >> 32;
    tss2.rsp[0] = (u64)k2 + sizeof k2;
    tss2.ist[0] = (u64)ist2 + sizeof ist2;
    gdt_at.limit = sizeof gdt2 - 1;
    gdt_at.base = (u64)gdt2;
    __asm__ volatile("lgdt %0\n lidt %1" : : "m"(gdt_at), "m"(idt_at));
    __asm__ volatile("mov %0, %%ds\n mov %0, %%es\n mov %0, %%ss\n ltr %%cx" : : "r"(0x10), "c"(0x30));
    wrmsr(0xC0000101, (u64)&percpu2);
    wrmsr(0xC0000102, 0);
    write_cr3(root_);
    {
        u64 v;
        __asm__ volatile("mov %%cr4, %0\n or $0x80, %0\n mov %0, %%cr4" : "=r"(v));
    }
    wrmsr(0x1B, 0xFEE00000ULL | 1 << 11);
    apic_wr(0xF0, 0x1FF);
    u64 bad = 0;
    u32 r = 0;
    for (u32 ring = 0; ring <= 3; ring += 3)
        for (u32 mode = 0; mode < MODES; mode++) {
            while (phase != (ring | mode << 8 | 1u << 16));
            bool code = mode < DATA_INVLPG;
            u64 stale[2] = {0, 0}, own_stale = 0, c0 = ctl[0].count, at = 0;
            u32 side = 0;
            ctl[1].stop = 1;
            if (!wait_for(&ctl[0].count, c0 + 100)) {
                kprintf("the first processor doesn't run\n");
                kexit(1);
            }
            for (u32 n = 1; n <= ROUNDS; n++) {
                r++;
                if (mode == CODE_BYTES)
                    *(volatile u32 *)((char *)phys(code_pa[0]) + (xm_imm - xm_code)) = r;
                else if (code) {
                    side ^= 1;
                    *(volatile u32 *)((char *)phys(code_pa[side]) + (xm_imm - xm_code)) = r;
                    map4k(root_, PCODE, code_pa[side], P | U | (mode == CODE_GLOBAL ? G : 0));
                } else {
                    side ^= 1;
                    *(volatile u32 *)phys(data_pa[side]) = r;
                    map4k(root_, PDATA, data_pa[side], P | W | U | NX);
                }
                if (mode != CODE_BYTES) invlpg(code ? PCODE : PDATA);
                bool own = n & 1;
                if (own) {
                    loop_on(1, ring);
                    if ((code ? ctl[1].code : ctl[1].data) != r) own_stale++;
                }
                u64 a = acks;
                apic_wr(0x310, 0);
                apic_wr(0x300, 32);
                if (!wait_for(&acks, a + 1) || !wait_for(&ctl[0].count, ctl[0].count + 2)) {
                    kprintf("no answer in round %d\n", (u64)n);
                    kexit(1);
                }
                if ((code ? ctl[0].code : ctl[0].data) != r) {
                    stale[own]++;
                    at = came_at;
                }
            }
            if (side) {
                map4k(root_, code ? PCODE : PDATA, code ? code_pa[0] : data_pa[0], code ? P | U : P | W | U | NX);
                invlpg(code ? PCODE : PDATA);
            }
            mode_now = code ? CODE_GLOBAL : DATA_CR3;
            u64 a = acks;
            apic_wr(0x310, 0);
            apic_wr(0x300, 32);
            (void)wait_for(&acks, a + 1);
            kprintf("ring %d, %s: old after the interrupt in %d of %d rounds, %d of %d after running it itself; the changer's own %d",
                (u64)ring, names[mode], stale[0], (u64)ROUNDS / 2, stale[1], (u64)(ROUNDS + 1) / 2, own_stale);
            if (at) kprintf(" (last at %x)", at);
            kprintf("\n");
            bad += stale[0] + stale[1] + own_stale;
            phase = 0;
            __atomic_thread_fence(__ATOMIC_SEQ_CST);
            ctl[0].stop = 1;
        }
    kprintf("%s\n", bad ? "FAIL" : "PASS");
    verdict = bad ? 2 : 1;
    for (;;) __asm__ volatile("pause");
}
void kmain(u64 ram) {
    ram_size = ram;
    next_frame = 32ULL << 20;
    setup_tables();
    map4k(read_cr3() & ADDR, APIC_VA, 0xFEE00000ULL, P | W | NX);
    memcpy(kernel_pml4, phys(read_cr3() & ADDR), 4096);
    if (inl_(0xF5) != 2) {
        kprintf("needs two processors\n");
        kexit(1);
    }
    for (int i = 0; i < 2; i++) {
        code_pa[i] = frame_alloc();
        memcpy(phys(code_pa[i]), xm_code, (u64)(xm_end - xm_code));
        data_pa[i] = frame_alloc();
    }
    u64 ctl_pa = frame_alloc();
    ctl = phys(ctl_pa);
    root_ = new_space();
    switch_to(root_, 0, false);
    {
        u64 v;
        __asm__ volatile("mov %%cr4, %0\n or $0x80, %0\n mov %0, %%cr4" : "=r"(v));
    }
    map4k(root_, PCODE, code_pa[0], P | U);
    map4k(root_, PDATA, data_pa[0], P | W | U | NX);
    map4k(root_, PCTL, ctl_pa, P | W | U | NX);
    set_gate(3, isr3, 3, 1);
    set_gate(32, isr32, 0, 1);
    set_gate(14, isr14, 0, 1);
    set_gate(13, isr13, 0, 1);
    set_gate(6, isr6, 0, 1);
    idt_at.limit = sizeof idt - 1;
    idt_at.base = (u64)idt;
    wrmsr(0x1B, 0xFEE00000ULL | 1 << 11 | 1 << 8);
    apic_wr(0xF0, 0x1FF);
    second_go = 1;
    for (u32 ring = 0; ring <= 3; ring += 3)
        for (u32 mode = 0; mode < MODES; mode++) {
            while (phase);
            mode_now = mode;
            ctl[0].stop = 0;
            phase = ring | mode << 8 | 1u << 16;
            loop_on(0, ring);
        }
    while (!verdict);
    kexit(verdict - 1);
}
