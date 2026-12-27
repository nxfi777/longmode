// Runs each function of make.py on many contents of registers, vectors and memory and adds everything it leaves to one number; WHICH = 1 +
// a function's number: only that one.
#include <stdint.h>
#ifdef __x86_64__
typedef uint8_t u8;
typedef uint32_t u32;
typedef uint64_t u64;
extern void (*const bytes_table[])(u8 *);
extern const u32 bytes_count;
static u64 seed;
static u64 rnd(void) {
    seed ^= seed << 13;
    seed ^= seed >> 7;
    seed ^= seed << 17;
    return seed * 0x2545F4914F6CDD1DULL;
}
static u64 value(void) {
    u64 v = rnd();
    switch (rnd() >> 61) {
    case 0: return v & 0xFF;
    case 1: return v & 0xFFFF;
    case 2: return (u32)v;
    case 3: return (u64)(int64_t)(int8_t)v;
    case 4: return rnd() >> 63;
    default: return v;
    }
}
static void fill(u8 *m, u32 n) { // whole random bytes, few different ones, comparison results, or mostly zeros
    for (u32 i = 0; i < n; i += 16) {
        u64 k = rnd() >> 62, a = rnd(), b = rnd();
        for (u32 j = 0; j < 16; j++) {
            u8 v = (u8)((j < 8 ? a : b) >> (j & 7) * 8);
            m[i + j] = k == 0 ? v : k == 1 ? "aq\x80\x7f"[v & 3] : k == 2 ? (v & 1 ? 0xFF : 0) : (v & 15 ? 0 : v);
        }
    }
}
#ifdef AVX
static void avx_on(void) {
    u32 a, d;
    __asm__ volatile("mov %%cs, %0" : "=r"(a));
    if (a & 3) return; // under Rosetta the system has done it
    __asm__ volatile("mov %%cr4, %%rax\n or $0x40000, %%rax\n mov %%rax, %%cr4\n xor %%ecx, %%ecx\n xgetbv\n or $7, %%eax\n xsetbv"
        : "=a"(a), "=d"(d)
        :
        : "rcx");
}
#else
static void avx_on(void) {}
#endif
u64 program(u32 which, u64 n, u8 *m) {
    u64 h = 0;
    u64 *q = (u64 *)m;
    avx_on();
    for (u32 f = which ? which - 1 : 0; f < (which ? which : bytes_count); f++) {
        seed = 88172645463325252ULL + f * 0x9E3779B97F4A7C15ULL;
        u64 own = 0;
        for (u64 k = 0; k < n; k++) {
            for (u32 i = 0; i < 8; i++) q[i] = value();
            q[8] = rnd() % 40;
            fill(m + 128, 256);
            fill(m + 512, 1024 + 32);
            for (u32 i = 256; i < 300; i++) q[i] = 0;
            bytes_table[f](m);
            for (u32 i = 0; i < 300; i++) own = (own ^ q[i]) * 0x9E3779B97F4A7C15ULL, own ^= own >> 29;
        }
        h = (h ^ own) * 0xD6E8FEB86659FD93ULL;
        h ^= h >> 32;
    }
    return h;
}
#endif
