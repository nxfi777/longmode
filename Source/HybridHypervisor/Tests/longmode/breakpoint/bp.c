// What a debugger does: put int3 on the jump after a compare, look at the frame, put the byte back, go on from there.
#define kmain project_main
#define trap_dispatch project_trap
#include "kernel.c"
#undef kmain
#undef trap_dispatch
static u64 root, pa;
static volatile u64 seen, at_flags;
static u8 old;
#define VA 0x20000000ULL
void trap_dispatch(Frame *f) {
    if (f->vector == 3 && f->rip - 1 == VA + 9) {
        seen++;
        at_flags = f->rflags;
        ((u8 *)phys(pa))[9] = old;
        f->rip--;
        return;
    } // (no flags touched; the jump runs with what the frame says)
    if (f->vector == 3) {
        user_exit_status = f->rax;
        return_from_user();
    }
    project_trap(f);
}
extern u64 go(u64 rip, u64 rsp, u64 a, u64 b);
__asm__(
    ".globl _go\n_go:\n pushq %rbx\n pushq %rbp\n pushq %r12\n pushq %r13\n pushq %r14\n pushq %r15\n movq %rsp, %gs:16\n pushq $0x23\n pushq %rsi\n pushq $2\n pushq $0x2B\n pushq %rdi\n movq %rdx, %rdi\n movq %rcx, %rsi\n swapgs\n iretq\n");
void kmain(u64 ram) {
    ram_size = ram;
    next_frame = 32ULL << 20;
    setup_tables();
    memcpy(kernel_pml4, phys(read_cr3() & ADDR), 4096);
    root = new_space();
    switch_to(root, 0, false);
    pa = frame_alloc();
    map4k(root, VA, pa, P | U);
    // xor %eax,%eax (31 C0); nop; cmp %rsi,%rdi (48 39 F7); nop; nop; nop; je +5 (74 05); mov $1,%eax; int3; ...
    static const u8 code[] = {0x31, 0xC0, 0x90, 0x48, 0x39, 0xF7, 0x90, 0x90, 0x90, 0x74, 0x05, 0xB8, 1, 0, 0, 0, 0x31, 0xC9, 0xCC};
    u32 wrong = 0, flags = 0, n = 0;
    for (u32 cc = 0; cc < 16; cc++)
        for (u64 a = 0; a < 6; a++)
            for (u64 b = 0; b < 6; b++) {
                static const u64 v[] = {0, 1, 5, 0x7FFFFFFFFFFFFFFF, 0x8000000000000000ULL, ~0ULL};
                u8 *p = (u8 *)phys(pa);
                memcpy(p, code, sizeof code);
                p[9] = (u8)(0x70 | cc);
                go(VA, USTACK_TOP - 64, v[a], v[b]);
                u64 want = user_exit_status; // without a breakpoint
                old = p[9];
                p[9] = 0xCC;
                seen = 0;
                go(VA, USTACK_TOP - 64, v[a], v[b]);
                u64 got = user_exit_status;
                u64 r = v[a] - v[b],
                    f = (v[a] < v[b]) | (r ? 0 : 64) | (r >> 63 ? 128 : 0) | (((v[a] ^ v[b]) & (v[a] ^ r)) >> 63 ? 2048 : 0);
                n++;
                if (got != want) wrong++;
                if ((at_flags & 0x8C1) != f) flags++;
                if (seen != 1) {
                    kprintf("breakpoint seen %d times\n", seen);
                    kexit(3);
                }
            }
    kprintf("%s: %d breakpoints on a conditional jump: the jump went the wrong way %d times, the debugger saw wrong flags %d times\n",
        wrong || flags ? "FAIL" : "PASS", (u64)n, (u64)wrong, (u64)flags);
    kexit(wrong || flags);
}
