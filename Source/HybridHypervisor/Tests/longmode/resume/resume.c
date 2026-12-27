// Is code that an interrupt or a page fault breaks into, and that goes on in the middle of its translation, the same as if nothing had
// happened? And does it notice when the handler changed something? On the project's test kernel. Every tick wipes the vector registers, the
// flags and the scratch registers on its way.
#define kmain project_main
#define trap_dispatch project_trap
#include "kernel.c"
#undef kmain
#undef trap_dispatch
#define PCODE 0x20000000ULL
#define PDATA 0x30000000ULL
#define CASE_PAGES 4
extern char progs[], progs_end[], cases[], cases_end[];
extern u64 prog_at[];
static u64 *data; // the programs' data page, through the physmap
static u64 data_pa, stack_pa, hits[32], tick_rip[64];
static volatile int test_case;
static u64 code_pa;

// What the handler does in the hand-written cases. rel: how far into the case the interrupted code was.
extern char c_slot[], c_slot_from[], c_slot_to[], c_slots[], c_slots_from[], c_slots_to[], c_reg[], c_reg_from[], c_reg_to[], c_code[],
    c_code_from[], c_code_to[], c_map[], c_map_from[], c_map_to[], c_xmm[], c_xmm_from[], c_xmm_to[], c_flag[], c_flag_from[], c_flag_to[],
    c_rbp[], c_rbp_from[], c_rbp_to[], c_const[], c_const_from[], c_const_to[], c_byte[], c_byte_from[], c_byte_to[], c_addr[],
    c_addr_from[], c_addr_to[], c_page[], c_page_from[], c_page_to[], c_ymm[], c_ymm_from[], c_ymm_to[], c_ymmrun[], c_ymmrun_from[],
    c_ymmrun_to[], c_x87[], c_x87_from[], c_x87_to[], c_mmx[], c_mmx_from[], c_mmx_to[], c_dead1[], c_dead1_from[], c_dead1_to[], c_dead2[],
    c_dead2_from[], c_dead2_to[], c_dead3[], c_dead3_from[], c_dead3_to[], c_dead4[], c_dead4_from[], c_dead4_to[], c_dead5[],
    c_dead5_from[], c_dead5_to[], c_dead6[], c_dead6_from[], c_dead6_to[], c_dead7[], c_dead7_from[], c_dead7_to[], c_dead8[],
    c_dead8_from[], c_dead8_to[], c_dead9[], c_dead9_from[], c_dead9_to[], c_push[], c_push_from[], c_push_to[], c_load[], c_load_from[],
    c_load_to[], c_code_imm[], c_push_at[];
static u64 twice, again; // interrupts at the same place as the last one, and elsewhere in the same turn of the loop
#ifndef FAST
#define FAST 0 // 1: the engine may leave flags nobody reads out of a frame (how the app runs it)
#endif
static volatile u64 zone_from, zone_to, bad_frames;
static u64 bad_frame, flag_mask, bad_at, good_at; // the last two: how far after zone_from
static bool two;                                  // processors: the second one sends the interrupts, and makes changes when asked
static volatile u32 second_go, second_storm;
static volatile u64 job; // for the second: the value to put into the code
static u64 at(void *sym) { return PCODE + (u64)((char *)sym - cases); }
static bool there(u64 rip) { return rip > zone_from && rip <= zone_to; }
static u64 *user_word(u64 va) {
    u64 *e = pte_slot(current_root, va, false);
    return (u64 *)((char *)phys(*e & ADDR) + (va & 0xfff));
}
static u64 seen_xmm[4];
u8 vec_save[32 * 16] __attribute__((aligned(32)));
bool have_avx;
static u64 step = 1;
static void change_code(u32 v) { memcpy((char *)phys(code_pa) + (c_code_imm - cases) + 2, &v, 4); }

void my_trap(Frame *f) {
    if (f->vector == 32) {
        ticks++;
        if (two) apic_wr(0xB0, 0);
        tick_rip[f->rip & 63]++;
        {
            static u64 last_rip, last_rcx;
            if (f->rip == last_rip && f->rcx == last_rcx)
                twice++;
            else if (f->rcx == last_rcx)
                again++;
            last_rip = f->rip;
            last_rcx = f->rcx;
        }
        step = step * 6364136223846793005ULL + 1442695040888963407ULL;
        if (!test_case || !there(f->rip)) return;
        switch (test_case) {
        case 1:
            *user_word(f->rsp + 8) = step;
            data[0] = step;
            break; // a stack slot that the block knows is in a register
        case 2:
            f->r12 = step;
            data[0] = step;
            break; // a register
        case 3:
            change_code((u32)step);
            data[0] = (u32)step;
            break; // the code that comes next
        case 12:   // the same by the other processor
            if (!two) return;
            {
                static u32 every;
                if (++every & 3) return;
            } // (at each interrupt, and the program would hardly get anywhere)
            job = (u32)step | 1ULL << 32;
            while (job) __asm__ volatile("pause");
            data[0] = (u32)step;
            break;
        case 4: { // the page the code is on: the other copy has another constant
            static int which;
            which ^= 1;
            u64 page = (u64)(c_map - cases) & ~0xfffULL;
            map4k(current_root, PCODE + page, code_pa + page + (which ? 4096 * CASE_PAGES : 0), P | U);
            invlpg(PCODE + page);
            data[0] = which ? 0x22222222 : 0x11111111;
            break;
        }
        case 5:
            memcpy(vec_save + (have_avx ? 32 : 16) * 9, &step, 8);
            data[0] = step;
            break; // a vector register
        case 6:
            f->rflags ^= 1;
            data[0] = f->rflags & 1;
            break; // a flag
        case 7:
            *user_word(f->rbp - 16) = step;
            data[0] = step;
            break; // a slot below rbp
        case 10:
            f->rdx = 1;
            data[0] = 0x1000003E8ULL / 7;
            break; // a register known to be 0
        case 14:
            f->r12 = step;
            data[0] = (u8)step;
            break; // a register known to be a byte
        case 11:
            memcpy(vec_save + 32 * 9 + 16, &step, 8);
            data[0] = step;
            break; // the upper half of a vector register
        case 15:
        case 9: break; // nothing
        case 16: {
            u64 v = step >> 2, old;
            __asm__ volatile("fistpq %0\n fildq %1" : "=m"(old) : "m"(v));
            data[0] = v;
            break;
        } // the x87 stack
        case 17:
            __asm__ volatile("movq %0, %%mm3" : : "r"(step));
            data[0] = step;
            break; // an MMX register
        case 13:
            if ((f->rflags ^ data[3]) & flag_mask) {
                bad_frames++;
                bad_frame = f->rflags;
                bad_at |= 1ULL << ((f->rip - zone_from) & 63);
            } else
                good_at |= 1ULL << ((f->rip - zone_from) & 63);
            break; // flags nobody reads
        }
        hits[test_case]++;
        return;
    }
    if (f->vector == 14 && test_case) {
        u64 va = read_cr2() & ~0xfffULL, *e = pte_slot(current_root, va, true);
        if (test_case == 8 &&
            f->rip == at(c_push_at)) { // push from memory, where the stack page is missing: the handler changes what is pushed, too
            step += 0x123456789;
            data[1] = step;
            data[0] = step;
            hits[8]++;
            *e |= P;
            return;
        }
        if (*e && !(*e & P)) {
            *e |= P;
            hits[9]++;
            return;
        }
    }
    project_trap(f);
}
// Around it: keep the vector registers in vec_save, and make sure nothing that isn't put back could go unnoticed.
__asm__(".text\n.globl _trap_dispatch\n_trap_dispatch:\n"
        "cmpb $0, _have_avx(%rip)\n je 1f\n"
#define V(i, o) "vmovdqu %ymm" #i ", _vec_save+" #o "(%rip)\n"
    V(0, 0) V(1, 32) V(2, 64) V(3, 96) V(4, 128) V(5, 160) V(6, 192) V(7, 224) V(8, 256) V(9, 288) V(10, 320) V(11, 352) V(12, 384)
        V(13, 416) V(14, 448) V(15, 480)
#undef V
#define V(i) "vpcmpeqd %xmm" #i ", %xmm" #i ", %xmm" #i "\n vinsertf128 $1, %xmm" #i ", %ymm" #i ", %ymm" #i "\n"
            V(0) V(1) V(2) V(3) V(4) V(5) V(6) V(7) V(8) V(9) V(10) V(11) V(12) V(13) V(14) V(15)
#undef V
                "subq $8, %rsp\n call _my_trap\n addq $8, %rsp\n"
#define V(i, o) "vmovdqu _vec_save+" #o "(%rip), %ymm" #i "\n"
    V(0, 0) V(1, 32) V(2, 64) V(3, 96) V(4, 128) V(5, 160) V(6, 192) V(7, 224) V(8, 256) V(9, 288) V(10, 320) V(11, 352) V(12, 384)
        V(13, 416) V(14, 448) V(15, 480)
#undef V
            "ret\n1:\n"
#define V(i, o) "movdqu %xmm" #i ", _vec_save+" #o "(%rip)\n"
    V(0, 0) V(1, 16) V(2, 32) V(3, 48) V(4, 64) V(5, 80) V(6, 96) V(7, 112) V(8, 128) V(9, 144) V(10, 160) V(11, 176) V(12, 192) V(13, 208)
        V(14, 224) V(15, 240)
#undef V
#define V(i) "pcmpeqd %xmm" #i ", %xmm" #i "\n"
            V(0) V(1) V(2) V(3) V(4) V(5) V(6) V(7) V(8) V(9) V(10) V(11) V(12) V(13) V(14) V(15)
#undef V
                "subq $8, %rsp\n call _my_trap\n addq $8, %rsp\n"
#define V(i, o) "movdqu _vec_save+" #o "(%rip), %xmm" #i "\n"
    V(0, 0) V(1, 16) V(2, 32) V(3, 48) V(4, 64) V(5, 80) V(6, 96) V(7, 112) V(8, 128) V(9, 144) V(10, 160) V(11, 176) V(12, 192) V(13, 208)
        V(14, 224) V(15, 240) "ret\n");
__asm__(
    ".globl _go\n_go:\n pushq %rbx\n pushq %rbp\n pushq %r12\n pushq %r13\n pushq %r14\n pushq %r15\n movq %rsp, %gs:16\n"
    "movq %rdi, %rax\n movq %rsi, %r15\n movl $0x10, %r9d\n movl $0x23, %r10d\n testl %r8d, %r8d\n cmovneq %r10, %r9\n pushq %r9\n pushq %rdx\n pushq %rcx\n"
    "movl $0x08, %r9d\n movl $0x2B, %r10d\n testl %r8d, %r8d\n cmovneq %r10, %r9\n pushq %r9\n pushq %rax\n swapgs\n iretq\n");
extern u64 go(u64 rip, u64 r15, u64 rsp, u64 flags, u32 ring); // flags: 2 without interrupts, 0x202 with them
static struct {
    u16 limit;
    u64 base;
} __attribute__((packed)) gdt_at, idt_at;
static u64 hash_out(void) {
    u64 h = 0;
    for (int i = 0x900 / 8; i < 0xD00 / 8; i++) h = (h ^ data[i]) * 0x9E3779B97F4A7C15ULL, h ^= h >> 31;
    return h;
}
static void fill(u64 seed, u64 times) {
    for (int i = 0; i < 512; i++) seed = seed * 6364136223846793005ULL + 1442695040888963407ULL, data[i] = seed ^ seed >> 29;
    data[0x800 / 8] = times;
}
// The second processor. Interrupts the first one all the time, at uneven distances.
void second(void) {
    while (!second_go) __asm__ volatile("pause");
    __asm__ volatile("lgdt %0\n lidt %1" : : "m"(gdt_at), "m"(idt_at));
    wrmsr(0x1B, 0xFEE00000ULL | 1 << 11);
    apic_wr(0xF0, 0x1FF);
    u64 seed = 1;
    for (;;) {
        if (job) {
            change_code((u32)job);
            __atomic_store_n(&job, 0, __ATOMIC_SEQ_CST);
        }
        if (second_storm) {
            apic_wr(0x310, 0);
            apic_wr(0x300, 32);
        }
        seed = seed * 6364136223846793005ULL + 1442695040888963407ULL;
        for (u32 i = (u32)(seed >> 40) & 1023; i; i--) __asm__ volatile("pause");
    }
}
void kmain(u64 ram) {
    ram_size = ram;
    next_frame = 32ULL << 20;
    setup_tables();
    map4k(read_cr3() & ADDR, APIC_VA, 0xFEE00000ULL, P | W | NX);
    memcpy(kernel_pml4, phys(read_cr3() & ADDR), 4096);
    two = inl_(0xF5) == 2;
    if (two) {
        gdt_at.limit = sizeof gdt - 1;
        gdt_at.base = (u64)gdt;
        idt_at.limit = sizeof idt - 1;
        idt_at.base = (u64)idt;
        wrmsr(0x1B, 0xFEE00000ULL | 1 << 11 | 1 << 8);
        apic_wr(0xF0, 0x1FF);
        second_go = 1;
    }
    u64 root = new_space();
    if (AVX) { // (engine-run with ENGINE_TZCNT=1; its cpuid doesn't mention it)
        __asm__ volatile(
            "mov %%cr4, %%rax\n or $0x40600, %%rax\n mov %%rax, %%cr4\n xor %%ecx, %%ecx\n xor %%edx, %%edx\n mov $7, %%eax\n xsetbv"
            :
            :
            : "rax", "rcx", "rdx");
        have_avx = true;
    } else
        __asm__ volatile("mov %%cr4, %%rax\n or $0x600, %%rax\n mov %%rax, %%cr4" : : : "rax");
    switch_to(root, 0, false);
    data_pa = frame_alloc();
    data = phys(data_pa);
    map4k(root, PDATA, data_pa, P | W | U | NX);
    u64 size = (u64)(progs_end - progs), n = 0;
    for (u64 o = 0; o < size; o += 4096) {
        u64 f = frame_alloc();
        memcpy(phys(f), progs + o, 4096);
        map4k(root, PCODE + 0x100000 + o, f, P | U);
    }
    if (two)
        second_storm = 1;
    else
        outl(0xF0, TICK);
    // The random programs: what they compute alone and with a tick every TICK microseconds.
    for (u32 ring = 0; ring <= 3; ring += 3) {
        u64 with = 0, bad = 0;
        for (int round = 0; round < ROUNDS; round++)
            for (n = 0; prog_at[n] != ~0ULL; n++) {
                u64 rip = PCODE + 0x100000 + prog_at[n], times = LOOPS;
                fill(n * 77 + (u64)round, times);
                go(rip, PDATA, USTACK_TOP - 64, 2, ring);
                u64 want = hash_out(), t0 = ticks;
                for (int again = 0; again < 3; again++) {
                    fill(n * 77 + (u64)round, times);
                    go(rip, PDATA, USTACK_TOP - 64, 0x202, ring);
                    u64 got = hash_out();
                    if (got != want && bad++ < 5) kprintf("FAIL program %d in ring %d: %x instead of %x\n", n, ring, got, want);
                }
                with += ticks - t0;
            }
        fails += (u32)bad;
        kprintf(
            "%s random programs in ring %d: %d of them, %d ticks came in between, %d wrong\n", bad ? "FAIL" : "PASS", ring, n, with, bad);
    }
    // The ones written by hand, whose handler changes something under them.
    if ((u64)(cases_end - cases) > 4096 * CASE_PAGES || ((u64)(c_map - cases) ^ (u64)(c_map_to - cases)) >> 12) {
        kprintf("FAIL the cases don't fit\n");
        kexit(4);
    }
    code_pa = frame_alloc();
    for (int i = 1; i < 2 * CASE_PAGES; i++) (void)frame_alloc();
    memcpy(phys(code_pa), cases, 4096 * CASE_PAGES);
    memcpy(phys(code_pa + 4096 * CASE_PAGES), cases, 4096 * CASE_PAGES);
    {
        u32 v = 0x22222222;
        memcpy((char *)phys(code_pa + 4096 * CASE_PAGES) + (c_map_to - cases) + 2, &v, 4);
    }
    static const struct {
        const char *name;
        void *fn, *from, *to;
        int which;
    } list[] = {{"stack slot", c_slot, c_slot_from, c_slot_to, 1}, {"one of two stack slots", c_slots, c_slots_from, c_slots_to, 1},
        {"register", c_reg, c_reg_from, c_reg_to, 2}, {"code ahead", c_code, c_code_from, c_code_to, 3},
        {"code ahead, by the other processor", c_code, c_code_from, c_code_to, 12},
        {"code page mapped elsewhere", c_map, c_map_from, c_map_to, 4}, {"vector register", c_xmm, c_xmm_from, c_xmm_to, 5},
        {"carry flag", c_flag, c_flag_from, c_flag_to, 6}, {"slot below rbp", c_rbp, c_rbp_from, c_rbp_to, 7},
        {"register known to be 0", c_const, c_const_from, c_const_to, 10},
        {"register known to be a byte", c_byte, c_byte_from, c_byte_to, 14}, {"address with an index", c_addr, c_addr_from, c_addr_to, 15},
        {"fixed address", c_page, c_page_from, c_page_to, 15}, {"upper half of a vector register", c_ymm, c_ymm_from, c_ymm_to, 11},
        {"upper halves in use", c_ymmrun, c_ymmrun_from, c_ymmrun_to, 15}, {"x87 stack", c_x87, c_x87_from, c_x87_to, 16},
        {"MMX register", c_mmx, c_mmx_from, c_mmx_to, 17}, {"unread flags 1", c_dead1, c_dead1_from, c_dead1_to, 13},
        {"unread flags 2", c_dead2, c_dead2_from, c_dead2_to, 13}, {"unread flags 3", c_dead3, c_dead3_from, c_dead3_to, 13},
        {"unread flags 4", c_dead4, c_dead4_from, c_dead4_to, 13}, {"unread flags 5", c_dead5, c_dead5_from, c_dead5_to, 13},
        {"unread flags 6", c_dead6, c_dead6_from, c_dead6_to, 13}, {"unread flags 7", c_dead7, c_dead7_from, c_dead7_to, 13},
        {"unread flags 8", c_dead8, c_dead8_from, c_dead8_to, 13}, {"unread flags 9", c_dead9, c_dead9_from, c_dead9_to, 13},
        {"push from memory", c_push, c_push_from, c_push_to, 8}, {"load from a missing page", c_load, c_load_from, c_load_to, 9}};
    for (u32 ring = 0; ring <= 3; ring += 3)
        for (unsigned i = 0; i < sizeof list / sizeof *list; i++) {
            if ((list[i].which == 8 && !ring) || ((list[i].fn == (void *)c_ymm || list[i].fn == (void *)c_ymmrun) && !have_avx) ||
                (list[i].which == 12 && !two))
                continue; // (a missing stack page in ring 0 leaves no place for the fault's own frame)
            fill(i, 0);
            hits[list[i].which] = 0;
            for (u64 o = 0; o < 4096 * CASE_PAGES; o += 4096)
                map4k(root, PCODE + o, code_pa + o, P | U),
                    invlpg(PCODE + o); // (the case that moves the page can have left the other copy there)
            data[0] = data[1] = 0;
            zone_from = at(list[i].from);
            zone_to = at(list[i].to);
            bad_frames = bad_at = good_at = 0;
            flag_mask =
                FAST ? 0
                     : 0x8D5 & ~(list[i].fn == (void *)c_dead4 || list[i].fn == (void *)c_dead8 ? 0x10ULL
                                                                                                : 0); // AF is undefined after and, test
            test_case = list[i].which;
            bool missing = list[i].which == 8 || list[i].which == 9;
            u64 times = missing ? 20000 : TIMES;
            data[0x800 / 8] = times;
            u64 t0 = ticks;
            u64 r = 0;
            if (missing) // the page is gone each time
                for (u64 k = 0; k < times && !r; k++) {
                    u64 va = test_case == 8 ? USTACK_TOP - 3 * 4096 : PDATA + 0x5000;
                    u64 *e = pte_slot(root, va, true);
                    if (!*e) *e = frame_alloc() | P | W | U | NX;
                    *e &= ~P;
                    invlpg(va);
                    data[2] = k;
                    phys(*e & ADDR)[1] = k * 3;
                    data[1] = k * 7;
                    data[0] = k * 7;
                    data[0x800 / 8] = 1;
                    go(at(list[i].fn), PDATA, test_case == 8 ? USTACK_TOP - 2 * 4096 : USTACK_TOP - 64, 0x202, ring);
                    r = user_exit_status;
                }
            else // until enough interrupts have come in the right place, but not for ever: the host may not be running whatever sends them
                for (u64 start = rdtsc(); hits[list[i].which] < HITS && rdtsc() - start < 3000000000ULL && !r;) {
                    data[0x800 / 8] = times;
                    go(at(list[i].fn), PDATA, USTACK_TOP - 64, 0x202, ring);
                    r = user_exit_status;
                }
            test_case = 0;
            if (bad_frames) {
                r = 2;
                kprintf("  %d frames with wrong flags, the last %x instead of %x; wrong at bytes %x, right at %x\n", bad_frames,
                    bad_frame & flag_mask, data[3] & flag_mask, bad_at, good_at);
            }
            if (r) fails++;
            kprintf("%s %s in ring %d: status %x, %d ticks, %d in the right place\n",
                r                     ? "FAIL"
                : hits[list[i].which] ? "PASS"
                                      : "INCONCLUSIVE",
                list[i].name, ring, r, ticks - t0, hits[list[i].which]);
        }
    kprintf("%d interrupts, %d right after the one before, %d more in the same turn of the loop\n", ticks, twice, again);
    kprintf("done, %d failures\n", (u64)fails);
    kexit(fails ? 1 : 0);
}
