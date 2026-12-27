// Programs that are mostly pushes, pops and changes of rsp, made at random or the way compilers make them, run in rings 0 and 3 and
// compared with a model: every register, the flags and the whole stack at every page fault, at the end, and the registers and the last
// stores at every interrupt. The stack's pages can be missing, read-only, in use as a page table, hold code that has run, or be the page
// the program itself is on (pushes that change the instructions ahead). On the project's test kernel.
#define kmain project_main
#define trap_dispatch project_trap
#include "kernel.c"
#undef kmain
#undef trap_dispatch

#ifndef FAST
#define FAST 0 // 1: the engine may leave flags nobody reads out of a frame (how the app runs it)
#endif
#ifndef SEED
#define SEED 1
#endif
#ifndef ONCE
#define ONCE 20000 // programs that run once
#endif
#ifndef LOOPED
#define LOOPED 600 // programs that run again and again while interrupts come in
#endif
#ifndef PASSES
#define PASSES 1500
#endif
#ifndef ALL
#define ALL 0 // 1: a line for each failure, and go on
#endif
#ifndef SHOW
#define SHOW -1 // the number of a program to list
#endif
#ifndef NEAR
#define NEAR                                                                                                                               \
    6000 // programs that begin right before the end of a page, in one of a few ways, each time with something else on the next page
#endif
#ifndef STYLE
#define STYLE -1 // 0, 1, 2, 3: only programs of this kind
#endif
#ifndef TICK
#define TICK 3 // microseconds between interrupts
#endif
#ifndef OLD
#define OLD                                                                                                                                \
    0 // 1: an engine from before this work: it stores two pushes at once and then gives the lower slot's address in cr2 when the page isn't
      // there, and int3 doesn't count as reading the flags
#endif
#define WPAGES 4
#define WBYTES (WPAGES * 4096)
#define WIN 0x40000000ULL // the stack
#define CODE 0x20000000ULL
#define CODE_PAGES 64
#define STUB 0x28000000ULL  // int3 every 16 bytes; on the next page jumps to the end of a pass
#define CTL 0x30000000ULL   // what a looped program needs
#define BACK 0x31000000ULL  // and what it fills the stack from before each pass
#define SMALL 0x32000000ULL // small functions on one of the stack's pages
#define PTVA 0x50000000ULL  // the page table for this address is one of the stack's pages, too
#define STATUS 0x8D5ULL
enum { AX, CX, DX, BX, SP, BP, SI, DI };
enum { CF = 1, PF = 4, AF = 16, ZF = 64, SF = 128, OF = 2048 };

static u64 seed = SEED;
static u32 rnd(u32 n) {
    seed = seed * 6364136223846793005ULL + 1442695040888963407ULL;
    return (u32)((seed >> 32) * n >> 32);
}
static u64 rnd64(void) {
    u64 a = rnd(~0u);
    return a << 32 | rnd(~0u);
}
static bool one_in(u32 n) { return rnd(n) == 0; }

// ---- Programs ----
enum {
    K_PUSH,
    K_PUSHI,
    K_POP,
    K_MOVSP,
    K_ADD,
    K_SUB,
    K_LEASP,
    K_SETSP,
    K_SETSPI,
    K_LOAD,
    K_STORE,
    K_PUSHM,
    K_POPM,
    K_ALU,
    K_INC,
    K_DEC,
    K_NEG,
    K_LEA,
    K_SETCC,
    K_PUSHF,
    K_CARRY,
    K_JCC,
    K_JMP,
    K_CALL,
    K_RET,
    K_LEAVE,
    K_PUSH16,
    K_POP16,
    K_NOP,
    K_SLOT,
    K_INT3,
    K_TAIL
};
static const char *const names[] = {"push", "pushi", "pop", "mov r,rsp", "add rsp", "sub rsp", "lea rsp", "mov rsp,r", "mov rsp,imm",
    "load", "store", "push m", "pop m", "alu", "inc", "dec", "neg", "lea", "setcc", "pushf", "carry", "jcc", "jmp", "call", "ret", "leave",
    "push16", "pop16", "nop", "slot", "int3", "tail"};
typedef struct {
    u8 kind, r, q, len;
    i32 to, imm;
    u32 at;
} Op; // to: the number of the instruction it goes to
#define OPS 700
#define BYTES 4000
static Op op[OPS + 8];
static int nop_, nbytes;
static u8 text[BYTES + 64];
static u16 op_at[BYTES + 64]; // which instruction starts at a byte, + 1
static u64 base;              // where the program is
static u32 tail_at;

static void b1(u32 b) { text[nbytes++] = (u8)b; }
static void b4(u32 v) {
    b1(v);
    b1(v >> 8);
    b1(v >> 16);
    b1(v >> 24);
}
static u32 rex(bool w, int reg, int rm) { return 0x40u | (u32)w << 3 | (u32)(reg >> 3) << 2 | (u32)(rm >> 3); }
static Op *add_op(int kind, int r, int q, i64 imm) {
    Op *o = &op[nop_++];
    *o = (Op){.kind = (u8)kind, .r = (u8)r, .q = (u8)q, .imm = (i32)imm, .to = -1, .at = (u32)nbytes};
    bool small = imm == (i8)imm && !(q & 0x80); // (0x80: the long form in any case)
    q &= 0x7F;
    switch (kind) {
    case K_PUSH:
        if (r > 7) b1(0x41);
        b1(0x50u | (r & 7));
        break;
    case K_PUSHI:
        if (small)
            b1(0x6A), b1((u32)imm);
        else
            b1(0x68), b4((u32)imm);
        break;
    case K_POP:
        if (r > 7) b1(0x41);
        b1(0x58u | (r & 7));
        break;
    case K_MOVSP:
        if (q)
            b1(rex(1, r, SP)), b1(0x8B), b1(0xC4u | (r & 7) << 3);
        else
            b1(rex(1, SP, r)), b1(0x89), b1(0xE0u | (r & 7));
        break;
    case K_ADD:
    case K_SUB:
        b1(0x48);
        b1(small ? 0x83 : 0x81);
        b1(kind == K_ADD ? 0xC4 : 0xEC);
        if (small)
            b1((u32)imm);
        else
            b4((u32)imm);
        break;
    case K_LEASP:
        b1(0x48);
        b1(0x8D);
        b1(0xA4);
        b1(0x24);
        b4((u32)imm);
        break;
    case K_SETSP:
        b1(rex(1, r, SP));
        b1(0x89);
        b1(0xC4u | (r & 7) << 3);
        break;
    case K_SETSPI:
        b1(0x48);
        b1(0xC7);
        b1(0xC4);
        b4((u32)imm);
        break;
    case K_LOAD:
    case K_STORE:
        b1(rex(1, r, SP));
        b1(kind == K_LOAD ? 0x8B : 0x89);
        b1(0x84u | (r & 7) << 3);
        b1(0x24);
        b4((u32)imm);
        break;
    case K_PUSHM:
        b1(0xFF);
        b1(0xB4);
        b1(0x24);
        b4((u32)imm);
        break;
    case K_POPM:
        b1(0x8F);
        b1(0x84);
        b1(0x24);
        b4((u32)imm);
        break;
    case K_ALU: {
        static const u8 code[] = {0x01, 0x29, 0x11, 0x19, 0x39};
        b1(rex(!(imm & 8), r, q));
        b1(code[imm & 7]);
        b1(0xC0u | (r & 7) << 3 | (q & 7));
        break;
    } // q op= r; 8: 32 bits
    case K_INC:
        b1(rex(1, 0, r));
        b1(0xFF);
        b1(0xC0u | (r & 7));
        break;
    case K_DEC:
        b1(rex(1, 0, r));
        b1(0xFF);
        b1(0xC8u | (r & 7));
        break;
    case K_NEG:
        b1(rex(1, 0, r));
        b1(0xF7);
        b1(0xD8u | (r & 7));
        break;
    case K_LEA:
        b1(rex(1, r, q));
        b1(0x8D);
        b1(0x80u | (r & 7) << 3 | (q & 7));
        if ((q & 7) == 4) b1(0x24);
        b4((u32)imm);
        break;
    case K_SETCC:
        b1(rex(0, 0, r));
        b1(0x0F);
        b1(0x90u | (u32)q);
        b1(0xC0u | (r & 7));
        break;
    case K_PUSHF: b1(0x9C); break;
    case K_CARRY: b1(q == 0 ? 0xF8 : q == 1 ? 0xF9 : 0xF5); break;
    case K_JCC:
        b1(0x0F);
        b1(0x80u | (u32)q);
        b4(0);
        break; // (all jumps are filled in by link_jumps)
    case K_JMP:
        b1(0xE9);
        b4(0);
        break;
    case K_CALL:
        b1(0xE8);
        b4(0);
        break;
    case K_RET:
        if (imm)
            b1(0xC2), b1((u32)imm), b1((u32)imm >> 8);
        else
            b1(0xC3);
        break;
    case K_LEAVE: b1(0xC9); break;
    case K_PUSH16:
        b1(0x66);
        if (r > 7) b1(0x41);
        b1(0x50u | (r & 7));
        break;
    case K_POP16:
        b1(0x66);
        if (r > 7) b1(0x41);
        b1(0x58u | (r & 7));
        break;
    case K_NOP: b1(0x90); break;
    case K_SLOT:
        for (int i = 0; i < 8; i++) b1(0x90);
        break;
    case K_INT3: b1(0xCC); break;
    case K_TAIL:
        b1(0xE9);
        b4(0);
        break;
    }
    o->len = (u8)(nbytes - (int)o->at);
    return o;
}
static void drop_last(void) {
    nop_--;
    nbytes = (int)op[nop_].at;
}
static void link_jumps(void) {
    memset(op_at, 0, sizeof op_at);
    for (int i = 0; i < nop_; i++) {
        op_at[op[i].at] = (u16)(i + 1);
        if (op[i].to >= 0 || op[i].kind == K_TAIL) {
            u32 to = op[i].kind == K_TAIL ? tail_at : op[op[i].to].at, end = op[i].at + op[i].len, v = to - end;
            if (op[i].kind == K_PUSHI) v = (u32)base + to; // the address of an instruction
            for (int k = 0; k < 4; k++) text[end - 4 + (u32)k] = (u8)(v >> 8 * k);
            if (op[i].kind == K_PUSHI) op[i].imm = (i32)v;
        }
    }
}

// ---- The model ----
typedef struct {
    u64 r[16], f;
    u8 *m;
    u8 perm[WPAGES];
} State; // perm: 0 may be written, 1 missing, 2 read-only
typedef struct {
    u8 vector, err;
    u32 writes;
    int i;
    u64 rip, cr2;
    State s;
} Event;
typedef struct {
    u64 at, old, now;
    u8 n;
} Write;
static Event ev[64];
static Write wr[2 * OPS];
static int nev, nwr, next_op, ring;
static u64 fault_at, end_rip;
static u32 fault_err;
static bool interrupts, looped;
static int self_page;          // the stack page the program is on, or -1
static u32 self_from, self_to; // its place there
enum { OK, FAULT, BAD, END };
static int may(const State *s, u64 a, u32 n, bool w) {
    if (a < WIN + 16 || a + n > WIN + WBYTES - 16) return BAD;
    for (u64 p = a;;) {
        int k = s->perm[(p - WIN) >> 12];
        if (k == 1 || (k == 2 && w)) {
            fault_at = p;
            fault_err = (u32)(k == 2) | (u32)w << 1 | (ring ? 4u : 0u);
            return FAULT;
        }
        if (!(((a + n - 1) ^ p) >> 12)) break;
        p = (p | 4095) + 1;
    }
    return OK;
}
static u64 get(const State *s, u64 a, u32 n) {
    u64 v = 0;
    for (u32 i = 0; i < n; i++) v |= (u64)s->m[a - WIN + i] << 8 * i;
    return v;
}
static bool slot_code(u64 v) {
    return v == 0x9090909090909090ULL || (v & 0xFFFFFFFF00FFFFFFULL) == 0x90909090005B8D48ULL;
}                                                        // 8 nops, or lea n(%rbx), %rbx and 4 nops
static int put_ok(const State *s, u64 a, u32 n, u64 v) { // may this be stored there, as far as the program's own instructions go?
    int x = may(s, a, n, true);
    if (x || self_page < 0) return x;
    u64 lo = WIN + (u64)self_page * 4096 + self_from, hi = WIN + (u64)self_page * 4096 + self_to;
    if (a + n <= lo || a >= hi) return OK;
    u32 o = (u32)(a - lo);
    return a >= lo && n == 8 && o < BYTES && op_at[o] && op[op_at[o] - 1].kind == K_SLOT && slot_code(v) ? OK : BAD;
}
static void put_(State *s, u64 a, u32 n, u64 v) {
    if (nwr < 2 * OPS) wr[nwr++] = (Write){a, get(s, a, n), n == 8 ? v : v & ((1ULL << 8 * n) - 1), (u8)n};
    for (u32 i = 0; i < n; i++) s->m[a - WIN + i] = (u8)(v >> 8 * i);
}
static u64 sums(State *s, u64 a, u64 b, u32 c, int bits, bool sub) { // a + b + c or a - b - c, and all the flags
    u64 mask = bits == 64 ? ~0ULL : (1ULL << bits) - 1, top = 1ULL << (bits - 1);
    a &= mask;
    b &= mask;
    u64 r = (sub ? a - b - c : a + b + c) & mask;
    u64 carries = sub ? (~a & b) | (~(a ^ b) & r) : (a & b) | ((a | b) & ~r);
    u64 over = sub ? (a ^ b) & (a ^ r) : ~(a ^ b) & (a ^ r);
    u32 low = (u32)r & 0xFF;
    low ^= low >> 4;
    low ^= low >> 2;
    low ^= low >> 1;
    s->f = (carries & top ? CF : 0) | (low & 1 ? 0 : PF) | ((a ^ b ^ r) & 16) | (r ? 0 : ZF) | (r & top ? SF : 0) | (over & top ? OF : 0);
    return r;
}
static bool holds(u64 f, int cc) {
    bool c = f & CF, z = f & ZF, n = f & SF, o = f & OF, p = f & PF, v = false;
    switch (cc >> 1) {
    case 0: v = o; break;
    case 1: v = c; break;
    case 2: v = z; break;
    case 3: v = c || z; break;
    case 4: v = n; break;
    case 5: v = p; break;
    case 6: v = n != o; break;
    case 7: v = z || n != o; break;
    }
    return v != (bool)(cc & 1);
}
static int go_to(u64 v) { // a return
    if (v >= base && v < base + (u32)nbytes && op_at[v - base]) {
        next_op = op_at[v - base] - 1;
        return OK;
    }
    u64 stubs = STUB + (looped ? 4096 : 0);
    if (v >= stubs && v < stubs + 4096 && !(v & 15)) {
        end_rip = v + 1;
        return END;
    }
    return BAD;
}
// One instruction. Nothing has changed if this gives FAULT or BAD.
static int step(State *s, int i) {
    const Op *o = &op[i];
    u64 sp = s->r[SP], v, e;
    int x;
    next_op = i + 1;
#define CAN_READ(a, n)                                                                                                                     \
    if ((x = may(s, a, n, false))) return x
#define CAN_WRITE(a, n, v)                                                                                                                 \
    if ((x = put_ok(s, a, n, v))) return x
#define RSP_OK(v)                                                                                                                          \
    if ((v) < WIN + 64 || (v) > WIN + WBYTES - 64) return BAD
    switch (o->kind) {
    case K_PUSH: v = s->r[o->r]; goto push;
    case K_PUSHI: v = (u64)(i64)o->imm; goto push;
    case K_PUSHF: v = s->f | 2 | (interrupts ? 0x200 : 0); goto push;
    case K_PUSHM:
        CAN_READ(sp + (i64)o->imm, 8);
        v = get(s, sp + (i64)o->imm, 8);
        goto push;
    case K_CALL:
        v = base + o->at + o->len;
        next_op = o->to;
        goto push;
    push:
        CAN_WRITE(sp - 8, 8, v);
        put_(s, sp - 8, 8, v);
        s->r[SP] = sp - 8;
        return OK;
    case K_POP:
        CAN_READ(sp, 8);
        v = get(s, sp, 8);
        if (o->r == SP) RSP_OK(v);
        s->r[SP] = sp + 8;
        s->r[o->r] = v;
        return OK;
    case K_POPM:
        CAN_READ(sp, 8);
        v = get(s, sp, 8);
        e = sp + 8 + (i64)o->imm;
        CAN_WRITE(e, 8, v);
        put_(s, e, 8, v);
        s->r[SP] = sp + 8;
        return OK;
    case K_MOVSP: s->r[o->r] = sp; return OK;
    case K_ADD:
        RSP_OK(sp + (i64)o->imm);
        s->r[SP] = sums(s, sp, (u64)(i64)o->imm, 0, 64, false);
        return OK;
    case K_SUB:
        RSP_OK(sp - (i64)o->imm);
        s->r[SP] = sums(s, sp, (u64)(i64)o->imm, 0, 64, true);
        return OK;
    case K_LEASP:
        RSP_OK(sp + (i64)o->imm);
        s->r[SP] = sp + (i64)o->imm;
        return OK;
    case K_SETSP:
        RSP_OK(s->r[o->r]);
        s->r[SP] = s->r[o->r];
        return OK;
    case K_SETSPI: s->r[SP] = (u64)(i64)o->imm; return OK;
    case K_LOAD:
        CAN_READ(sp + (i64)o->imm, 8);
        s->r[o->r] = get(s, sp + (i64)o->imm, 8);
        return OK;
    case K_STORE:
        CAN_WRITE(sp + (i64)o->imm, 8, s->r[o->r]);
        put_(s, sp + (i64)o->imm, 8, s->r[o->r]);
        return OK;
    case K_ALU: {
        int n = o->imm & 8 ? 32 : 64, k = o->imm & 7;
        u64 r = sums(s, s->r[o->q], s->r[o->r], k == 2 || k == 3 ? (u32)(s->f & CF) : 0, n, k == 1 || k >= 3);
        if (k != 4) s->r[o->q] = r;
        return OK;
    }
    case K_INC:
    case K_DEC: {
        u64 c = s->f & CF;
        s->r[o->r] = sums(s, s->r[o->r], 1, 0, 64, o->kind == K_DEC);
        s->f = (s->f & ~(u64)CF) | c;
        return OK;
    }
    case K_NEG: s->r[o->r] = sums(s, 0, s->r[o->r], 0, 64, true); return OK;
    case K_LEA: s->r[o->r] = s->r[o->q] + (i64)o->imm; return OK;
    case K_SETCC: s->r[o->r] = (s->r[o->r] & ~0xFFULL) | holds(s->f, o->q); return OK;
    case K_CARRY: s->f = o->q == 2 ? s->f ^ CF : (s->f & ~(u64)CF) | o->q; return OK;
    case K_JCC:
        if (holds(s->f, o->q)) next_op = o->to;
        return OK;
    case K_JMP: next_op = o->to; return OK;
    case K_RET:
        CAN_READ(sp, 8);
        RSP_OK(sp + 8 + (u64)o->imm);
        if ((x = go_to(get(s, sp, 8))) == BAD) return BAD;
        s->r[SP] = sp + 8 + (u64)o->imm;
        return x;
    case K_LEAVE:
        RSP_OK(s->r[BP]);
        CAN_READ(s->r[BP], 8);
        v = s->r[BP];
        s->r[BP] = get(s, v, 8);
        s->r[SP] = v + 8;
        return OK;
    case K_PUSH16:
        CAN_WRITE(sp - 2, 2, s->r[o->r]);
        put_(s, sp - 2, 2, s->r[o->r]);
        s->r[SP] = sp - 2;
        return OK;
    case K_POP16:
        CAN_READ(sp, 2);
        s->r[o->r] = (s->r[o->r] & ~0xFFFFULL) | get(s, sp, 2);
        s->r[SP] = sp + 2;
        return OK;
    case K_NOP: return OK;
    case K_SLOT:
        v = get(s, WIN + (u64)self_page * 4096 + self_from + o->at, 8);
        if ((u8)v == 0x48) s->r[BX] += (u64)(i64)(i8)(v >> 24);
        return OK;
    case K_INT3: end_rip = base + o->at + 1; return END;
    case K_TAIL: return END;
    }
    return BAD;
}

// ---- Making programs ----
static State start_state, now;
static u8 first[WBYTES] __attribute__((aligned(64))), work[WBYTES] __attribute__((aligned(64))),
    seen_mem[WBYTES] __attribute__((aligned(64)));
static int any_reg(void) {
    int r = (int)rnd(16);
    return r == SP && !one_in(4) ? AX : r;
}
static int plain_reg(void) {
    int r;
    do r = (int)rnd(16);
    while (r == SP);
    return r;
}
static i64 some_offset(void) { return 8 * (i64)rnd(one_in(4) ? 200 : 20) - (one_in(3) ? 64 : 0); }
static i64 some_change(void) {
    if (one_in(30)) return (i64)rnd(64);
    switch (rnd(12)) {
    case 0: return 0x80;
    case 1: return 0x100;
    case 2: return 0x108;
    case 3: return 0xF8;
    case 4: return 0xFF8;
    case 5: return 0x1000;
    case 6: return 0x1008;
    case 7: return -8 * (i64)rnd(40);
    default: return 8 * (i64)rnd(24);
    }
}
static void random_op(bool mostly_stack) {
    static const u8 stack[] = {K_PUSH, K_PUSH, K_PUSH, K_PUSH, K_PUSHI, K_POP, K_POP, K_POP, K_POP, K_MOVSP, K_ADD, K_SUB};
    static const u8 others[] = {K_LEASP, K_SETSP, K_LOAD, K_LOAD, K_STORE, K_STORE, K_PUSHM, K_POPM, K_ALU, K_ALU, K_ALU, K_ALU, K_INC,
        K_DEC, K_NEG, K_LEA, K_SETCC, K_SETCC, K_PUSHF, K_PUSHF, K_CARRY, K_LEAVE, K_PUSH16, K_POP16, K_NOP};
    int k = mostly_stack ? stack[rnd(sizeof stack)] : others[rnd(sizeof others)];
    int form = one_in(4) ? 0x80 : 0;
    switch (k) {
    case K_PUSH:
    case K_POP: add_op(k, one_in(12) ? any_reg() : plain_reg(), 0, 0); break;
    case K_PUSHI:
        add_op(k, 0, form,
            one_in(2)   ? (i64)(STUB + (looped ? 4096 : 0) + 16 * rnd(256))
            : one_in(2) ? (i64)(i8)rnd(256)
                        : (i64)(i32)rnd(~0u));
        break;
    case K_MOVSP: add_op(k, plain_reg(), (int)rnd(2), 0); break;
    case K_ADD:
    case K_SUB: add_op(k, 0, form, some_change()); break;
    case K_LEASP: add_op(k, 0, 0, some_change()); break;
    case K_SETSP: add_op(k, plain_reg(), 0, 0); break;
    case K_LOAD:
    case K_STORE:
    case K_PUSHM:
    case K_POPM: add_op(k, plain_reg(), 0, some_offset()); break;
    case K_ALU: add_op(k, plain_reg(), plain_reg(), (i64)(rnd(5) | (one_in(4) ? 8 : 0))); break;
    case K_LEA: add_op(k, plain_reg(), any_reg(), (i64)rnd(400) - 200); break;
    case K_SETCC: add_op(k, plain_reg(), (int)rnd(16), 0); break;
    case K_CARRY: add_op(k, 0, (int)rnd(3), 0); break;
    default: add_op(k, plain_reg(), 0, 0); break;
    }
}
// Anything goes, as long as rsp stays on the stack: each instruction is tried on the model as it is made.
static void make_random(void) {
    int n = 4 + (int)rnd(one_in(3) ? 60 : 20);
    u32 mostly = 5 + rnd(95);
    while (n-- > 0 && nbytes < BYTES - 300 && nop_ < OPS - 60) {
        if (one_in(14)) { // over a few instructions, or not
            int at = nop_, cc = (int)rnd(16), skip = 1 + (int)rnd(5);
            add_op(K_JCC, 0, cc, 0);
            if (holds(now.f, cc))
                while (skip--) random_op(rnd(100) < mostly);
            else
                while (skip--) {
                    random_op(rnd(100) < mostly);
                    if (step(&now, nop_ - 1) != OK) drop_last();
                }
            op[at].to = nop_;
            continue;
        }
        if (one_in(25) && put_ok(&now, now.r[SP] - 8, 8, 0) == OK) { // a call just for the address, or a return to an address pushed before
            int at = nop_, how = (int)rnd(3), lost = (int)rnd(3);
            if (how == 0) {
                add_op(K_CALL, 0, 0, 0);
                op[at].to = at + 1;
                u64 v = base + op[at].at + op[at].len;
                put_(&now, now.r[SP] - 8, 8, v);
                now.r[SP] -= 8;
                continue;
            }
            add_op(how == 1 ? K_PUSHI : K_CALL, 0, 0x80, 0);
            // (the value the model sees now isn't final; it's gone from the registers' way at once: the return takes it)
            if (how == 1) {
                for (int k = (int)rnd(4); k > 0; k--) {
                    int r = plain_reg();
                    add_op(K_PUSH, r, 0, 0);
                    add_op(K_POP, r, 0, 0);
                }
                add_op(K_RET, 0, 0, 0);
                while (lost--) random_op(one_in(2));
                op[at].to = nop_;
            } else { // forward to a function that is just a return, behind which the program goes on
                int over = nop_;
                add_op(K_JMP, 0, 0, 0);
                while (lost--) random_op(one_in(2));
                op[at].to = nop_;
                add_op(K_RET, 0, 0, 0);
                op[over].to = nop_;
            }
            now.m[now.r[SP] - 8 - WIN] = 1; // (that slot isn't a stub's address any more)
            continue;
        }
        if (one_in(9)) { // the end, when there's an address to return to
            u64 a = now.r[SP];
            if (may(&now, a, 8, false) == OK) {
                u64 v = get(&now, a, 8), stubs = STUB + (looped ? 4096 : 0);
                if (v >= stubs && v < stubs + 4096 && !(v & 15)) {
                    add_op(K_RET, 0, 0, one_in(3) ? (i64)(8 * rnd(8)) : 0);
                    return;
                }
            }
        }
        random_op(rnd(100) < mostly);
        if (step(&now, nop_ - 1) != OK) drop_last();
    }
    add_op(looped ? K_TAIL : K_INT3, 0, 0, 0);
}
// Functions the way compilers make them, calling each other.
static struct {
    int from;
    bool args;
} calls[8];
static int ncalls;
static void make_body(int n, u32 keep, int depth) { // leaves rsp as it finds it
    while (n-- > 0) {
        int r;
        do r = plain_reg();
        while (keep >> r & 1);
        switch (rnd(9)) {
        case 0: add_op(K_LOAD, r, 0, 8 * (i64)rnd(24)); break;
        case 1: add_op(K_STORE, plain_reg(), 0, 8 * (i64)rnd(4)); break;
        case 2:
        case 3: add_op(K_ALU, plain_reg(), r, (i64)rnd(5)); break;
        case 4: add_op(K_LEA, r, any_reg(), (i64)rnd(100)); break;
        case 5: add_op(K_SETCC, r, (int)rnd(16), 0); break;
        case 6:
            add_op(K_PUSH, plain_reg(), 0, 0);
            if (one_in(2)) add_op(K_LEA, r, plain_reg(), 5);
            add_op(K_POP, r, 0, 0);
            break;
        case 7:
            add_op(K_PUSHF, 0, 0, 0);
            add_op(K_POP, r, 0, 0);
            break;
        case 8:
            if (ncalls < 5 && depth < 3) { // sometimes with arguments that the callee takes away
                int args = one_in(3) ? 1 + (int)rnd(3) : 0;
                for (int k = 0; k < args; k++)
                    if (one_in(3))
                        add_op(K_PUSHI, 0, 0, (i64)(i8)rnd(256));
                    else
                        add_op(K_PUSH, plain_reg(), 0, 0);
                calls[ncalls].from = nop_;
                calls[ncalls++].args = args;
                add_op(K_CALL, args, 0, 0);
            }
            break;
        }
    }
}
static void make_function(int args, int depth) {
    static const u8 saved[] = {BX, BP, SI, DI, 12, 13, 14, 15, AX, CX, 8};
    int list[12], n = (int)rnd(10), form = one_in(4) ? 0x80 : 0;
    i64 frame = one_in(4) ? 0 : one_in(3) ? 8 * (i64)rnd(80) : 0x20 + 8 * (i64)rnd(3);
    bool pointer = n && one_in(4);
    u32 keep = 1u << SP;
    if (one_in(4)) add_op(K_STORE, plain_reg(), 0, 8 + 8 * (i64)rnd(3)); // the way Windows saves the first ones
    if (one_in(5)) add_op(K_MOVSP, AX, 0, 0);
    if (one_in(8))
        add_op(K_PUSHI, 0, 0, (i64)(i8)rnd(256)), list[0] = CX;
    else
        list[0] = -1;
    for (int k = 0; k < n; k++) {
        list[k + 1] = pointer && !k ? BP : saved[rnd(sizeof saved)];
        add_op(K_PUSH, list[k + 1], 0, 0);
        if (pointer && !k) {
            add_op(K_MOVSP, BP, (int)rnd(2), 0);
            keep |= 1u << BP;
        }
    }
    if (pointer)
        for (int k = 1; k < n; k++)
            if (list[k + 1] == BP) list[k + 1] = SI; // (rbp comes back from its own slot; which register gets the others doesn't matter)
    if (frame) add_op(K_SUB, 0, form, frame);
    make_body((int)rnd(8), keep, depth);
    if (pointer && one_in(2))
        add_op(K_LEASP, 0, 0, frame); // (stands for lea rsp, [rbp - n])
    else if (frame) {
        add_op(K_ADD, 0, form, frame);
        if (one_in(4)) add_op(K_SETCC, AX, (int)rnd(16), 0);
    }
    if (pointer && one_in(4) && n == 1)
        add_op(K_LEAVE, 0, 0, 0);
    else
        for (int k = n; k > 0; k--) {
            add_op(K_POP, list[k], 0, 0);
            if (one_in(12)) add_op(K_NOP, 0, 0, 0);
        }
    if (list[0] >= 0) add_op(K_POP, CX, 0, 0);
    if (one_in(6)) {
        add_op(K_PUSHF, 0, 0, 0);
        add_op(K_POP, DX, 0, 0);
    } // are the flags of the last add right?
    add_op(K_RET, 0, 0, 8 * args);
}
static void make_functions(void) {
    ncalls = 0;
    make_function(0, 0);
    for (int k = 0; k < ncalls; k++) {
        if (one_in(3)) add_op(K_NOP, 0, 0, 0);
        op[calls[k].from].to = nop_;
        make_function(op[calls[k].from].r, k + 1);
    }
}
// Pushes onto the instructions ahead.
static void make_self(void) {
    int slots = 1 + (int)rnd(4), n = 1 + (int)rnd((u32)slots), at;
    for (int k = (int)rnd(4); k > 0; k--) {
        add_op(K_PUSH, 8 + (int)rnd(6), 0, 0);
        if (one_in(3)) add_op(K_POP, AX, 0, 0);
    }
    at = nop_;
    add_op(K_SETSPI, 0, 0, 0);
    if (one_in(3)) add_op(K_MOVSP, DX, 0, 0);
    for (int k = 0; k < n; k++) {
        add_op(K_PUSH, 8 + (int)rnd(6), 0, 0);
        if (one_in(6)) {
            add_op(K_POP, CX, 0, 0);
            add_op(K_PUSH, 8 + (int)rnd(6), 0, 0);
        }
    }
    if (one_in(3)) add_op(K_MOVSP, SI, 1, 0);
    if (one_in(4)) add_op(K_ADD, 0, 0, 8 * n);
    for (int k = (int)rnd(4); k > 0; k--)
        if (one_in(2))
            add_op(K_NOP, 0, 0, 0);
        else
            add_op(K_LEA, DI, DI, 3);
    int first_slot = nop_;
    for (int k = 0; k < slots; k++) add_op(K_SLOT, 0, 0, 0);
    int to = first_slot + n + (int)rnd((u32)(slots - n) + 1);
    op[at].imm = (i32)(WIN + (u64)self_page * 4096 + self_from + op[first_slot].at + 8 * (u32)(to - first_slot));
    for (int k = 0; k < 4; k++) text[op[at].at + 3 + (u32)k] = (u8)((u32)op[at].imm >> 8 * k);
    add_op(K_SETSP, BP, 0, 0);
    for (int k = (int)rnd(5); k > 0; k--) add_op(K_POP, 8 + (int)rnd(6), 0, 0);
    if (one_in(2))
        add_op(K_RET, 0, 0, 0);
    else
        add_op(K_INT3, 0, 0, 0);
}

// ---- Running them ----
static u64 root_, code_pa, plain_pa, table_pa, small_pa, back_pa, ctl_pa, extra_pa;
static u32 cursor; // in the code pages
static u64 frame_of[WPAGES];
static State trace_[OPS + 8];
static u32 trace_writes[OPS + 8];
static bool traced[OPS + 8];
static u16 path[OPS + 8], live_at[OPS + 8]; // the instructions in the order they ran; the flags that are read from each one on
static int npath;
static u64 end_live;
static u32 flags_read(const Op *o) {
    static const u16 of[] = {OF, CF, ZF, CF | ZF, SF, PF, SF | OF, ZF | SF | OF};
    switch (o->kind) {
    case K_JCC:
    case K_SETCC: return of[o->q >> 1];
    case K_PUSHF: return STATUS;
    case K_ALU: return (o->imm & 7) == 2 || (o->imm & 7) == 3 ? CF : 0;
    case K_CARRY: return o->q == 2 ? CF : 0;
    }
    return 0;
}
static u32 flags_written(const Op *o) {
    switch (o->kind) {
    case K_ADD:
    case K_SUB:
    case K_ALU:
    case K_NEG: return STATUS;
    case K_INC:
    case K_DEC: return STATUS & ~CF;
    case K_CARRY: return CF;
    }
    return 0;
}
static volatile bool running, failed;
static int seen_events, programs, shown;
static u64 lower, total_events, total_ticks, inside_ticks, kinds_of[5], rejected, members;
static void listing(void) {
    kprintf("  program %d, ring %d, at %x%s\n", (u64)programs, (u64)ring, base,
        looped           ? ", looped"
        : self_page >= 0 ? ", on its own stack page"
                         : "");
    for (int i = 0; i < nop_; i++)
        kprintf("   %x %s r%d q%d %s%x\n", base + op[i].at, names[op[i].kind], (u64)op[i].r, (u64)op[i].q, op[i].imm < 0 ? "-" : "",
            (u64)(op[i].imm < 0 ? -(i64)op[i].imm : op[i].imm));
}
static u64 *reg_of(Frame *f, int r) {
    switch (r) {
    case 0: return &f->rax;
    case 1: return &f->rcx;
    case 2: return &f->rdx;
    case 3: return &f->rbx;
    case 4: return &f->rsp;
    case 5: return &f->rbp;
    case 6: return &f->rsi;
    case 7: return &f->rdi;
    case 8: return &f->r8;
    case 9: return &f->r9;
    case 10: return &f->r10;
    case 11: return &f->r11;
    case 12: return &f->r12;
    case 13: return &f->r13;
    case 14: return &f->r14;
    default: return &f->r15;
    }
}
static u8 *real(u64 a) { return (u8 *)phys(frame_of[(a - WIN) >> 12]) + (a & 4095); }
static int differs(Frame *f, const State *s, u64 flags) { // -1: not at all
    for (int r = 0; r < 16; r++)
        if (*reg_of(f, r) != s->r[r]) return r;
    if ((f->rflags ^ s->f) & flags) return 16;
    return -1;
}
static struct {
    u64 rip, rsp, rax, flags;
    u32 program;
} before[4]; // the last interrupts, wherever they came
static u64 now_vector;
static int now_op;
static void fail(const char *what, u64 got, u64 want) {
    if (ALL) {
        if (!failed)
            kprintf("fail %d %s: %x instead of %x at vector %d instruction %d %s\n", (u64)programs, what, got, want, now_vector,
                (u64)(u32)now_op, now_op >= 0 ? names[op[now_op].kind] : "end");
        failed = true;
        fails++;
        return;
    }
    if (!failed && shown++ < 4) {
        kprintf("FAIL %s: %x instead of %x\n", what, got, want);
        listing();
    }
    failed = true;
    fails++;
}
static void tell(Frame *f, const State *s) { // all about an interrupt or fault that isn't where or how it should be
    kprintf("vector %d at %x, event %d; registers that differ:", f->vector, f->rip, (u64)seen_events);
    if (s)
        for (int r = 0; r < 16; r++)
            if (*reg_of(f, r) != s->r[r]) kprintf(" %d: %x not %x", (u64)r, *reg_of(f, r), s->r[r]);
    kprintf("; flags %x, %x\n", f->rflags & STATUS, s ? s->f : 0);
    for (int k = 0; k <= npath; k++) {
        const State *t = k < npath ? &trace_[path[k]] : &ev[nev - 1].s;
        bool same = true;
        for (int r = 0; r < 16; r++) same &= *reg_of(f, r) == t->r[r];
        if (same && k < npath)
            kprintf(" these registers are those of instruction %d, at %x\n", (u64)path[k], base + op[path[k]].at);
        else if (same)
            kprintf(" these registers are those of the end, at %x\n", ev[nev - 1].rip - 1);
    }
    kprintf(" registers:");
    for (int r = 0; r < 16; r++) kprintf(" %x", *reg_of(f, r));
    kprintf("\n end's:    ");
    for (int r = 0; r < 16; r++) kprintf(" %x", ev[nev - 1].s.r[r]);
    kprintf("\n stack from rsp - 40:");
    for (int k = -5; k < 3; k++) {
        u64 v = 0, a = f->rsp + 8 * (u64)(i64)k;
        if (a >= WIN && a + 8 <= WIN + WBYTES && (a & 4095) <= 4088) memcpy(&v, real(a), 8);
        kprintf(" %x", v);
    }
    kprintf("\n");
    for (int k = 0; k < 4; k++)
        kprintf(" interrupt %d before: rip %x rsp %x rax %x flags %x, program %d\n", (u64)k, before[k].rip, before[k].rsp, before[k].rax,
            before[k].flags, (u64)before[k].program);
}
static void check_regs(Frame *f, const State *s, u64 flags, int i) {
    int d = differs(f, s, flags);
    now_vector = f->vector;
    now_op = i;
    if (d < 0) return;
    if (!ALL && !failed && shown < 4) tell(f, s);
    fail("state", d == 16 ? f->rflags & flags : *reg_of(f, d), d == 16 ? s->f & flags : s->r[d]);
}
static void check_memory(int writes) { // all of the stack, with the first so many stores done
    static int done;                   // (seen_mem has these)
    if (!seen_events) done = 0;
    for (; done < writes; done++)
        for (u32 k = 0; k < wr[done].n; k++) seen_mem[wr[done].at - WIN + k] = (u8)(wr[done].now >> 8 * k);
    for (int p = 0; p < WPAGES; p++) {
        u64 *a = phys(frame_of[p]), *b = (u64 *)(seen_mem + p * 4096);
        for (int k = 0; k < 512; k++)
            if (a[k] != b[k]) {
                if (!failed && shown < 4) kprintf("at %x, after %d stores:\n", WIN + (u64)p * 4096 + (u64)k * 8, (u64)writes);
                fail("stack", a[k], b[k]);
                return;
            }
    }
}
static void on_tick(Frame *f) {
    total_ticks++;
    before[3] = before[2];
    before[2] = before[1];
    before[1] = before[0];
    before[0].rip = f->rip;
    before[0].rsp = f->rsp;
    before[0].rax = f->rax;
    before[0].flags = f->rflags;
    before[0].program = (u32)programs;
    if (!running || f->rip < base || f->rip >= base + op[nop_ - 1].at + op[nop_ - 1].len) return;
    int i = op_at[f->rip - base];
    if (!i) {
        if (shown < 4) tell(f, 0);
        fail("interrupt inside an instruction", f->rip, base);
        return;
    }
    i--;
    inside_ticks++;
    if (!traced[i]) {
        if (shown < 4) tell(f, 0);
        fail("interrupt where the program doesn't come by", f->rip, base);
        return;
    }
    if (op[i].kind == K_TAIL) return;
    check_regs(f, &trace_[i], live_at[i], i);
    int n = (int)trace_writes[i];
    for (int w = n - 1; w >= 0 && w >= n - 6; w--) { // the last stores are there
        bool over = false;
        for (int l = w + 1; l < n; l++) over |= wr[l].at < wr[w].at + wr[w].n && wr[w].at < wr[l].at + wr[l].n;
        u64 v = 0;
        memcpy(&v, real(wr[w].at), 1);
        if (over || (wr[w].at & 4095) + wr[w].n > 4096) continue;
        v = 0;
        memcpy(&v, real(wr[w].at), wr[w].n);
        if (v != wr[w].now) {
            if (!failed && shown < 4) kprintf("at instruction %d, store %d of %d:\n", (u64)i, (u64)w, (u64)n);
            fail("a store before an interrupt", v, wr[w].now);
            return;
        }
    }
    if (n < nwr && (wr[n].at & 4095) + wr[n].n <= 4096) { // and the next one isn't yet
        u64 v = 0;
        memcpy(&v, real(wr[n].at), wr[n].n);
        if (v != wr[n].old) {
            if (!failed && shown < 4) kprintf("at instruction %d, store %d:\n", (u64)i, (u64)n);
            fail("a store after an interrupt", v, wr[n].old);
        }
    }
}
static bool two; // processors: the second one sends the interrupts, as there is no tick then
static volatile u32 second_go, storm;
static struct {
    u16 limit;
    u64 base;
} __attribute__((packed)) gdt_at, idt_at;
void trap_dispatch(Frame *f) {
    if (f->vector == 32) {
        if (two) apic_wr(0xB0, 0);
        on_tick(f);
        if (failed && running) goto out;
        return;
    }
    if (!running) {
        project_trap(f);
        return;
    }
    {
        Event *e = &ev[seen_events];
        u64 cr2 = f->vector == 14 ? read_cr2() : 0;
        if (OLD && seen_events < nev && cr2 && cr2 + 8 == e->cr2 && cr2 >> 12 == e->cr2 >> 12) cr2 += 8, lower++;
        if (seen_events >= nev || f->vector != e->vector || f->rip != e->rip || cr2 != e->cr2 || (f->vector == 14 && f->err != e->err)) {
            if (!failed && shown < 4)
                kprintf("event %d of %d: vector %d err %x rip %x cr2 %x rsp %x; expected vector %d err %x rip %x cr2 %x rsp %x\n",
                    (u64)seen_events, (u64)nev, f->vector, f->err, f->rip, cr2, f->rsp, (u64)e->vector, (u64)e->err, e->rip, e->cr2,
                    e->s.r[SP]);
            fail("event", f->rip, e->rip);
            goto out;
        }
        check_regs(f, &e->s,
            e->i < 0 ? end_live : live_at[e->i] | (!FAST && op[e->i].kind >= K_LOAD && op[e->i].kind <= K_POPM ? STATUS : 0),
            e->i); // (strict mode: every flag at an explicit memory operand)
        check_memory((int)e->writes);
        seen_events++;
        total_events++;
        if (failed || f->vector != 14) goto out;
        u64 page = (cr2 - WIN) >> 12;
        *pte_slot(root_, cr2, true) = frame_of[page] | P | W | U | NX;
        if (e->err & 1 || (cr2 & 0x40)) invlpg(cr2); // (a page that wasn't there needs none)
        return;
    }
out:
    running = false;
    return_from_user();
}
extern void enter(Frame *f);
__asm__(
    ".text\n.globl _enter\n_enter:\n pushq %rbx\n pushq %rbp\n pushq %r12\n pushq %r13\n pushq %r14\n pushq %r15\n movq %rsp, %gs:16\n movq %rdi, %rsp\n testb $3, 144(%rsp)\n jz 1f\n swapgs\n"
    "1: popq %r15\n popq %r14\n popq %r13\n popq %r12\n popq %r11\n popq %r10\n popq %r9\n popq %r8\n popq %rdi\n popq %rsi\n popq %rbp\n popq %rdx\n popq %rcx\n popq %rbx\n popq %rax\n addq $16, %rsp\n iretq\n"
    ".globl _call_small\n_call_small:\n callq *%rdi\n ret\n");
extern void call_small(u64 at);

// What a looped program has before and after the part under test: fill the stack, set the registers; count down without touching a flag.
static u32 head_len, fill_from, fill_words; // the part of the stack that the program changes
static void looped_head(u64 at) {
    int n = nbytes;
    (void)at;
    static const u8 fill[] = {0xFC, 0x48, 0xC7, 0xC6};
    for (int i = 0; i < 4; i++) b1(fill[i]);
    b4((u32)BACK + fill_from); // cld; mov $BACK, %rsi
    b1(0x48);
    b1(0xC7);
    b1(0xC7);
    b4((u32)WIN + fill_from);
    b1(0xB9);
    b4(fill_words);
    b1(0xF3);
    b1(0x48);
    b1(0xA5); // mov $WIN, %rdi; mov $n, %ecx; rep movsq
    b1(0x48);
    b1(0xC7);
    b1(0xC4);
    b4((u32)CTL + 64); // mov $CTL + 64, %rsp
    static const u8 pops[] = {15, 14, 13, 12, 11, 10, 9, 8, DI, SI, BP, DX, CX, BX, AX};
    for (int i = 0; i < 15; i++) {
        if (pops[i] > 7) b1(0x41);
        b1(0x58u | (pops[i] & 7));
    }
    b1(0x9D);
    b1(0x5C); // popf; pop %rsp
    head_len = (u32)(nbytes - n);
}
static void looped_tail(void) {
    tail_at = (u32)nbytes;
    b1(0x48);
    b1(0x89);
    b1(0x0C);
    b1(0x25);
    b4((u32)CTL + 8); // mov %rcx, CTL + 8
    b1(0x48);
    b1(0x8B);
    b1(0x0C);
    b1(0x25);
    b4((u32)CTL); // mov CTL, %rcx
    b1(0x48);
    b1(0x8D);
    b1(0x49);
    b1(0xFF); // lea -1(%rcx), %rcx
    b1(0x48);
    b1(0x89);
    b1(0x0C);
    b1(0x25);
    b4((u32)CTL); // mov %rcx, CTL
    b1(0xE3);
    b1(5);
    b1(0xE9);
    u32 back = 0u - (u32)(nbytes + 4) - head_len;
    b4(back); // jrcxz over; jmp head
    b1(0x48);
    b1(0x8B);
    b1(0x0C);
    b1(0x25);
    b4((u32)CTL + 8); // mov CTL + 8, %rcx
    b1(0xCC);
}

// The same few instructions right before the end of a page again and again: their block comes back to life each time, with its branch to
// the one it was linked to then. That one is dead, and its first word has to lead to what is there now.
static int start_len(int k) {
    static const u8 len[] = {1, 2, 4, 1, 5, 3};
    return len[k];
}
static bool make_start(int k) {
    switch (k) {
    case 0: add_op(K_PUSH, AX, 0, 0); break;
    case 1: add_op(K_PUSH, 15, 0, 0); break;
    case 2: add_op(K_SUB, 0, 0, 8); break;
    case 3: add_op(K_POP, CX, 0, 0); break;
    case 4:
        add_op(K_PUSH, AX, 0, 0);
        if (step(&now, 0) != OK) return false;
        add_op(K_SUB, 0, 0, 16);
        break;
    default: add_op(K_INC, BX, 0, 0); break;
    }
    if (step(&now, nop_ - 1) != OK) return false;
    for (int n = (int)rnd(3); n > 0; n--) {
        add_op(one_in(3) ? K_ADD : K_SUB, 0, one_in(4) ? 0x80 : 0, 8 * (i64)rnd(24));
        if (step(&now, nop_ - 1) != OK) drop_last();
    }
    make_random();
    return true;
}
static bool one_program(
    int style) { // 0 random, 1 functions, 2 on its own stack page, 3 one of a few starts at the end of a page; looped as set
    interrupts = looped || one_in(2);
    // The stack's pages.
    u8 perm[WPAGES];
    int table = -1, small = -1;
    u32 code_at = cursor;
    self_page = -1;
    if (style == 2) {
        code_at = (cursor + 4095) & ~4095u;
        if (code_at + 4096 > CODE_PAGES * 4096) code_at = 0;
        self_page = 1 + (int)rnd(2);
        cursor = code_at + 4096;
    } else if (code_at + BYTES + 256 > CODE_PAGES * 4096)
        code_at = 0;
    int start = style == 3 ? (int)rnd(6) : 0;
    if (style == 3) code_at = 4096 * (1 + rnd(3)) - (u32)start_len(start);
    for (int p = 0; p < WPAGES; p++) {
        frame_of[p] = plain_pa + (u64)p * 4096;
        perm[p] = looped ? 0 : rnd(10) < 5 ? 0 : 1 + rnd(2);
        if (p == self_page)
            frame_of[p] = code_pa + code_at;
        else if (!looped && table < 0 && one_in(6)) {
            table = p;
            frame_of[p] = table_pa;
        } else if (!looped && small < 0 && one_in(6)) {
            small = p;
            frame_of[p] = small_pa;
        }
    }
    u64 sp = WIN + 4096 * (1 + rnd(WPAGES - 1)) + (one_in(3) ? 8 * (u64)rnd(200) : 8 * (u64)rnd(24));
    if (one_in(12)) sp += rnd(8);
    if (sp > WIN + WBYTES - 1024) sp -= 1024;
    // What's in them: addresses to return to.
    u64 stubs = STUB + (looped ? 4096 : 0);
    for (int p = 0; p < WPAGES; p++) {
        u64 *m = phys(frame_of[p]);
        u64 k = rnd(256);
        for (int i = 0; i < 512; i++) m[i] = stubs + 16 * ((k + (u64)i * 7) & 255);
    }
    State *s = &start_state;
    for (int r = 0; r < 16; r++)
        s->r[r] = one_in(3) ? stubs + 16 * rnd(256) : one_in(4) ? (sp & ~7ULL) + 8 * rnd(100) - 400 : one_in(6) ? (u64)rnd(3) - 1 : rnd64();
    s->r[SP] = sp;
    s->f = rnd64() & STATUS;
    if (style == 2) {
        for (int r = 8; r < 16; r++) s->r[r] = one_in(2) ? 0x9090909090909090ULL : 0x90909090005B8D48ULL | (u64)(1 + rnd(100)) << 24;
        s->r[BP] = WIN + 4096 * (u64)(one_in(2) ? 1 : 3) + 8 * rnd(100) + (self_page == 1 ? 2 * 4096 : 0) % (3 * 4096);
        if ((s->r[BP] - WIN) >> 12 == (u64)self_page) s->r[BP] = WIN + 0 * 4096 + 2048;
        self_from = 512 + 8 * rnd(200) + rnd(8);
        s->r[SP] = WIN + (u64)self_page * 4096 + (one_in(2) ? self_from - 8 * (1 + rnd(8)) : 3600 + 8 * rnd(40));
        base = CODE + code_at + self_from;
    } else
        base = CODE + code_at;
    // The program.
    nop_ = nbytes = 0;
    for (int p = 0; p < WPAGES; p++) memcpy(first + p * 4096, phys(frame_of[p]), 4096);
    if (small >= 0)
        for (int k = 0; k < 6; k++) {
            u32 o = (u32)(k < 3 ? (sp & 4095) - 100 + rnd(200) : rnd(4096)) & 4095;
            first[small * 4096 + o] = 0xC3;
            *((u8 *)phys(small_pa) + o) = 0xC3;
            ((u16 *)phys(ctl_pa))[1024 + k] = (u16)o;
        }
    u64 where = base;
    if (looped) {
        looped_head(base);
        base += head_len;
        nbytes = 0;
    } // (the program's own numbers start after the head)
    now = *s;
    now.m = work;
    memset(now.perm, 0, sizeof now.perm);
    memcpy(work, first, WBYTES);
    nwr = 0;
    int sp_page = self_page;
    self_page = -1;
    if (style == 0)
        make_random();
    else if (style == 1)
        make_functions();
    else if (style == 3 && !make_start(start))
        return false;
    self_page = sp_page;
    if (style == 2) make_self();
    if (looped) looped_tail();
    self_to = self_from + (u32)nbytes;
    if (nbytes > BYTES || (self_page >= 0 && self_to > 3500)) return false;
    link_jumps();
    if (self_page >= 0) {
        memcpy(first + self_page * 4096 + self_from, text, (unsigned)nbytes);
    }
    // What it has to do.
    now = *s;
    now.m = work;
    memcpy(work, first, WBYTES);
    memcpy(now.perm, perm, sizeof perm);
    nwr = nev = 0;
    memset(traced, 0, sizeof traced);
    int i = 0, steps = 0;
    bool again = false; // the same instruction once more, after its fault
    npath = 0;
    for (;; steps++) {
        if (steps > 3 * OPS || nev > 60 || i >= nop_) return false;
        if (!traced[i]) {
            traced[i] = true;
            path[npath++] = (u16)i;
            trace_[i] = now;
            trace_writes[i] = (u32)nwr;
        } else if (!again)
            return false; // the program came back to a place, by an address it had put on the stack itself: the notes below have room for
                          // one visit
        again = false;
        int r = step(&now, i);
        if (r == BAD) return false;
        if (r == FAULT) {
            ev[nev++] = (Event){14, (u8)fault_err, (u32)nwr, i, base + op[i].at, fault_at, now};
            now.perm[(fault_at - WIN) >> 12] = 0;
            again = true;
            continue;
        }
        if (r == END) {
            if (looped) end_rip = base + (u32)nbytes;
            ev[nev++] = (Event){3, 0, (u32)nwr, -1, end_rip, 0, now};
            break;
        }
        i = next_op;
    }
    if (table >= 0) // a store that is half on a page table and half on a page with code is left to QEMU's own emulator, which isn't here
        for (int w = 0; w < nwr; w++) {
            int p = (int)((wr[w].at - WIN) >> 12), q = (int)((wr[w].at + wr[w].n - 1 - WIN) >> 12);
            if (p != q && (p == table || q == table) && (p == small || q == small || p == self_page || q == self_page)) return false;
        }
    end_live = !OLD || (!looped && (end_rip < base || end_rip > base + (u32)nbytes)) ? STATUS : 0;
    u32 live = (u32)end_live;
    for (int k = npath - 1; k >= 0; k--) {
        const Op *o = &op[path[k]];
        live = (live & ~flags_written(o)) | flags_read(o);
        live_at[path[k]] = (u16)live;
    }
    // Into place.
    u8 *to = (u8 *)phys(code_pa + (where - CODE));
    if (looped) {
        u64 *c = phys(ctl_pa);
        c[0] = PASSES;
        static const u8 order[] = {15, 14, 13, 12, 11, 10, 9, 8, DI, SI, BP, DX, CX, BX, AX};
        for (int k = 0; k < 15; k++) c[8 + k] = s->r[order[k]];
        c[8 + 15] = s->f | 0x202;
        c[8 + 16] = s->r[SP];
        for (int p = 0; p < WPAGES; p++) memcpy(phys(back_pa + (u64)p * 4096), first + p * 4096, 4096);
        // the head was made before the program; make it again in front
        static u8 body[BYTES + 64];
        int n = nbytes;
        memcpy(body, text, (unsigned)n);
        u64 lo = ~0ULL, hi = 0;
        for (int w = 0; w < nwr; w++) {
            if (wr[w].at < lo) lo = wr[w].at;
            if (wr[w].at + 8 > hi) hi = wr[w].at + 8;
        }
        fill_from = nwr ? (u32)(lo - WIN) & ~7u : 0;
        fill_words = nwr ? ((u32)(hi - WIN) - fill_from + 7) / 8 : 0;
        nbytes = 0;
        looped_head(0);
        memcpy(to, text, head_len);
        memcpy(to + head_len, body, (unsigned)n);
        memcpy(text, body, (unsigned)n);
        nbytes = n;
        u8 *st = (u8 *)phys(extra_pa); // the stubs jump to this program's tail
        for (int k = 0; k < 256; k++) {
            u32 v = (u32)(base + tail_at - (STUB + 4096 + (u64)k * 16 + 5));
            st[k * 16] = 0xE9;
            memcpy(st + k * 16 + 1, &v, 4);
        }
        n += (int)head_len;
        cursor = code_at + (u32)n + rnd(64);
    } else {
        memcpy(to, text, (unsigned)nbytes);
        if (style < 2) cursor = code_at + (u32)nbytes + (one_in(2) ? rnd(8) : rnd(300));
    }
    for (int p = 0; p < WPAGES; p++)
        *pte_slot(root_, WIN + (u64)p * 4096, true) =
            perm[p] == 1 ? frame_of[p] | W | U | NX : frame_of[p] | P | (perm[p] ? 0 : W) | U | NX,
                                              invlpg(WIN + (u64)p * 4096);
    if (small >= 0)
        for (int k = 0; k < 6; k++) call_small(SMALL + ((u16 *)phys(ctl_pa))[1024 + k]);
    if (table >= 0) { // walk through it once, so that the engine knows it for a page table
        u64 *t = phys(table_pa), v = t[511], a = PTVA + 511 * 4096;
        t[511] = ctl_pa | P | W | U | NX;
        invlpg(a);
        (void)*(volatile u64 *)a;
        t[511] = v;
        invlpg(a);
    }
    memcpy(seen_mem, first, WBYTES);
    static Frame f;
    memset(&f, 0, sizeof f);
    for (int r = 0; r < 16; r++) *reg_of(&f, r) = s->r[r];
    f.rip = where;
    f.cs = ring ? 0x2B : 8;
    f.ss = ring ? 0x23 : 0x10;
    f.rflags = s->f | 2 | (interrupts ? 0x200 : 0);
    if (looped) f.rsp = CTL + 2048;
    if (programs == SHOW) {
        for (int k = 0; k < npath; k++) {
            const State *t = &trace_[path[k]];
            kprintf("  state %d:", (u64)path[k]);
            for (int r = 0; r < 16; r++) kprintf(" %x", t->r[r]);
            kprintf(" f %x\n", t->f);
        }
        kprintf("  state end:");
        for (int r = 0; r < 16; r++) kprintf(" %x", ev[nev - 1].s.r[r]);
        kprintf("\n");
        listing();
        for (int k = 0; k < nev; k++)
            kprintf("   event %d: vector %d at %x cr2 %x flags %x rsp %x\n", (u64)k, (u64)ev[k].vector, ev[k].rip, ev[k].cr2, ev[k].s.f,
                ev[k].s.r[SP]);
    }
    seen_events = 0;
    failed = false;
    running = true;
    enter(&f);
    if (!failed && seen_events != nev) fail("number of events", (u64)seen_events, (u64)nev);
    kinds_of[looped ? 3 : style == 3 ? 4 : style]++;
    for (int k = 0; k < nop_; k++)
        if (op[k].kind <= K_SUB) members++;
    return true;
}
void second(void) {
    while (!second_go);
    __asm__ volatile("lgdt %0\n lidt %1" : : "m"(gdt_at), "m"(idt_at));
    wrmsr(0x1B, 0xFEE00000ULL | 1 << 11);
    apic_wr(0xF0, 0x1FF);
    for (u64 z = 1;; z = z * 6364136223846793005ULL + 1442695040888963407ULL) {
        while (!storm) __asm__ volatile("pause");
        apic_wr(0x310, 0);
        apic_wr(0x300, 32);
        for (volatile u32 i = (u32)(z >> 40) % (400 * storm); i; i--);
    }
}
static void ticks_every(u32 us) {
    if (two)
        storm = us;
    else
        outl(0xF0, us);
}
void kmain(u64 ram) {
    ram_size = ram;
    next_frame = 32ULL << 20;
    setup_tables();
    set_gate(0, isr0, 0, 1);
    set_gate(3, isr3, 3, 1);
    set_gate(6, isr6, 0, 1);
    set_gate(13, isr13, 0, 1);
    set_gate(14, isr14, 0, 1);
    set_gate(32, isr32, 0, 1);
    __asm__ volatile("mov %%cr0, %%rax\n or $0x10000, %%rax\n mov %%rax, %%cr0" : : : "rax"); // ring 0 minds read-only pages, too
    two = inl_(0xF5) == 2;
    if (two) map4k(read_cr3() & ADDR, APIC_VA, 0xFEE00000ULL, P | W | NX);
    memcpy(kernel_pml4, phys(read_cr3() & ADDR), 4096);
    if (two) {
        gdt_at.limit = sizeof gdt - 1;
        gdt_at.base = (u64)gdt;
        idt_at.limit = sizeof idt - 1;
        idt_at.base = (u64)idt;
        wrmsr(0x1B, 0xFEE00000ULL | 1 << 11 | 1 << 8);
        apic_wr(0xF0, 0x1FF);
        second_go = 1;
    }
    root_ = new_space();
    switch_to(root_, 0, false);
    code_pa = frame_alloc();
    for (int i = 1; i < CODE_PAGES; i++) (void)frame_alloc();
    plain_pa = frame_alloc();
    for (int i = 1; i < WPAGES; i++) (void)frame_alloc();
    back_pa = frame_alloc();
    for (int i = 1; i < WPAGES; i++) (void)frame_alloc();
    small_pa = frame_alloc();
    ctl_pa = frame_alloc();
    u64 stub_pa = frame_alloc();
    extra_pa = frame_alloc();
    for (int i = 0; i < CODE_PAGES; i++) map4k(root_, CODE + (u64)i * 4096, code_pa + (u64)i * 4096, P | U);
    memset(phys(stub_pa), 0xCC, 4096);
    memset(phys(extra_pa), 0xCC, 4096);
    map4k(root_, STUB, stub_pa, P | U);
    map4k(root_, STUB + 4096, extra_pa, P | U);
    map4k(root_, CTL, ctl_pa, P | W | U | NX);
    for (int i = 0; i < WPAGES; i++) map4k(root_, BACK + (u64)i * 4096, back_pa + (u64)i * 4096, P | W | U | NX);
    map4k(root_, SMALL, small_pa, P | U);
    table_pa = ((u64)pte_slot(root_, PTVA, true) - PHYSMAP) & ~0xFFFULL;
    ticks_every(TICK);
    for (int i = 0; i < ONCE && shown < 4; i++) {
        looped = false;
        ring = one_in(2) ? 3 : 0;
        u32 k = rnd(8);
        while (!one_program(STYLE >= 0 ? STYLE : k < 4 ? 0 : k < 7 ? 1 : 2)) rejected++;
        programs++;
    }
    u64 t = inside_ticks;
    kprintf(
        "%d programs run once: %d random, %d functions, %d onto themselves; %d faults and ends, %d stack instructions, %d interrupts in them, %d thrown away, %d times the lower slot of two; %d wrong\n",
        (u64)programs, kinds_of[0], kinds_of[1], kinds_of[2], total_events, members, inside_ticks, rejected, lower, (u64)fails);
    ticks_every(1);
    for (int i = 0; i < LOOPED && shown < 4; i++) {
        looped = true;
        ring = one_in(2) ? 3 : 0;
        while (!one_program((int)rnd(2))) rejected++;
        programs++;
    }
    kprintf("%d programs run %d times each: %d of %d interrupts came inside; %d wrong\n", kinds_of[3], (u64)PASSES, inside_ticks - t,
        total_ticks, (u64)fails);
    ticks_every(TICK);
    for (int i = 0; i < NEAR && shown < 4; i++) {
        looped = false;
        ring = one_in(2) ? 3 : 0;
        while (!one_program(3)) rejected++;
        programs++;
    }
    kprintf("%d programs right before the end of a page; %d wrong\n", kinds_of[4], (u64)fails);
    kprintf("%s, %d failures\n", fails ? "FAIL" : "PASS", (u64)fails);
    kexit(fails ? 1 : 0);
}
