// The views' indirect-branch tables (OFF_HASH). Two writers at once: the translator on the host, under its lock, and the monitor at EL1, under
// mon_lock, which fills in shared code that is already translated without asking the host. So one 16-byte exchange claims a slot and fills it.
// Readers take an entry with one 16-byte load, so every change to one is a single 16-byte store or exchange. Key 0: empty, key 1: removed; both have the value 0.
#pragma once
#include "engine_abi.h"

// Per view, in OFF_HASH_STATE. used: slots that are not 0, which is what ends a probe. epoch: how often the host emptied the table with vCPUs running.
typedef struct {
    uint32_t used, epoch;
} ViewHashState;

// Where the search for rip starts, here and in _stub_lookup, _stub_lookup_l1 and emit_inline_hash_probe. CRC32C, as in OFF_SHARED_HASH: with rip ^ rip >> 16, DLLs that
// are close together in memory got the same stretches of the table. In a debugger with 95,000 entries that made runs of 20,000 occupied slots, and a hit took 290 probes
// on average. With this it takes 2.3, and the longest run is 134.
static inline uint32_t view_hash_first(uint64_t rip) {
    uint32_t h;
    __asm__(".arch_extension crc\n crc32cx %w0, wzr, %x1" : "=r"(h) : "r"(rip));
    return h & (uint32_t)(HASH_ENTRIES - 1);
}

static inline bool view_hash_exchange(uint64_t *slot, uint64_t key, uint64_t arm, uint64_t new_key, uint64_t new_arm) {
    register uint64_t x0 __asm__("x0") = key;
    register uint64_t x1 __asm__("x1") = arm;
    register uint64_t x2 __asm__("x2") = new_key;
    register uint64_t x3 __asm__("x3") = new_arm;
    __asm__ volatile(".arch_extension lse\n caspal x0, x1, x2, x3, [%4]" : "+r"(x0), "+r"(x1) : "r"(x2), "r"(x3), "r"(slot) : "memory");
    return x0 == key && x1 == arm;
}

// Puts rip -> arm in the table t. Returns its slot, or -1 if rip is there with another arm and replace is false (or the table is full, which the
// callers' limit on used rules out). Two writers can each add the same rip when a slot before both is freed in between: removal looks on to the end.
static inline int64_t view_hash_put(uint64_t *t, ViewHashState *s, uint64_t rip, uint64_t arm, bool replace) {
again:;
    uint32_t h = view_hash_first(rip), at = ~0u;
    uint64_t at_key = 0;
    for (uint32_t n = 0; n < HASH_ENTRIES; n++, h = (h + 1) & (uint32_t)(HASH_ENTRIES - 1)) {
        uint64_t key = __atomic_load_n(&t[h * 2], __ATOMIC_ACQUIRE);
        if (key == rip) {
            uint64_t old = __atomic_load_n(&t[h * 2 + 1], __ATOMIC_RELAXED);
            if (old == arm)
                return h;
            if (!replace)
                return -1;
            if (view_hash_exchange(&t[h * 2], rip, old, rip, arm))
                return h;
            goto again;
        }
        if (key > 1)
            continue;
        if (at == ~0u) {
            at = h;
            at_key = key;
        }
        if (key == 1)
            continue; // not yet: rip may be further on
        uint64_t old = __atomic_load_n(&t[at * 2 + 1], __ATOMIC_RELAXED);
        if (!view_hash_exchange(&t[at * 2], at_key, old, rip, arm))
            goto again;
        if (!at_key)
            __atomic_fetch_add(&s->used, 1u, __ATOMIC_RELAXED);
        return at;
    }
    return -1;
}
