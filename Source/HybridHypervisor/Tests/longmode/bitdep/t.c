// pext and pdep against the way they are described: many masks (thin, thick, runs, single bits, none, all), with each way the three
// operands can share registers, a mask in memory, and garbage in the upper halves of the 32-bit forms. They leave the flags alone. Prints a
// number; the same object file runs under Rosetta and in the engine, and says itself which form went wrong.
#include <stdint.h>
#ifdef __x86_64__
typedef uint8_t u8;
typedef uint32_t u32;
typedef uint64_t u64;
static u64 seed;
static u64 rnd(void) {
    seed ^= seed << 13;
    seed ^= seed >> 7;
    seed ^= seed << 17;
    return seed * 0x2545F4914F6CDD1DULL;
}
static u64 mix(u64 h, u64 v) {
    h = (h ^ v) * 0x9E3779B97F4A7C15ULL;
    return h ^ h >> 29;
}
static u64 ext(u64 x, u64 m) {
    u64 r = 0;
    for (u32 k = 0, n = 0; k < 64; k++)
        if (m >> k & 1) r |= (x >> k & 1) << n++;
    return r;
}
static u64 dep(u64 x, u64 m) {
    u64 r = 0;
    for (u32 k = 0, n = 0; k < 64; k++)
        if (m >> k & 1) r |= (x >> n++ & 1) << k;
    return r;
}
#define F 0x8D5
#define TRY(op, q, X, M, want)                                                                                                             \
    do {                                                                                                                                   \
        u64 r, fl, x_ = (X), m_ = (M), w_ = (want), f_ = 0x202 | (rnd() & F);                                                              \
        __asm__ volatile("pushq %4\n popfq\n" #op " %" #q "3, %" #q "2, %" #q "0\n pushfq\n popq %1"                                       \
            : "=&r"(r), "=&r"(fl)                                                                                                          \
            : "r"(x_), "r"(m_), "r"(f_)                                                                                                    \
            : "cc");                                                                                                                       \
        bad |= (r != w_ || (fl & F) != (f_ & F)) << 0;                                                                                     \
        h = mix(h, r);                                                                                                                     \
        r = x_;                                                                                                                            \
        __asm__ volatile(#op " %" #q "1, %" #q "0, %" #q "0" : "+r"(r) : "r"(m_) : "cc");                                                  \
        bad |= (r != w_) << 1;                                                                                                             \
        h = mix(h, r);                                                                                                                     \
        r = m_;                                                                                                                            \
        __asm__ volatile(#op " %" #q "0, %" #q "1, %" #q "0" : "+r"(r) : "r"(x_) : "cc");                                                  \
        bad |= (r != w_) << 2;                                                                                                             \
        h = mix(h, r);                                                                                                                     \
        at[3] = m_;                                                                                                                        \
        __asm__ volatile(#op " 8(%1,%3,8), %" #q "2, %" #q "0" : "=&r"(r) : "r"(at), "r"(x_), "r"(2ULL), "m"(*at) : "cc");                 \
        bad |= (r != w_) << 3;                                                                                                             \
        h = mix(h, r);                                                                                                                     \
        r = x_;                                                                                                                            \
        __asm__ volatile(#op " 8(%1,%2,8), %" #q "0, %" #q "0" : "+r"(r) : "r"(at), "r"(2ULL), "m"(*at) : "cc");                           \
        bad |= (r != w_) << 4;                                                                                                             \
        h = mix(h, r);                                                                                                                     \
    } while (0)
#define SAME(op, q, M, want)                                                                                                               \
    do {                                                                                                                                   \
        u64 r, m_ = (M);                                                                                                                   \
        __asm__ volatile(#op " %" #q "1, %" #q "1, %" #q "0" : "=&r"(r) : "r"(m_) : "cc");                                                 \
        bad |= (r != (want)) << 5;                                                                                                         \
        h = mix(h, r);                                                                                                                     \
        r = m_;                                                                                                                            \
        __asm__ volatile(#op " %" #q "0, %" #q "0, %" #q "0" : "+r"(r) : : "cc");                                                          \
        bad |= (r != (want)) << 6;                                                                                                         \
        h = mix(h, r);                                                                                                                     \
    } while (0)
u64 program(u32 which, u64 n, u8 *mem) {
    volatile u64 *at = (volatile u64 *)mem;
    u64 h = 0;
    u32 wrong = 0;
    seed = 88172645463325252ULL + which;
    for (u64 k = 0; k < n; k++) {
        u64 m = rnd(), x = rnd(), up = rnd() & 0xFFFFFFFF00000000ULL;
        u32 bad = 0;
        switch (rnd() >> 60) {
        case 0: m = 0; break;
        case 1: m = ~0ULL; break;
        case 2: m = 1ULL << (rnd() >> 58); break;
        case 3: m = ~(1ULL << (rnd() >> 58)); break;
        case 4:
        case 5: m &= rnd() & rnd(); break;
        case 6: m |= rnd() | rnd(); break;
        case 7: m &= rnd() & rnd() & rnd() & rnd(); break;
        case 8: m = (~0ULL >> (rnd() >> 58)) << (rnd() >> 58); break;
        case 9: m = (~0ULL >> (rnd() >> 58)) << (rnd() >> 58) ^ (~0ULL >> (rnd() >> 58)) << (rnd() >> 58); break;
        case 10: m = 0x0101010101010101ULL * (rnd() >> 56); break;
        case 11: m |= 0xFFFFFFFFULL; break;
        case 12: m &= ~0xFFFFFFFFULL; break;
        default: break;
        }
        if ((rnd() & 15) == 0) x = ~0ULL;
        TRY(pextq, q, x, m, ext(x, m));
        TRY(pdepq, q, x, m, dep(x, m));
        SAME(pextq, q, m, ext(m, m));
        SAME(pdepq, q, m, dep(m, m));
        if (bad && wrong++ < 1) h = 0xBAD0000000000000ULL | (u64)bad << 32 | (u32)k;
        bad = 0;
        u32 lm = (u32)m, lx = (u32)x;
        TRY(pextl, k, lx | up, lm | (up ^ 0x5A5A5A5A00000000ULL), ext(lx, lm));
        TRY(pdepl, k, lx | up, lm | (up ^ 0x3C3C3C3C00000000ULL), dep(lx, lm));
        SAME(pextl, k, lm | up, ext(lm, lm));
        SAME(pdepl, k, lm | up, dep(lm, lm));
        if (bad && wrong++ < 1) h = 0xBAD1000000000000ULL | (u64)bad << 32 | (u32)k;
        if (wrong) return h;
    }
    return h;
}
#endif
