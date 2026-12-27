/* A small x64 driver that tests what a driver and a kernel debugger need. It answers one request with a list of results. */
#include <ntifs.h>
#include "lmtest.h"

#define SEH_INFO ((EXCEPTION_POINTERS *)_exception_info())
typedef unsigned long long u64;

void do_int3(void), do_int3_after(void), do_spin(u64), do_walk(u64), walk_loop(void), walk_end(void), do_store(volatile int *, int), store_after(void), load_after(void);
u64 do_exec(u64);
int do_load(volatile int *);

static u64 rdmsr(ULONG n) { ULONG a, d; __asm__ volatile("rdmsr" : "=a"(a), "=d"(d) : "c"(n)); return (u64)d << 32 | a; }
static u64 cr0(void) { u64 v; __asm__ volatile("mov %%cr0, %0" : "=r"(v)); return v; }
static u64 cr4(void) { u64 v; __asm__ volatile("mov %%cr4, %0" : "=r"(v)); return v; }
static void dr0(const volatile void *p) { __asm__ volatile("mov %0, %%db0" : : "r"(p)); }
static void dr7(u64 v) { __asm__ volatile("mov %0, %%db7" : : "r"(v)); }
static u64 read_dr7(void) { u64 v; __asm__ volatile("mov %%db7, %0" : "=r"(v)); return v; }
static u64 now(void) { return KeQueryPerformanceCounter(NULL).QuadPart; }

static LmReport *out;
static void line(const char *name, int ok, u64 got, u64 want, int number) {
    if (out->count >= sizeof out->line / sizeof *out->line) return;
    LmLine *l = &out->line[out->count++];
    for (int i = 0; i < (int)sizeof l->name - 1 && name[i]; i++) l->name[i] = name[i];
    l->ok = ok, l->number = number, l->got = got, l->want = want;
}
#define CHECK(name, got, want, number) do { u64 g_ = (u64)(got), w_ = (u64)(want); line(name, g_ == w_, g_, w_, number); } while (0)
#define SAME(name, got, want) CHECK(name, got, want, 0)
#define COUNT(name, got, want) CHECK(name, got, want, 1)

/* ---- What was caught ---- */
static volatile ULONG code, hits;
static volatile u64 rip, info;
static int stop(EXCEPTION_POINTERS *e) { /* leave the function that was stopped */
    code = e->ExceptionRecord->ExceptionCode, rip = e->ContextRecord->Rip, hits++;
    info = e->ExceptionRecord->NumberParameters > 1 ? e->ExceptionRecord->ExceptionInformation[1] : 0;
    return EXCEPTION_EXECUTE_HANDLER;
}
static int step(EXCEPTION_POINTERS *e) { /* go on until the end, one instruction at a time, as a debugger does */
    u64 at = e->ContextRecord->Rip;
    if (e->ExceptionRecord->ExceptionCode != STATUS_SINGLE_STEP || at < (u64)walk_loop || at > (u64)walk_end) return stop(e);
    hits++;
    if (at != (u64)walk_end) e->ContextRecord->EFlags |= 0x100; /* Windows takes the trap flag away at each step; a debugger sets it again */
    return EXCEPTION_CONTINUE_EXECUTION;
}
static int resume(EXCEPTION_POINTERS *e) { /* go on over a breakpoint: the resume flag */
    if (e->ExceptionRecord->ExceptionCode != STATUS_SINGLE_STEP || e->ContextRecord->Rip != (u64)do_exec) return stop(e);
    hits++;
    e->ContextRecord->EFlags |= 0x10000;
    return EXCEPTION_CONTINUE_EXECUTION;
}
static int after_store(EXCEPTION_POINTERS *e) {
    if (e->ExceptionRecord->ExceptionCode != STATUS_SINGLE_STEP || e->ContextRecord->Rip != (u64)store_after) return stop(e);
    hits++;
    return EXCEPTION_CONTINUE_EXECUTION;
}

static u64 spin(void) { /* the shortest of three */
    u64 best = ~0ull;
    for (int i = 0; i < 3; i++) {
        u64 t = now();
        do_spin(4000000);
        t = now() - t;
        if (t < best) best = t;
    }
    return best ? best : 1;
}

static __attribute__((noinline)) void breakpoints(void) {
    static volatile int cell[4];
    KIRQL irql;
    u64 t, old, freq;
    LARGE_INTEGER f;
    int i, v;
    KeQueryPerformanceCounter(&f), freq = f.QuadPart;

    KeRaiseIrql(DISPATCH_LEVEL, &irql); /* debug registers belong to the processor: stay on this one */
    old = read_dr7();

    code = 0, hits = 0;
    __try { do_int3(); } __except (stop(SEH_INFO)) {}
    SAME("int3 in the driver: exception", code, (ULONG)STATUS_BREAKPOINT);
    SAME("int3 in the driver: address", rip, do_int3);

    code = 0, hits = 0, t = now();
    __try { do_walk(1000); } __except (step(SEH_INFO)) {}
    t = now() - t;
    COUNT("single steps through 2002 instructions", hits, 2002);
    line("  nanoseconds for one", code == 0, t * 1000000000 / freq / 2002, 0, 1);

    code = 0, hits = 0, v = 0;
    dr0(do_exec), dr7(0x401 | 2);
    t = now();
    __try { for (i = 0; i < 1000; i++) v += do_exec(i) == (u64)i + 1; } __except (resume(SEH_INFO)) {}
    t = now() - t;
    dr7(old), dr0(0);
    COUNT("hardware breakpoint on a function called 1000 times", hits, 1000);
    COUNT("  the function's result was right each time", v, 1000);
    line("  nanoseconds for one", code == 0, t * 1000000000 / freq / 1000, 0, 1);

    code = 0, hits = 0;
    dr0(&cell[1]), dr7(0x401 | 2 | 1u << 16 | 3u << 18); /* writes, four bytes */
    t = now();
    __try {
        for (i = 0; i < 500; i++) do_store(&cell[1], i);
    } __except (after_store(SEH_INFO)) {}
    t = now() - t;
    COUNT("watchpoint on a variable written 500 times", hits, 500);
    COUNT("  the variable holds the last value", cell[1], 499);
    line("  nanoseconds for one", code == 0, t * 1000000000 / freq / 500, 0, 1);
    hits = 0;
    __try {
        for (i = 0; i < 500; i++) do_store(&cell[0], i), do_store(&cell[2], i), do_load(&cell[1]);
    } __except (stop(SEH_INFO)) {}
    dr7(old), dr0(0);
    COUNT("  writes beside it and reads don't stop", hits, 0);

    t = spin();
    dr0(do_load), dr7(0x401 | 2);
    u64 armed = spin();
    dr7(old);
    line("a loop while a breakpoint is set elsewhere: % of its speed", 1, t * 100 / armed, 0, 1);
    dr0(&cell[3]), dr7(0x401 | 2 | 1u << 16 | 3u << 18);
    armed = spin();
    dr7(old), dr0(0);
    line("a loop while a watchpoint is set: % of its speed", 1, t * 100 / armed, 0, 1);

    KeLowerIrql(irql);

    code = 0, hits = 0;
    __try { do_load((int *)0x10); } __except (stop(SEH_INFO)) {}
    SAME("a wild pointer: exception", code, (ULONG)STATUS_ACCESS_VIOLATION);
    SAME("a wild pointer: the address it went to", info, 0x10);
    SAME("a wild pointer: the instruction", rip, do_load);
}

/* ---- Every processor ---- */
static volatile LONG ran, right, dpcs, dpc_right;
static ULONG_PTR everywhere(ULONG_PTR arg) {
    UNREFERENCED_PARAMETER(arg);
    InterlockedIncrement(&ran);
    USHORT cs;
    __asm__ volatile("mov %%cs, %0" : "=r"(cs));
    if (rdmsr(0xC0000080) == 0xD01 && !(cs & 3) && KeGetCurrentIrql() > DISPATCH_LEVEL) InterlockedIncrement(&right);
    return 0;
}
static VOID dpc(PKDPC d, PVOID which, PVOID a, PVOID b) {
    (void)d, (void)a, (void)b;
    InterlockedIncrement(&dpcs);
    if (KeGetCurrentProcessorNumberEx(NULL) == (ULONG)(ULONG_PTR)which && KeGetCurrentIrql() == DISPATCH_LEVEL) InterlockedIncrement(&dpc_right);
}
static void processors(void) {
    static KDPC d[64];
    ULONG n = KeQueryActiveProcessorCountEx(ALL_PROCESSOR_GROUPS);
    ran = right = dpcs = dpc_right = 0;
    KeIpiGenericCall(everywhere, 0);
    COUNT("processors that answered an interrupt", ran, n);
    COUNT("  in long mode, in ring 0, EFER d01", right, n);
    for (int round = 0; round < 100; round++) {
        for (ULONG i = 0; i < n && i < 64; i++) {
            PROCESSOR_NUMBER p;
            KeGetProcessorNumberFromIndex(i, &p);
            KeInitializeDpc(&d[i], dpc, (PVOID)(ULONG_PTR)i);
            KeSetTargetProcessorDpcEx(&d[i], &p);
            KeInsertQueueDpc(&d[i], NULL, NULL);
        }
        KeFlushQueuedDpcs();
    }
    COUNT("deferred calls, 100 on each processor", dpcs, n * 100);
    COUNT("  each on its own processor, at the right level", dpc_right, n * 100);
}

/* ---- Code that the driver writes itself ---- */
static void own_code(void) {
    UCHAR *p = ExAllocatePoolWithTag(NonPagedPool /* executable */, 4096, 'mgnL');
    if (!p) { line("memory for code", 0, 0, 1, 1); return; }
    int good = 0;
    for (ULONG i = 0; i < 20000; i++) {
        volatile UCHAR *at = p + i % 7 * 64;
        ULONG value = i * 2654435761u;
        at[0] = 0xB8, *(volatile ULONG *)(at + 1) = value, at[5] = 0xC3; /* mov eax, value; ret */
        good += ((ULONG(*)(void))(ULONG_PTR)at)() == value;
    }
    COUNT("code rewritten 20000 times, each time run at once", good, 20000);
    ExFreePoolWithTag(p, 'mgnL');
}

static NTSTATUS answer(PDEVICE_OBJECT dev, PIRP irp) {
    UNREFERENCED_PARAMETER(dev);
    PIO_STACK_LOCATION s = IoGetCurrentIrpStackLocation(irp);
    NTSTATUS st = STATUS_SUCCESS;
    ULONG_PTR n = 0;
    if (s->MajorFunction == IRP_MJ_DEVICE_CONTROL) {
        if (s->Parameters.DeviceIoControl.IoControlCode != LM_RUN || s->Parameters.DeviceIoControl.OutputBufferLength < sizeof(LmReport)) st = STATUS_INVALID_PARAMETER;
        else {
            USHORT cs;
            __asm__ volatile("mov %%cs, %0" : "=r"(cs));
            out = irp->AssociatedIrp.SystemBuffer;
            RtlZeroMemory(out, sizeof *out);
            SAME("privilege level", cs & 3, 0);
            SAME("EFER: long mode on and active", rdmsr(0xC0000080), 0xD01);
            SAME("CR0: paging and protection", cr0() & 0x80000001, 0x80000001);
            SAME("CR4: PAE", cr4() & 0x20, 0x20);
            processors();
            breakpoints();
            own_code();
            n = sizeof *out;
        }
    }
    irp->IoStatus.Status = st, irp->IoStatus.Information = n;
    IoCompleteRequest(irp, IO_NO_INCREMENT);
    return st;
}
static VOID unload(PDRIVER_OBJECT drv) {
    UNICODE_STRING link = RTL_CONSTANT_STRING(L"\\DosDevices\\lmtest");
    IoDeleteSymbolicLink(&link);
    IoDeleteDevice(drv->DeviceObject);
}
NTSTATUS DriverEntry(PDRIVER_OBJECT drv, PUNICODE_STRING path) {
    UNREFERENCED_PARAMETER(path);
    UNICODE_STRING name = RTL_CONSTANT_STRING(L"\\Device\\lmtest"), link = RTL_CONSTANT_STRING(L"\\DosDevices\\lmtest");
    PDEVICE_OBJECT dev;
    NTSTATUS st = IoCreateDevice(drv, 0, &name, FILE_DEVICE_UNKNOWN, FILE_DEVICE_SECURE_OPEN, FALSE, &dev);
    if (!NT_SUCCESS(st)) return st;
    st = IoCreateSymbolicLink(&link, &name);
    if (!NT_SUCCESS(st)) { IoDeleteDevice(dev); return st; }
    drv->MajorFunction[IRP_MJ_CREATE] = drv->MajorFunction[IRP_MJ_CLOSE] = drv->MajorFunction[IRP_MJ_DEVICE_CONTROL] = answer;
    drv->DriverUnload = unload;
    return STATUS_SUCCESS;
}
