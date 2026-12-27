#include <mach/mach_time.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/event.h>
#include <unistd.h>
#include "part.h"
static int bed;
static _Atomic long asked, given;
static _Atomic int go;
static int rounds;
static uint32_t s1 = 77, s2 = 99;
static uint32_t rnd(uint32_t *s, uint32_t n) {
    *s ^= *s << 13;
    *s ^= *s >> 17;
    *s ^= *s << 5;
    return *s % n;
}
static void spin(uint64_t ticks) {
    uint64_t t = mach_absolute_time();
    while (mach_absolute_time() - t < ticks) {}
}
// One wake for each sleep that has said it wants one, as engine_ctx_wake sees to it: some come before the sleep has begun, some while the
// clock ends
static void *waker(void *p) {
    long seen = 0;
    for (;;) {
        while (go == 0) {}
        if (go == 2) return NULL;
        if (asked > seen) {
            seen = asked;
            spin(rnd(&s2, 3000));
            given++;
            engine_sleep_wake(bed);
        }
    }
}
static int cmp(const void *a, const void *b) {
    uint64_t x = *(uint64_t *)a, y = *(uint64_t *)b;
    return x < y ? -1 : x > y;
}
int main(int c, char **v) {
    rounds = c > 1 ? atoi(v[1]) : 20000;
    bed = engine_sleep_open();
    bool alarm = false;
    long early = 0, bad = 0, woken = 0, over = 0, left = 0;
    uint64_t set = 0;
    uint64_t *late = malloc(8 * rounds);
    int n = 0;
    if (bed < 0) return 2;
    pthread_t t;
    pthread_create(&t, NULL, waker, NULL);
    go = 1;
    for (int k = 0; k < rounds && !bad; k++) {
        bool want = rnd(&s1, 2);
        int how = rnd(&s1, 8);
        if (!want && how == 0) how = 1; // nobody would ever wake it
        uint64_t before = given, start = mach_absolute_time(),
                 until = how == 0 ? 0
                                  : start + (how == 1      ? 1
                                                : how == 2 ? 24000
                                                           : rnd(&s1, 4000));
        if (want) asked++;
        for (;;) {
            left += alarm && set && mach_absolute_time() > set + 2400;
            set = until; // the last clock has run out and nobody has taken that
            bool w = engine_sleep(bed, until, &alarm);
            uint64_t now = mach_absolute_time();
            if (w) {
                woken++;
                if (!want || given == before) {
                    bad++;
                    printf("WRONG: round %d: woken by nobody\n", k);
                }
                want = false;
                break;
            }
            if (until && now >= until) {
                over++;
                late[n++] = now - until;
                break;
            }
            early++;
            if (early > rounds / 100 + 5) {
                bad++;
                printf("WRONG: %ld of %d sleeps have ended early without a cause\n", early, k);
                break;
            }
        }
        while (want && !bad) {
            if (engine_sleep(bed, 0, &alarm)) {
                woken++;
                want = false;
            }
        }                                           // its waker has not come yet: his event belongs to this round
        if (rnd(&s1, 3) == 0) spin(rnd(&s1, 5000)); // a clock that is still set runs out meanwhile
    }
    go = 2;
    pthread_join(t, NULL);
    qsort(late, n, 8, cmp);
    if (given != asked || woken != given) {
        bad++;
        printf("WRONG: %ld wakes, %ld taken\n", (long)given, woken);
    }
    printf("%ld woken, %ld to the end, %ld early, %ld with the last clock run out; late: median %.1f us, 90%% %.1f, longest %.1f\n", woken,
        over, early, left, late[n / 2] / 24.0, late[n * 9 / 10] / 24.0, late[n - 1] / 24.0);
    if (late[n / 2] > 24 * 150) {
        bad++;
        printf("LATE\n");
    }
    printf("%s\n", bad ? "FAIL" : "PASS");
    return bad != 0;
}
