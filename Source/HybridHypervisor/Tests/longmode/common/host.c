#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
uint64_t program(uint32_t which, uint64_t n, uint8_t *m);
int main(int argc, char **argv) {
    uint8_t *m = mmap(0, 1 << 20, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    for (uint32_t i = 0; i < 1 << 20; i += 4096) m[i] = 0;
    printf("%016llx\n", (unsigned long long)program((uint32_t)atoi(argv[1]), strtoull(argv[2], 0, 0), m));
}
