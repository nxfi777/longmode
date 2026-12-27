// pcmpistri with each of its 128 immediates on strings that match often, partly and not at all, from a register and from memory: the index
// and all flags, and each flag read alone, so that every way of leaving out what isn't read is tried. Prints one number for each immediate;
// the same object file runs under Rosetta and in the engine.
#include <stdint.h>
#ifdef __x86_64__
typedef uint8_t u8;
typedef uint32_t u32;
typedef uint64_t u64;
typedef struct {
    u8 a[16], b[16];
} __attribute__((aligned(16))) Pair;
static u64 seed;
static u32 rnd(void) {
    seed = seed * 6364136223846793005ULL + 1442695040888963407ULL;
    return (u32)(seed >> 33);
}
static u64 mix(u64 h, u64 v) {
    h = (h ^ v) * 0x9E3779B97F4A7C15ULL;
    return h ^ h >> 29;
}
#define ONE(I)                                                                                                                             \
    static __attribute__((noinline)) u64 f##I(const Pair *p, u64 h) {                                                                      \
        u64 fl;                                                                                                                            \
        u32 c;                                                                                                                             \
        u8 x;                                                                                                                              \
        __asm__ volatile("movdqa (%2), %%xmm0\n movdqa 16(%2), %%xmm1\n pcmpistri $" #I ", %%xmm1, %%xmm0\n pushfq\n popq %0"              \
            : "=r"(fl), "=c"(c)                                                                                                            \
            : "r"(p)                                                                                                                       \
            : "xmm0", "xmm1", "cc");                                                                                                       \
        h = mix(h, fl & 0x8D5);                                                                                                            \
        h = mix(h, c);                                                                                                                     \
        __asm__ volatile("movdqa (%2), %%xmm3\n xorl %%eax, %%eax\n movq $-1, %%rcx\n pcmpistri $" #I                                      \
                         ", 16(%2), %%xmm3\n seta %%al\n movzbl %%al, %0"                                                                  \
            : "=r"(c), "=c"(fl)                                                                                                            \
            : "r"(p)                                                                                                                       \
            : "xmm3", "cc", "rax");                                                                                                        \
        h = mix(h, c);                                                                                                                     \
        h = mix(h, fl);                                                                                                                    \
        __asm__ volatile("movdqa (%1), %%xmm3\n pcmpistri $" #I ", 16(%1), %%xmm3\n setb %0\n testl %%ecx, %%ecx"                          \
            : "=r"(x)                                                                                                                      \
            : "r"(p)                                                                                                                       \
            : "xmm3", "cc", "rcx");                                                                                                        \
        h = mix(h, x);                                                                                                                     \
        __asm__ volatile("movdqa (%1), %%xmm3\n pcmpistri $" #I ", 16(%1), %%xmm3\n sete %0\n testl %%ecx, %%ecx"                          \
            : "=r"(x)                                                                                                                      \
            : "r"(p)                                                                                                                       \
            : "xmm3", "cc", "rcx");                                                                                                        \
        h = mix(h, x);                                                                                                                     \
        __asm__ volatile("movdqa (%1), %%xmm3\n pcmpistri $" #I ", 16(%1), %%xmm3\n sets %0\n testl %%ecx, %%ecx"                          \
            : "=r"(x)                                                                                                                      \
            : "r"(p)                                                                                                                       \
            : "xmm3", "cc", "rcx");                                                                                                        \
        h = mix(h, x);                                                                                                                     \
        __asm__ volatile("movdqa (%1), %%xmm3\n pcmpistri $" #I ", 16(%1), %%xmm3\n seto %0\n testl %%ecx, %%ecx"                          \
            : "=r"(x)                                                                                                                      \
            : "r"(p)                                                                                                                       \
            : "xmm3", "cc", "rcx");                                                                                                        \
        h = mix(h, x);                                                                                                                     \
        __asm__ volatile("movdqa (%1), %%xmm3\n pcmpistri $" #I ", 16(%1), %%xmm3\n setp %0\n testl %%ecx, %%ecx"                          \
            : "=r"(x)                                                                                                                      \
            : "r"(p)                                                                                                                       \
            : "xmm3", "cc", "rcx");                                                                                                        \
        h = mix(h, x);                                                                                                                     \
        __asm__ volatile("movdqa (%2), %%xmm5\n pcmpistri $" #I ", %%xmm5, %%xmm5\n pushfq\n popq %0"                                      \
            : "=r"(fl), "=c"(c)                                                                                                            \
            : "r"(p)                                                                                                                       \
            : "xmm5", "cc");                                                                                                               \
        return mix(mix(h, fl & 0x8D5), c);                                                                                                 \
    }
#define EIGHT(M, H)                                                                                                                        \
    M(H##0) M(H##1) M(H##2) M(H##3) M(H##4) M(H##5) M(H##6) M(H##7) M(H##8) M(H##9) M(H##A) M(H##B) M(H##C) M(H##D) M(H##E) M(H##F)
#define ALL(M) EIGHT(M, 0x0) EIGHT(M, 0x1) EIGHT(M, 0x2) EIGHT(M, 0x3) EIGHT(M, 0x4) EIGHT(M, 0x5) EIGHT(M, 0x6) EIGHT(M, 0x7)
ALL(ONE)
#define NAME(I) f##I,
static u64 (*const fs[128])(const Pair *, u64) = {ALL(NAME)};
u64 results[128];
u64 program(u32 which, u64 n, u8 *m) {
    Pair *p = (Pair *)m;
    u64 all = 0;
    for (u32 i = 0; i < 128; i++) results[i] = 0;
    seed = 12345;
    for (u64 k = 0; k < n; k++) {
        u32 words = rnd() & 1, kind = rnd() % 4, letters = 1 + rnd() % 4, top = rnd() % 4 == 0 ? 0x80 : 0; // few letters: many matches
        for (u32 i = 0; i < 16; i++) {
            p->a[i] = (u8)((words && (i & 1) ? 0 : 'a' + top) + (words && (i & 1) ? (top ? rnd() % 2 * 0x80 : 0) : rnd() % letters));
            p->b[i] = (u8)((words && (i & 1) ? 0 : 'a' + top) +
                           (words && (i & 1) ? (top ? rnd() % 2 * 0x80 : 0) : rnd() % (letters + rnd() % 8)));
        }
        u32 la = kind == 0 ? rnd() % 3 : rnd() % 18, lb = kind == 1 ? 16 : rnd() % 24; // where the ends are
        if (words) {
            la &= ~1u;
            lb &= ~1u;
        }
        if (la < 16) {
            p->a[la] = 0;
            if (words) p->a[la + 1] = 0;
        }
        if (lb < 16) {
            p->b[lb] = 0;
            if (words) p->b[lb + 1] = 0;
        }
        if (kind == 2) {
            u32 at = rnd() % 16, len = 1 + rnd() % 16;
            if (words) at &= ~1u, len = (len + 1) & ~1u;
            for (u32 i = 0; i < len && at + i < 16; i++) p->b[at + i] = p->a[i];
        }
        if (kind == 3 && rnd() % 2)
            for (u32 i = 0; i < 16; i++) p->b[i] = (u8)rnd();
        for (u32 i = 0; i < 128; i++) results[i] = fs[i](p, results[i]);
    }
    if (which) return results[which - 1];
    for (u32 i = 0; i < 128; i++) all = mix(all, results[i]);
    return all;
}
#endif
