/* Asks the test driver and prints what it says. */
#include <windows.h>
#include <stdio.h>
#include "lmtest.h"
int main(void) {
    static LmReport r;
    DWORD n = 0;
    HANDLE h = CreateFileA("\\\\.\\lmtest", GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) return printf("the driver isn't there: error %lu\n", GetLastError()), 2;
    if (!DeviceIoControl(h, LM_RUN, NULL, 0, &r, sizeof r, &n, NULL)) return printf("the driver refused: error %lu\n", GetLastError()), 2;
    int bad = 0;
    for (unsigned i = 0; i < r.count; i++) {
        LmLine *l = &r.line[i];
        bad += !l->ok;
        printf(l->number ? "%s  %-60s %llu" : "%s  %-60s %llx", l->ok ? "ok   " : "WRONG", l->name, l->got);
        if (!l->ok) printf(l->number ? "   should be %llu" : "   should be %llx", l->want);
        printf("\n");
    }
    printf("%u checks, %d wrong\n", r.count, bad);
    return bad != 0;
}
