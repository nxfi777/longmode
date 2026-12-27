// The loop test as a user program (ring 3), for the engine's flat mode: the same image runs under Rosetta through the project's flatrun.
#include "t.c"
int printf(const char *, ...);
int flat_main(unsigned long which, unsigned long n) {
    static unsigned char room[1 << 16] __attribute__((aligned(4096)));
    printf("%016lx\n", (unsigned long)program((u32)which, n, room));
    return 0;
}
