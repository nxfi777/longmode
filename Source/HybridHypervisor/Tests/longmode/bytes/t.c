// Runs each function of make.py on many register contents and adds everything it leaves to one number; where a function goes wrong is found
// by printing one number a function (WHICH = 1 + its number).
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
u64 program(u32 which, u64 n, u8 *m) {
    u64 h = 0;
    u64 *q = (u64 *)m;
    for (u32 f = which ? which - 1 : 0; f < (which ? which : bytes_count); f++) {
        seed = 88172645463325252ULL + f * 0x9E3779B97F4A7C15ULL;
        u64 own = 0;
        for (u64 k = 0; k < n; k++) {
            for (u32 i = 0; i < 32; i++) q[i] = value();
            for (u32 i = 32; i < 40; i++) q[i] = value();
            for (u32 i = 40; i < 50; i++) q[i] = 0;
            bytes_table[f](m);
            for (u32 i = 0; i < 50; i++) own = (own ^ q[i]) * 0x9E3779B97F4A7C15ULL, own ^= own >> 29;
        }
        h = (h ^ own) * 0xD6E8FEB86659FD93ULL;
        h ^= h >> 32;
    }
    return h;
}
#endif
