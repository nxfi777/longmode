// The Hyper-V call with which Windows' boot loader asks what memory is still zero, from a small 64-bit guest on QEMU itself: no page that
// was written may be in the answer, every page in it has to read as zero, and the ranges must be memory and not overlap. Also the wrong
// ways to ask. The first 8 GB are mapped one to one (start.s).
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned u32;
typedef unsigned long long u64;
#define MB (1ull << 20)
#define G4 (4ull << 30)
static void outb(u16 p, u8 v) { __asm__ volatile("outb %0, %1" : : "a"(v), "Nd"(p)); }
static u8 cmos(u8 i) {
    u8 v;
    outb(0x70, i);
    __asm__ volatile("inb %1, %0" : "=a"(v) : "Nd"((u16)0x71));
    return v;
}
static void puts_(const char *s) {
    while (*s) outb(0xE9, (u8)*s++);
}
static void num(u64 v) {
    char b[24];
    int i = 23;
    b[i] = 0;
    do b[--i] = (char)('0' + v % 10);
    while (v /= 10);
    puts_(b + i);
}
static void quit(u32 code) {
    __asm__ volatile("outl %0, %1" : : "a"(code), "Nd"((u16)0xF4));
    for (;;) __asm__("hlt");
}
static u64 hv(u64 ctrl, u64 out) {
    register u64 r8 __asm__("r8") = out;
    u64 a;
    __asm__ volatile("vmcall" : "=a"(a) : "c"(ctrl), "d"(0ull), "r"(r8) : "memory");
    return a;
}
static void cpuid(u32 l, u32 *r) { __asm__ volatile("cpuid" : "=a"(r[0]), "=b"(r[1]), "=c"(r[2]), "=d"(r[3]) : "a"(l), "c"(0)); }
static void wrmsr(u32 m, u64 v) { __asm__ volatile("wrmsr" : : "c"(m), "a"((u32)v), "d"((u32)(v >> 32))); }
static u64 answer[512] __attribute__((aligned(4096)));
static u8 callpage[4096] __attribute__((aligned(4096)));
#define HIGH 0xFFFFF80000000000ull // the same memory once more, where Windows' kernel lives
static u64 through(u64 at, u64 ctrl, u64 out) {
    register u64 r8 __asm__("r8") = out;
    u64 a;
    __asm__ volatile("call *%1" : "=a"(a) : "r"(at), "c"(ctrl), "d"(0ull), "r"(r8) : "memory", "r9", "r10", "r11");
    return a;
}
extern u8 back[] __asm__("_back");
static u8 touched[1 << 18]; // a bit per page below 8 GB
static u64 top, upper;      // the end of the memory below 4 GB, and bytes above
static u32 bad;
static void touch(u64 a) {
    *(volatile u64 *)a = a | 1;
    touched[a >> 15] |= (u8)(1u << (a >> 12 & 7));
}
static int was(u64 page) { return touched[page >> 3] >> (page & 7) & 1; }
static void check(const char *what, int expect_many, int all) { // all: read every page of the answer, which makes the host supply them
    for (int i = 0; i < 512; i++) answer[i] = ~0ull;
    u64 r = hv(0x8002, (u64)answer), n = answer[0], mb = 0, wrong = 0, notzero = 0, above = 0, outside = 0, over = 0, most = 0,
        dirty_tail = 0;
    if (r || n > 255) {
        puts_("FAIL ");
        puts_(what);
        puts_(": status ");
        num(r);
        puts_("\n");
        bad++;
        return;
    }
    for (u64 i = 1 + 2 * n; i < 512; i++) dirty_tail += answer[i] != 0;
    static u64 list[512];
    for (int i = 0; i < 512; i++) list[i] = answer[i];
    for (u64 i = 0; i < n; i++) {
        u64 p = list[1 + 2 * i], c = list[2 + 2 * i];
        for (u64 k = 0; k < i; k++)
            if (p < list[1 + 2 * k] + list[2 + 2 * k] && list[1 + 2 * k] < p + c) over++;
        mb += c >> 8;
        if (c > most) most = c;
        if (p << 12 >= G4) {
            above++;
            if ((p + c) << 12 > G4 + upper || !c) {
                outside++;
                continue;
            }
        } else if (p < 256 || (p + c) << 12 > top || !c) {
            outside++;
            continue;
        }
        for (u64 q = p; q < p + c; q++) {
            if (was(q)) wrong++;
            if (!all && q != p && q != p + c - 1 && q != p + c / 2) continue;
            const u64 *w = (const u64 *)(q << 12);
            u64 any = 0;
            for (int k = 0; k < 512; k += 8) any |= w[k] | w[k + 7];
            if (any) notzero++;
        }
    }
    int ok = !wrong && !notzero && !outside && !over && !dirty_tail && (expect_many ? n == 255 : n && n <= 255);
    puts_(ok ? "PASS " : (bad++, "FAIL "));
    puts_(what);
    puts_(": ");
    num(n);
    puts_(" ranges, ");
    num(mb);
    puts_(" MB, ");
    num(above);
    puts_(" above 4 GB, longest ");
    num(most >> 8);
    puts_(" MB; written but reported: ");
    num(wrong);
    puts_(", not zero: ");
    num(notzero);
    puts_(", outside of memory: ");
    num(outside);
    puts_(", overlapping: ");
    num(over);
    puts_("\n");
}
static void refuse(const char *what, u64 ctrl, u64 out, u32 want) {
    u64 r = hv(ctrl, out);
    puts_(r == want ? "PASS " : (bad++, "FAIL "));
    puts_(what);
    puts_(": status ");
    num(r);
    puts_("\n");
}
extern u8 image_end[] __asm__("segment$end$__DATA");
void start(u32 *info) {
    top = MB + (u64)info[2] * 1024; // multiboot's mem_upper
    upper = ((u64)cmos(0x5D) << 16 | (u64)cmos(0x5C) << 8 | cmos(0x5B)) << 16;
    for (u64 a = MB; a < (u64)image_end; a += 4096) touched[a >> 15] |= (u8)(1u << (a >> 12 & 7)); // this program
    u32 r[4];
    cpuid(0x40000003, r);
    int has = r[1] >> 20 & 1;
    if (EXPECT_OFF) {
        puts_(!has ? "PASS" : (bad++, "FAIL"));
        puts_(" no sign of it in cpuid\n");
        refuse("asked anyway", 0x8001, (u64)answer, 2);
        refuse("asked anyway for the memory", 0x8002, (u64)answer, 2);
        quit(bad ? 1 : 2);
    }
    puts_(has ? "PASS" : (bad++, "FAIL"));
    puts_(" cpuid says that there are extended calls\n");
    answer[0] = 0;
    u64 s = hv(0x8001, (u64)answer);
    puts_(!s && answer[0] == 1 ? "PASS" : (bad++, "FAIL"));
    puts_(" capabilities\n");
    // Windows' loader asks through the call page at an address of the kernel's. If the engine took that for the kernel, its monitor would
    // have to answer, and it can't.
    *(volatile u64 *)(0x30000 + 8 * 496) = 0x31003;
    wrmsr(0x40000000, 0x1040a0000271bull);
    wrmsr(0x40000001, (u64)callpage | 1);
    answer[0] = 0;
    s = through(HIGH + (u64)callpage, 0x8001, (u64)answer);
    puts_(!s && answer[0] == 1 ? "PASS" : (bad++, "FAIL"));
    puts_(" capabilities, asked through the call page at a kernel address\n");
    refuse("a page that isn't aligned", 0x8002, (u64)answer + 8, 4);
    refuse("fast", 0x18002, (u64)answer, 3);
    refuse("with a count", 0x100008002ull, (u64)answer, 3);
    refuse("another call", 0x8003, (u64)answer, 2);
    refuse("no memory there", 0x8002, 0xE0000000ull, 5);
    u32 seed = 12345;
    check("untouched", 0, 0);
    for (int i = 0; i < 60; i++) {
        seed = seed * 1103515245 + 12345;
        u64 a = 16 * MB + (seed >> 4) % (top - 32 * MB);
        touch(a & ~7ull);
        if (upper) touch(G4 + (a & ~7ull) % upper);
    }
    for (u64 k = 0; k < 4; k++) touch(200 * MB + k * 5 * 4096 + 0xff8); // each of the four 4 KB pages of a Mac's page
    check("some single pages written", 0, 0);
    check("the same again", 0, 0);
    for (u64 a = 32 * MB; a < 160 * MB; a += 65536) touch(a);
    check("2,000 more holes, and every page read", 1, 1);
    puts_("now something else at a kernel address\n");
    through(HIGH + (u64)back, 0, 0);
    puts_("came back\n");
    puts_(bad ? "FAIL\n" : "PASS\n");
    quit(bad ? 1 : 2);
}
__asm__(
    ".text\n_back: ret\n.globl _go64\n_go64: movw $0x10, %ax\n movw %ax, %ds\n movw %ax, %es\n movw %ax, %ss\n movl $0x9F000, %esp\n movl %edi, %edi\n call _start\n1: hlt\n jmp 1b\n");
