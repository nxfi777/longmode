// The same programs in the engine: WHICH and TIMES are fixed when this is compiled.
#include <stdint.h>
uint64_t program(uint32_t which, uint64_t n, uint8_t *m);
uint8_t stack[65536] __attribute__((aligned(16)));
__asm__(".text\n.globl _kstart\n_kstart: testq %rsi, %rsi\n jnz 1f\n leaq _stack+65536(%rip), %rsp\n call _kmain\n1: hlt\n jmp 1b\n");
static void out(uint8_t v) { __asm__ volatile("outb %0, $0xE9" : : "a"(v)); }
void *memset(void *d, int v, unsigned long n) {
    uint8_t *p = d;
    while (n--) *p++ = (uint8_t)v;
    return d;
}
void *memcpy(void *d, const void *s, unsigned long n) {
    uint8_t *p = d;
    const uint8_t *q = s;
    while (n--) *p++ = *q++;
    return d;
}
void kmain(void) {
    __asm__ volatile(
        "mov %%cr0, %%rax\n or $2, %%rax\n and $-5, %%rax\n mov %%rax, %%cr0\n mov %%cr4, %%rax\n or $0x600, %%rax\n mov %%rax, %%cr4"
        :
        :
        : "rax");
    uint8_t *m = (uint8_t *)0xFFFF880004000000ULL;
    memset(m, 0, 1 << 20);
    uint64_t r = program(WHICH, TIMES, m);
    for (int i = 60; i >= 0; i -= 4) out((uint8_t)"0123456789abcdef"[r >> i & 15]);
    out('\n');
    __asm__ volatile("outl %0, $0xF4" : : "a"(0));
}
