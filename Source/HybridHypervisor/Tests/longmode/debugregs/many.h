// Several processors (CPUS of them), each with a copy of the whole test, on the same code at the same time: what one has in its debug
// registers must not show on another, and must hold for itself whatever the others do. MANY=1: ring 3 runs in an address space of its own
// on each, with the code in the same frames. MANY=2: in one for all of them, as the threads of a program do, with data and a stack at other
// addresses for each.
//
// The test's variables are each processor's own because its page tables have pages of its own where the image has __DATA. In the address
// space for all it wouldn't find them. So what is needed to get from there back into its own (descriptors, stacks) is used through the map
// of all memory, which is the same everywhere.
#ifndef CPUS
#define CPUS 4
#endif
#define MEET (15ULL << 20)                                         // the few words they share
#define STACK_OF(id) ((16ULL << 20) + ((id) + 1ULL) * (256 << 10)) // the end of a processor's stack; its interrupts' is 128 KB below
#define OWN(id) ((64ULL + 32 * (id)) << 20)
#define IMAGE_DATA 0xFFFF800000C00000ULL
typedef struct {
    u32 in, turn, stop, lock, bad, faults;
    u64 boot, space, code[2], steps, code_stops, data_stops, ticks;
    volatile u32 stepping, laps;
    u64 late, flag;
} Meet;
static inline Meet *meet(void) { return (Meet *)phys(MEET); }
static u32 cpu;
static u64 area[8] __attribute__((
    aligned(64))); // through gs: 0 stack for syscalls, 1 the user's, 2 where go left off, 3 the own space, 4 the one ring 3 runs in
static void poke_others(void) { apic_wr(0x300, 3 << 18 | 1 << 14 | 32); }
static void together(void) { // till all of them are here
    Meet *m = meet();
    u32 t = __atomic_load_n(&m->turn, __ATOMIC_ACQUIRE);
    if (__atomic_add_fetch(&m->in, 1, __ATOMIC_SEQ_CST) == CPUS) {
        m->in = 0;
        __atomic_store_n(&m->turn, t + 1, __ATOMIC_SEQ_CST);
    } else
        while (__atomic_load_n(&m->turn, __ATOMIC_ACQUIRE) == t) __asm__ volatile("pause");
}
static void only_me(bool on) {
    Meet *m = meet();
    if (on)
        while (__atomic_exchange_n(&m->lock, 1, __ATOMIC_ACQUIRE)) __asm__ volatile("pause");
    else
        __atomic_store_n(&m->lock, 0, __ATOMIC_RELEASE);
}
static u64 alias(const void *p) {
    u64 a = (u64)p;
    return (u64)phys((*pte_slot(read_cr3() & ADDR, a, false) & ADDR) | (a & 0xFFF));
}

// On the way in, with the image's own page tables: nothing in __DATA may be written yet.
u64 many_world(u64 ram, u64 id) {
    u64 at = OWN(id), boot = read_cr3() & ADDR, root = at;
    (void)ram;
    at += 4096;
    memcpy(phys(root), phys(boot), 4096);
    meet()->boot = boot;
    u64 *e = phys(root) + (IMAGE_DATA >> 39 & 511), pdpt = at;
    at += 4096;
    memcpy(phys(pdpt), phys(*e & ADDR), 4096);
    *e = pdpt | 3;
    e = phys(pdpt) + (IMAGE_DATA >> 30 & 511);
    u64 pd = at;
    at += 4096;
    memcpy(phys(pd), phys(*e & ADDR), 4096);
    *e = pd | 3;
    for (u64 i = IMAGE_DATA >> 21 & 511; i < 512 && (phys(pd)[i] & 1); i++) {
        u64 pt = at;
        at += 4096;
        memcpy(phys(pt), phys(phys(pd)[i] & ADDR), 4096);
        phys(pd)[i] = pt | 3;
        for (u32 k = 0; k < 512; k++)
            if (phys(pt)[k] & 1) {
                memcpy(phys(at), phys(phys(pt)[k] & ADDR), 4096);
                phys(pt)[k] = at | 3;
                at += 4096;
            }
    }
    if (at > OWN(id) + (8 << 20)) kexit(91);
    return root;
}
__asm__(
    ".text\n.globl _kstart\n_kstart:\n movq %rsi, %rcx\n incq %rcx\n shlq $18, %rcx\n movabsq $0xFFFF880001000000, %rsp\n addq %rcx, %rsp\n pushq %rdi\n pushq %rsi\n call _many_world\n movq %rax, %cr3\n popq %rsi\n popq %rdi\n call _kmain\n1: hlt\n jmp 1b\n"
    // From ring 3 into the own space, and back
    ".globl _trap_dispatch\n_trap_dispatch:\n testb $3, 144(%rdi)\n jz _trap_in_c\n movq %gs:24, %rax\n cmpq %rax, %gs:32\n je _trap_in_c\n movq %rax, %cr3\n subq $8, %rsp\n call _trap_in_c\n addq $8, %rsp\n movq %gs:32, %rax\n movq %rax, %cr3\n ret\n");
static void start_others(void) { // on QEMU: engine-run starts all of them by itself. start.s has their first instructions at 0x100200
    outb(0x21, 0xFF);
    outb(0xA1, 0xFF); // the firmware has left the timer on
    volatile u32 *apic = (volatile u32 *)APIC_VA;
    memcpy(phys(0x8000), phys(0x100200), 0x200);
    for (int i = 0; i < 3; i++) {
        apic[0x310 / 4] = 0;
        apic[0x300 / 4] = i ? 0xC4608 : 0xC4500;
        u64 t = rdtsc();
        while (rdtsc() - t < 40000000) __asm__ volatile("pause");
    }
}
// After the usual descriptors and before anything uses them.
static void many_descriptors(u64 *table, u32 bytes) {
    u64 t = alias(&tss);
    struct {
        u16 limit;
        u64 base;
    } __attribute__((packed)) d = {(u16)(bytes - 1), alias(table)};
    table[6] = ((t & 0xffff) << 16) | ((t >> 16 & 0xff) << 32) | (0x89ULL << 40) | ((t >> 24 & 0xff) << 56) | (sizeof tss - 1);
    table[7] = t >> 32;
    __asm__ volatile("lgdt %0" : : "m"(d));
    __asm__ volatile("ltr %%ax" : : "a"(0x30));
    d.limit = sizeof idt - 1;
    d.base = alias(idt);
    __asm__ volatile("lidt %0" : : "m"(d));
    area[0] = tss.rsp[0] = (u64)phys(STACK_OF(cpu) - (128 << 10));
    wrmsr(0xC0000101, alias(area));
    *pte_slot(read_cr3() & ADDR, APIC_VA, true) = 0xFEE00000ULL | P | W | NX;
    wrmsr(0x1B, 0xFEE00000ULL | 1 << 11 | (cpu ? 0 : 1 << 8));
    apic_wr(0xF0, 0x1FF);
}
