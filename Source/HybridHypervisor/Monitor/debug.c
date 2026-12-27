// Debug registers and the trap flag. Part of monitor.c.
//
// A vCPU with a breakpoint in its debug registers, or with the trap flag, used to run in QEMU's emulator for as long as that lasted, and every return from there stopped all the
// others. Now translated code goes on with both:
//   data          The chip's own watchpoints. They are met before the access. So the x86 instruction starts again, by itself this time (run_one), and at its end what it has met is
//                 reported, as x86 has it. Everything else runs at the chip's speed.
//   code          Blocks end before an address that may have a breakpoint, and the block that begins there asks here first (SVC_CODE_STOP). The addresses are in code_stop_at, for
//                 all vCPUs. An address stays in the list for a while after its breakpoint is gone: a kernel takes a thread's debug registers away whenever it is entered.
//   trap flag     In ring 3 every instruction runs by itself.
// QEMU still does breakpoints on ports and on kernel addresses, the trap flag in ring 0, and all of it for a 32-bit kernel. VAG_DEBUG_REGS=0 gives everything back to it.
//
// RF is only in rflags_sys between an IRET and the instruction it goes to. Once that instruction has got past its breakpoint, passed_rip holds its address instead: whatever
// interrupts it before it is done has to push RF, or the breakpoint would come again.

enum { ONE_STEP = 1, // the trap flag: an event at its end
       ONE_WATCH, // an event only if it meets a breakpoint on data
       ONE_QUIET }; // a popf that sets the trap flag, which holds from the next instruction on

#define DR_ADDRESS_END (1ULL << 47) // the kernel's addresses begin above

static inline u32 dr_kind(u32 i) { return (u32)(c->dr[7] >> (16 + 4 * i)) & 3; } // 0 code, 1 write, 2 port, 3 access
static inline u32 dr_bytes(u32 i) { return 0x4821u >> 4 * ((u32)(c->dr[7] >> (18 + 4 * i)) & 3) & 15; }

static bool debug_needs_qemu(void) {
    for (u32 i = 0; i < 4; i++)
        if ((c->dr[7] >> (2 * i) & 3) && (dr_kind(i) == 2 || c->dr[i] >= DR_ADDRESS_END))
            return true;
    return false;
}

// ---- Breakpoints on data ----
#define EACH_WP(X) X(0) X(1) X(2) X(3)
static void watch_load(u32 on) { // which of the chip's watchpoints are to be on: a bit for each of DR0-3
    for (u32 i = 0, touched = on | me->watch_set; touched >> i; i++) {
        if (!(touched >> i & 1))
            continue;
        u64 at = 0, control = 0;
        if (on >> i & 1) {
            u32 n = dr_bytes(i);
            u64 first = c->dr[i] & ~(u64)(n - 1);
            at = first & ~7ULL;
            control = (u64)((1u << n) - 1) << (first & 7) << 5 | (dr_kind(i) == 1 ? 2u : 3u) << 3 | 2u << 1 | 1u; // EL0 only
        }
        switch (i) {
#define X(i)                              \
    case i:                               \
        WSR(dbgwvr##i##_el1, at);         \
        WSR(dbgwcr##i##_el1, control);    \
        break;
            EACH_WP(X)
#undef X
        }
    }
    me->watch_set = (u8)on;
}

static u32 watch_match(u64 va, u64 n, bool load, bool store) { // which breakpoints an access to [va, va + n) meets
    u32 met = 0;
    for (u32 i = 0, on = me->watch_on; on >> i; i++) {
        if (!(on >> i & 1))
            continue;
        u64 from = c->dr[i] & ~(u64)(dr_bytes(i) - 1);
        if ((dr_kind(i) == 1 ? store : load || store) && va < from + dr_bytes(i) && from < va + n)
            met |= 1u << i;
    }
    return met;
}

// The monitor has done an access of the instruction that runs by itself, which the chip doesn't notice.
static void watch_note(u64 va, u32 n, bool write) { me->one_hits |= (u8)watch_match(va, n, !write, write); }

// What a load or store of EL0 is about to touch, for every form the translator and the stubs have. The base is never sp.
static bool arm_access(u32 w, u64 *va, u32 *n, bool *load, bool *store) {
    u32 rn = w >> 5 & 31, size = w >> 30, simd = w >> 26 & 1;
    u64 at = c->x[rn < 31 ? rn : 0];
    if ((w & 0xFFFFFFE0u) == 0xD50B7420u) { // dc zva
        *va = (w & 31) == 31 ? 0 : c->x[w & 31] & ~63ULL;
        *n = 64;
        *load = false;
        *store = true;
        return true;
    }
    if (rn == 31)
        return false;
    if ((w & 0x3A000000u) == 0x38000000u) { // one register
        u32 opc = w >> 22 & 3, shift = simd && (opc & 2) ? 4 : size;
        if (!simd && size == 3 && opc == 2)
            return false; // prfm
        *n = 1u << shift;
        *load = simd ? opc & 1 : opc != 0;
        *store = !*load;
        if (w & (1u << 24)) {
            at += (u64)(w >> 10 & 0xfff) << shift;
        } else if (w & (1u << 21)) {
            u32 form = w >> 10 & 3;
            if (form == 2) { // and a register
                u32 rm = w >> 16 & 31, option = w >> 13 & 7;
                u64 off = rm == 31 ? 0 : c->x[rm];
                off = option == 2 ? (u32)off : option == 6 ? (u64)(i64)(int32_t)off : off;
                at += w & (1u << 12) ? off << shift : off;
            } else if (form == 0 && !simd) { // atomics, and ldapr
                *load = true;
                *store = (w >> 12 & 15) != 12;
                *n = 1u << size;
            } else {
                return false;
            }
        } else if ((w >> 10 & 3) != 1) { // (a base that moves afterwards counts as it stands)
            at += (u64)((i64)(int32_t)(w << 11) >> 23);
        }
        *va = at;
        return true;
    }
    if ((w & 0x3A000000u) == 0x28000000u) { // a pair
        u32 each = simd ? 4u << size : size == 2 ? 8 : 4, kind = w >> 23 & 3;
        *va = kind == 1 ? at : at + (u64)((i64)((int32_t)(w << 10) >> 25) * (i64)each);
        *n = 2 * each;
        *load = w >> 22 & 1;
        *store = !*load;
        return true;
    }
    *va = at;
    if ((w & 0x3F000000u) == 0x08000000u) { // exclusive, ordered, cas
        bool ordered = w >> 23 & 1, pair = w >> 21 & 1;
        if (pair && !ordered) { // casp below, stxp and ldxp above
            *n = size & 1 ? 16 : 8;
            *load = size < 2 || (w >> 22 & 1);
            *store = size < 2 || !*load;
        } else {
            *n = 1u << size;
            *load = pair || (w >> 22 & 1);
            *store = pair || !*load;
        }
        return true;
    }
    if ((w & 0x3F200C00u) == 0x19000000u) { // stlur, ldapur
        *va = at + (u64)((i64)(int32_t)(w << 11) >> 23);
        *n = 1u << size;
        *load = (w >> 22 & 3) != 0;
        *store = !*load;
        return true;
    }
    if ((w & 0xBF000000u) == 0x0C000000u) { // ld1 to ld4 and st1 to st4, whole registers
        static const u8 registers[16] = {4, 0, 4, 0, 3, 0, 3, 1, 2, 0, 2, 0, 0, 0, 0, 0};
        *n = (u32)registers[w >> 12 & 15] * (w >> 30 & 1 ? 16 : 8);
        *load = w >> 22 & 1;
        *store = !*load;
        return *n != 0;
    }
    if ((w & 0xBF000000u) == 0x0D000000u) { // one lane, or one value for all lanes
        u32 opcode = w >> 13 & 7, many = ((opcode & 1) << 1 | (w >> 21 & 1)) + 1, lane = opcode >> 1;
        u32 bytes = lane == 3 ? 1u << (w >> 10 & 3) : lane == 2 ? (w >> 10 & 1 ? 8 : 4) : 1u << lane;
        *n = many * bytes;
        *load = w >> 22 & 1;
        *store = !*load;
        return true;
    }
    return false;
}

static void run_one(u64 rip, u32 why) {
    me->one = (u8)why;
    me->one_hits = 0;
    me->one_rip = rip;
    me->one_at = me->one_end = 0;
    me->ss_next = ~0ULL;
    c->stat_one++;
    c->elr = translate_here(rip, 0, 0, true); // or an event: the instruction can't be fetched
}

// Where the instruction's code is: it is all that runs until SVC_STEPPED, or an svc with where to go on, brings the vCPU back.
static void one_built(u64 arm) {
    const BlockEntry *b = find_block(arm);
    me->one_at = b ? PRIV_VA + OFF_CC + (u64)b->arm_off * 4 : 0;
    me->one_end = b ? me->one_at + (u64)b->arm_words * 4 : 0;
    c->stat_one_built++;
}
static bool one_inside(u64 pc) { return (pc >= me->one_at && pc < me->one_end) || pc - stubs_of(pc) < STUBS_RESERVED_BYTES; }

// It doesn't get to its end: an event comes first, or QEMU does it.
static void one_give_up(void) {
    me->one = 0;
    me->one_hits = 0;
    watch_load(me->watch_on);
}

// A short rep movs whose count the translator knew is done in pieces of up to 16 bytes, and rcx, rsi and rdi move when all of them are. Where the two ranges overlap, the pieces that
// are done can't be done again: the registers go to where the access at c->elr is.
static void rep_movs_catch_up(u64 rip) {
    u32 size = 4, i = 0;
    bool repeats = false;
    u8 b = 0;
    for (; i < 5 && guest_read(rip + i, &b, 1, c->cpl == 3 ? 4 : 0); i++) {
        if (b == 0xF2 || b == 0xF3)
            repeats = true;
        else if (b == 0x66)
            size = 2;
        else if ((b & 0xF0) == 0x40 && !c->compat)
            size = b & 8 ? 8 : size;
        else
            break;
    }
    if ((b | 1) != 0xA5 || !repeats || i == 5)
        return;
    if (b == 0xA4)
        size = 1;
    u64 va, mask = c->compat ? 0xffffffffULL : ~0ULL;
    u32 n;
    bool load, store;
    if (!arm_access(*(const u32 *)c->elr, &va, &n, &load, &store) || load == store)
        return;
    u64 from = c->x[store ? 7 : 6], done = (c->df < 0 ? from + size - (va + n) : va - from) & mask;
    if (!done || done >= (c->x[1] & mask) * size)
        return;
    u64 step = c->df < 0 ? 0 - done : done;
    c->x[6] = (c->x[6] + step) & mask;
    c->x[7] = (c->x[7] + step) & mask;
    c->x[1] = (c->x[1] - done / size) & mask;
}

// A watchpoint: the access at c->elr hasn't happened yet. (Of two 128-bit registers the first is written already when the second one's half is met. A 256-bit store writes the same
// again when it starts over, and the stubs copy 32 bytes at a time only between places that are as far apart.)
static void watch_hit(void) {
    if (in_rep_stub(c->elr)) { // 32 bytes at a time: on with the plain loop, which stops at the right element
        c->elr = c->x[R_LR];
        return;
    }
    if (!me->one) {
        if (pt_step_slot) { // the store has a page of tables open for itself
            mon_lock();
            shadow_write_finish();
            mon_unlock();
            step_off();
        }
        rflags_sync_deferred();
        u64 rip = x86_here();
        rep_movs_catch_up(rip);
        run_one(rip, ONE_WATCH);
        return;
    }
    u64 va;
    u32 n;
    bool load, store;
    u32 met = arm_access(*(const u32 *)c->elr, &va, &n, &load, &store) ? watch_match(va, n, load, store) & me->watch_set : 0;
    if (!met)
        c->stat_one_lost++; // can't be, but the instruction has to get on
    me->one_hits |= (u8)met;
    watch_load(met ? me->watch_set & ~met : 0);
}

// A data abort while there are breakpoints on data. The monitor may do the access itself, which the chip doesn't notice. False: the instruction starts again, by itself.
static bool watch_abort(void) {
    u64 va;
    u32 n;
    bool load, store;
    u32 met = arm_access(*(const u32 *)c->elr, &va, &n, &load, &store) ? watch_match(va, n, load, store) : 0;
    if (!met)
        return true;
    if (me->one) {
        me->one_hits |= (u8)met; // (forgotten if the access faults)
        return true;
    }
    watch_hit();
    return false;
}

// The same for an svc that has the monitor read or write n bytes at va.
static bool watch_free(u64 va, u32 n) {
    if (me->one || !me->watch_on || !watch_match(va, n, true, true))
        return true;
    rflags_sync_deferred();
    run_one(rip_here(c->elr - 4), ONE_WATCH);
    return false;
}
static bool watch_svc(u64 va, u32 n) { // up to n bytes. Its code in EL0 has tried them all before, which doesn't count
    if (me->one)
        me->one_hits = 0;
    return watch_free(va, n);
}

// ---- Breakpoints on code ----
typedef struct {
    u64 clean[4]; // frames at this address (+ 1) without blocks from before it came into the list
    u32 turn, passes, limit;
} CodeStop;
static CodeStop code_stops[CODE_STOPS];
static u32 code_stop_limits[64]; // by the address, for when it comes back
#define CODE_STOP_PASSES 256u // how often a vCPU without a breakpoint there may be held up before the address is dropped. Twice as often each time it comes back
#define CODE_STOP_PASSES_MAX (1u << 20)
static inline u32 *code_stop_limit(u64 va) { return &code_stop_limits[(va ^ va >> 6 ^ va >> 12) & 63]; }

static u32 code_hits(u64 rip) {
    u32 met = 0;
    for (u32 i = 0, on = me->exec_on; on >> i; i++)
        if ((on >> i & 1) && c->dr[i] == rip)
            met |= 1u << i;
    return met;
}

static int code_stop_find(u64 va) {
    u32 n = __atomic_load_n(&c0->code_stop_count, __ATOMIC_ACQUIRE);
    for (u32 i = 0; i < n; i++)
        if (__atomic_load_n(&c0->code_stop_at[i], __ATOMIC_ACQUIRE) == va)
            return (int)i;
    return -1;
}

static bool code_stop_armed(u64 va) { // by any vCPU
    for (u32 cpu = 0; cpu < (smp ? c0->vcpu_count : 1u); cpu++) {
        const MonCpu *m = (const MonCpu *)(PRIV_VA + OFF_MON_CPU + (u64)cpu * CTX_SLOT);
        for (u32 i = 0; i < 4; i++)
            if (__atomic_load_n(&m->exec_va[i], __ATOMIC_SEQ_CST) == va)
                return true;
    }
    return false;
}

static void code_frame_kill(u64 frame) { // as note_apply. mon_lock is held
    u8 pi = page_info[frame >> 12];
    if (!(pi & PI_CODE))
        return;
    c->req_a[0] = frame;
    c->req_a[1] = KILL_NOTE;
    c->stat_code_stop_kills++;
    __atomic_store_n(&page_info[frame >> 12], pi & ~PI_CODE, __ATOMIC_RELEASE); // before the kill: see frame_unprotected
    hostcall(HC_SMC);
    reset_all_return_stacks();
}

static void code_stop_clean(u32 at, u64 frame) { // mon_lock is held and the address is in the list
    CodeStop *s = &code_stops[at];
    for (u32 i = 0; i < 4; i++)
        if (s->clean[i] == frame + 1)
            return;
    code_frame_kill(frame);
    __atomic_store_n(&s->clean[s->turn++ & 3], frame + 1, __ATOMIC_RELEASE);
}

// The list changes in this order: the list, then its generation, then the blocks that were made by the old one are killed. A block made meanwhile by the old list is among them, as the
// kill waits for the translator; one that is built without the translator's lock looks at the generation before it is published.
static bool code_stop_drop(u32 at) { // mon_lock is held. False if a vCPU has a breakpoint there
    CodeStop *s = &code_stops[at];
    u64 va = c0->code_stop_at[at];
    s->passes = 0;
    if (code_stop_armed(va))
        return false;
    // One that sets it now writes exec_va and then reads the generation; here it is the other way round. So either it is seen here, with the list as it was all the time, or it sees
    // the new generation and waits for mon_lock, to put the address in again.
    __atomic_add_fetch(&c0->code_stop_gen, 1, __ATOMIC_SEQ_CST);
    if (code_stop_armed(va))
        return false;
    __atomic_store_n(&c0->code_stop_at[at], ~0ULL, __ATOMIC_SEQ_CST);
    __atomic_add_fetch(&c0->code_stop_gen, 1, __ATOMIC_SEQ_CST);
    for (u32 i = 0; i < 4; i++)
        if (s->clean[i])
            code_frame_kill(s->clean[i] - 1);
    *code_stop_limit(va) = s->limit < CODE_STOP_PASSES_MAX ? s->limit * 2 : s->limit;
    memset(s->clean, 0, sizeof s->clean);
    u32 n = c0->code_stop_count;
    while (n && c0->code_stop_at[n - 1] == ~0ULL)
        n--;
    __atomic_store_n(&c0->code_stop_count, n, __ATOMIC_RELEASE);
    return true;
}

// A breakpoint on code is in DRi: from here on nothing gets to its address without asking. False if there is no room in the list.
static bool code_stop_prepare(u32 i) {
    u64 va = c->dr[i];
    Walk w = x86_walk(c->cr3, va, 0, false);
    u64 frame = w.ok && is_ram(w.gpa) ? (w.gpa & ~0xfffULL) + 1 : 0; // not mapped: code_stops_on has a look when it is
    if (me->exec_seen[i] == va && me->exec_frame[i] == frame && me->exec_gen[i] == __atomic_load_n(&c0->code_stop_gen, __ATOMIC_SEQ_CST))
        return true;
    mon_lock();
    me->lock_site = 3;
    int at = code_stop_find(va);
    if (at < 0) {
        for (u32 k = 0; at < 0 && k < CODE_STOPS; k++)
            if (k >= c0->code_stop_count || c0->code_stop_at[k] == ~0ULL)
                at = (int)k;
        for (u32 k = 0; at < 0 && k < CODE_STOPS; k++)
            if (code_stop_drop(k))
                at = (int)k;
        if (at < 0) {
            mon_unlock();
            return false;
        }
        u32 limit = *code_stop_limit(va);
        code_stops[at] = (CodeStop){.limit = limit ? limit : CODE_STOP_PASSES};
        __atomic_store_n(&c0->code_stop_at[at], va, __ATOMIC_SEQ_CST);
        if ((u32)at >= c0->code_stop_count)
            __atomic_store_n(&c0->code_stop_count, (u32)at + 1, __ATOMIC_RELEASE);
        __atomic_add_fetch(&c0->code_stop_gen, 1, __ATOMIC_SEQ_CST);
    }
    if (frame)
        code_stop_clean((u32)at, frame - 1);
    me->exec_seen[i] = va;
    me->exec_frame[i] = frame;
    me->exec_gen[i] = c0->code_stop_gen;
    mon_unlock();
    return true;
}

// rip's page is in this frame, and a block for it is about to be made, or taken from another process. Those from before an address on the page came into the list have to go first.
static void code_stops_on(u64 rip, u64 gpa) {
    u32 n = __atomic_load_n(&c0->code_stop_count, __ATOMIC_ACQUIRE);
    u64 frame = gpa & ~0xfffULL;
    for (u32 i = 0; i < n; i++) {
        u64 at = __atomic_load_n(&c0->code_stop_at[i], __ATOMIC_ACQUIRE);
        if ((at ^ rip) & ~0xfffULL)
            continue;
        bool clean = false;
        for (u32 k = 0; k < 4 && !clean; k++)
            clean = __atomic_load_n(&code_stops[i].clean[k], __ATOMIC_ACQUIRE) == frame + 1;
        if (clean)
            continue;
        mon_lock();
        me->lock_site = 3;
        if (c0->code_stop_at[i] == at)
            code_stop_clean(i, frame);
        mon_unlock();
    }
}

// A block asks, and this vCPU has no breakpoint there. If that goes on for long, the address goes out of the list and the blocks with it.
static void code_stop_unused(u64 rip) {
    int at = code_stop_find(rip);
    if (at >= 0 && __atomic_add_fetch(&code_stops[at].passes, 1, __ATOMIC_RELAXED) < code_stops[at].limit)
        return;
    mon_lock();
    me->lock_site = 3;
    at = code_stop_find(rip);
    if (at < 0) { // dropped already, and this frame wasn't among those it was known for
        Walk w = x86_walk(c->cr3, rip, 0, false);
        if (w.ok && is_ram(w.gpa))
            code_frame_kill(w.gpa & ~0xfffULL);
    } else if (code_stops[at].passes >= code_stops[at].limit) {
        code_stop_drop((u32)at);
    }
    mon_unlock();
}

// ---- Events ----
static void code_break(u64 rip, u32 hits) {
    c->dr[6] = (c->dr[6] & ~0xFULL) | hits;
    c->stat_code_hits++;
    deliver(1, 0, false, rip, false);
}

// SVC_CODE_STOP, and c->elr is behind it already: at the instruction.
static void code_stop(void) {
    u64 rip = rip_here(c->elr - 4);
    u32 hits = code_hits(rip);
    c->stat_code_stops++;
    if (!hits) {
        code_stop_unused(rip);
        return;
    }
    if (!(c->rflags_sys & RF_RF) && rip != me->ss_next) {
        code_break(rip, hits);
        return;
    }
    c->rflags_sys &= ~RF_RF;
    me->ss_next = ~0ULL;
    me->passed_rip = rip;
}

// x86 goes on at rip, with flags that may ask for an event there or after it.
static void go_on_at(u64 rip) {
    u64 fl = c->rflags_sys;
    if (__builtin_expect(fl & (RF_TF | RF_RF), 0) && me->debug_on) {
        u32 hits = code_hits(rip);
        if (!hits)
            c->rflags_sys &= ~RF_RF;
        if ((fl & RF_TF) && c->cpl == 3) {
            if (hits && !(fl & RF_RF)) {
                code_break(rip, hits);
                return;
            }
            c->rflags_sys &= ~RF_RF;
            if (hits)
                me->passed_rip = rip;
            run_one(rip, ONE_STEP);
            return;
        }
    }
    c->elr = translate_cached(rip);
}

// The instruction that ran by itself is done, and x86 goes on at next. more: that is itself, a string instruction with rounds to go.
static void stepped(u64 next, bool more) {
    u32 why = me->one, hits = me->one_hits;
    one_give_up();
    me->passed_rip = ~0ULL;
    if (c->irq_shadow_rip == me->one_rip)
        c->irq_shadow_rip = ~0ULL;
    if (more) // a breakpoint on it doesn't come again between its rounds
        c->rflags_sys |= RF_RF;
    if (why != ONE_STEP && !hits) {
        c->stat_one_quiet++;
        go_on_at(next);
        return;
    }
    if (next == me->ss_next) { // a load of ss holds events back until the next instruction is done too
        run_one(next, why);
        if (me->one)
            me->one_hits = (u8)hits;
        return;
    }
    c->dr[6] = (c->dr[6] & ~0xFULL) | hits | (why == ONE_STEP ? DR6_BS : 0);
    if (why == ONE_STEP)
        c->stat_steps_db++;
    if (hits)
        c->stat_data_hits++;
    deliver(1, 0, false, next, false);
}

// Its block was killed before the first instruction of it ran.
static void one_again(void) {
    u32 hits = me->one_hits;
    run_one(me->one_rip, me->one);
    if (me->one)
        me->one_hits |= (u8)hits;
}

// On the way out, and the vCPU is somewhere else than in the block of the instruction that runs by itself. Every way there is should have come through stepped.
static void one_left(void) {
    bool exact, found;
    u64 rip = rip_of_pc(c->elr, &exact, &found);
    c->stat_one_lost++;
    if (found && rip != me->one_rip)
        stepped(rip, false);
    else
        one_again();
}

// SYSRET, SYSCALL or SYSENTER has gone to rip with the trap flag on: an event at once, before the first instruction there.
static void step_over_ring(u64 rip) {
    c->dr[6] = (c->dr[6] & ~0xFULL) | DR6_BS;
    c->stat_steps_db++;
    deliver(1, 0, false, rip, false);
}

// ---- The registers ----
// They have changed, or the address space they refer to has. False: there is no room in the list of code addresses.
static bool debug_arm(void) {
    u32 code = 0, data = 0;
    if (me->debug_on && (c->dr[7] & 0xffULL) && !debug_needs_qemu())
        for (u32 i = 0; i < 4; i++)
            if (c->dr[7] >> (2 * i) & 3) {
                if (dr_kind(i))
                    data |= 1u << i;
                else
                    code |= 1u << i;
            }
    for (u32 i = 0; (code | me->exec_on) >> i; i++)
        __atomic_store_n(&me->exec_va[i], code >> i & 1 ? c->dr[i] : ~0ULL, __ATOMIC_SEQ_CST); // before the generation is looked at: see code_stop_drop
    me->exec_on = (u8)code;
    me->watch_on = (u8)data;
    if (data | me->watch_set)
        watch_load(data);
    for (u32 i = 0; code >> i; i++)
        if ((code >> i & 1) && !code_stop_prepare(i))
            return false;
    return true;
}

static bool dr_state_needs_tcg(const u64 dr[8]) {
    u64 dr7 = dr[7];
    if (!(dr7 & 0xffULL))
        return false;
    for (u32 i = 0; i < 4; i++) {
        if (!((dr7 >> (i * 2)) & 3ULL))
            continue;
        if (((dr7 >> (16 + i * 4)) & 3ULL) != 0)
            return true; // data watchpoint or I/O breakpoint -> TCG
        u64 addr = c->compat ? (u32)dr[i] : dr[i];
        Walk w = x86_walk(c->cr3, addr, 0, false);
        if (w.ok)
            return true; // execution breakpoint on a mapped page -> TCG
    }
    return false;
}

static bool debug_arm_or_qemu(void) { // false: QEMU has to run this vCPU
    if (!(c->dr[7] & 0xffULL) && !(me->exec_on | me->watch_on))
        return true;
    if (me->debug_on && !debug_needs_qemu())
        return debug_arm();
    debug_arm(); // nothing here
    return !c->hybrid || !dr_state_needs_tcg(c->dr);
}

// All of what is kept here starts afresh: QEMU has run the vCPU, or this is its first entry.
static void debug_reset(void) {
    me->debug_on = c0->debug_regs && !is_legacy32();
    me->one = 0;
    me->one_hits = 0;
    me->passed_rip = me->ss_next = ~0ULL;
}
