// The exact wait of QEMU's main loop on macOS (poll_with_clock in util/qemu-timer.c, taken from the source by run.sh) next to plain poll():
// random sets of descriptors, some ready at once, some while it waits, some closed; up to 200 of them; several threads. What it says about
// each descriptor has to be what poll() says right afterwards, it never ends early for no reason, and it is on time.
#include <glib.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <time.h>
#include <unistd.h>
#define SCALE_MS 1000000
#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))
#define qatomic_read(p) __atomic_load_n(p, __ATOMIC_RELAXED)
static void qemu_set_cloexec(int fd) { fcntl(fd, F_SETFD, FD_CLOEXEC); }
#include "part.h"
static uint64_t now(void) { return clock_gettime_nsec_np(CLOCK_UPTIME_RAW); }
static _Atomic long bad, done, timed, woken, shut, reused;
static int rounds;
typedef struct {
    uint32_t s[1];
} Rnd;
static uint32_t rnd(Rnd *r, uint32_t n) {
    r->s[0] ^= r->s[0] << 13;
    r->s[0] ^= r->s[0] >> 17;
    r->s[0] ^= r->s[0] << 5;
    return r->s[0] % n;
}
static uint64_t *lates[16];
static int nlates[16];
typedef struct {
    int fd, us;
} Later;
static void *later(void *p) {
    Later *l = p;
    usleep(l->us);
    if (write(l->fd, "x", 1) != 1) bad++;
    return NULL;
}
static void *work(void *p) {
    int me = (int)(intptr_t)p;
    Rnd r = {{(uint32_t)me * 7919 + 12345}};
    lates[me] = malloc(rounds * 8);
    for (int k = 0; k < rounds; k++) {
        static const int counts[] = {0, 1, 2, 3, 10, 31, 62, 63, 64, 65, 200};
        int n = counts[rnd(&r, 11)], pipes[200][2], made = 0;
        GPollFD f[200];
        memset(f, 0, sizeof f);
        for (int i = 0; i < n; i++) {
            if (made < 12 && rnd(&r, n > 12 ? n / 12 : 1) == 0) {
                if (pipe(pipes[made])) abort();
                int w = rnd(&r, 12) == 0;
                f[i].fd = pipes[made][w];
                f[i].events = w ? G_IO_OUT : G_IO_IN;
                if (w && rnd(&r, 2)) f[i].events = G_IO_IN;
                made++;
            } // mostly not ready
            else
                f[i].fd = -1 - (int)rnd(&r, 3); // not to be looked at
            f[i].revents = 0x55;
        }
        bool gone = false;
        int what = rnd(&r, 6);
        pthread_t t = 0;
        Later l;
        int64_t ns = rnd(&r, 3) ? 1000 + rnd(&r, 2000000) : 1 + rnd(&r, 50);
        if (made && what == 0) {
            if (write(pipes[rnd(&r, made)][1], "x", 1) != 1) abort();
        } // ready before
        if (made && what == 1) {
            l = (Later){pipes[rnd(&r, made)][1], (int)(ns / 1000)};
            pthread_create(&t, NULL, later, &l);
        } // about when the time is over
        if (made && what == 2) {
            int q = rnd(&r, made);
            for (int i = 0; i < n; i++) gone |= f[i].fd == pipes[q][1];
            close(pipes[q][1]);
            pipes[q][1] = -1;
        } // the other end is gone, or the descriptor itself
        int ret = -7;
        uint64_t a = now();
        if (!poll_with_clock(f, n, ns, &ret)) {
            bad++;
            printf("no exact wait\n");
        }
        uint64_t took = now() - a;
        GPollFD g[200];
        memcpy(g, f, sizeof g);
        int ready = 0;
        for (int i = 0; i < n; i++) {
            ready += f[i].revents != 0;
            g[i].revents = 0;
        }
        if (t) pthread_join(t, NULL);
        int again = g_poll(g, n, 0);
        bool fine = ret == ready && ret >= 0;
        if (gone) {
            if (ret == -1 && !ready)
                shut++;
            else
                reused++;
            done++;
            goto closed;
        } // glib gives up on all of them then; another thread may have its number by now
        for (int i = 0; i < n; i++)
            if (f[i].fd < 0 ? f[i].revents != 0 : (f[i].revents & ~g[i].revents) || (!t && f[i].revents != g[i].revents))
                fine = false;                             // with a writer at work more can be ready by now, never less
        if (ret == 0 && (int64_t)took < ns) fine = false; // early for no reason
        if (ret == 0) {
            lates[me][nlates[me]++] = took - ns;
            timed++;
        } else
            woken++;
        done++;
        if (!fine) {
            bad++;
            printf("WRONG: thread %d round %d: %d descriptors, %lld ns: said %d, %d marked, poll() %d, took %llu ns\n", me, k, n,
                (long long)ns, ret, ready, again, (unsigned long long)took);
        }
    closed:
        for (int i = 0; i < made; i++) {
            close(pipes[i][0]);
            if (pipes[i][1] >= 0) close(pipes[i][1]);
        }
    }
    return NULL;
}
static int cmp(const void *a, const void *b) {
    uint64_t x = *(uint64_t *)a, y = *(uint64_t *)b;
    return x < y ? -1 : x > y;
}
int main(int c, char **v) {
    rounds = c > 1 ? atoi(v[1]) : 3000;
    int threads = c > 2 ? atoi(v[2]) : 4;
    pthread_t t[16];
    for (int i = 0; i < threads; i++) pthread_create(&t[i], NULL, work, (void *)(intptr_t)i);
    for (int i = 0; i < threads; i++) pthread_join(t[i], NULL);
    uint64_t *all = malloc(8 * rounds * threads);
    int n = 0;
    for (int i = 0; i < threads; i++)
        for (int k = 0; k < nlates[i]; k++) all[n++] = lates[i][k];
    qsort(all, n, 8, cmp);
    printf(
        "%ld waits, %ld to the end, %ld ended by a descriptor, %ld with a closed one; late: median %.1f us, 90%% %.1f, 99%% %.1f, longest %.1f\n",
        done, timed, woken, shut, all[n / 2] / 1e3, all[n * 9 / 10] / 1e3, all[n * 99 / 100] / 1e3, all[n - 1] / 1e3);
    if (reused > shut / 10 + 1) {
        printf("WRONG: a closed descriptor not noticed %ld times\n", reused);
        bad++;
    }
    if (all[n / 2] > 150000) {
        printf("LATE\n");
        bad++;
    }
    printf("%s\n", bad ? "FAIL" : "PASS");
    return bad != 0;
}
