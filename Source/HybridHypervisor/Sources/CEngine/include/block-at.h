// Which block a word of the code cache belongs to, for the monitor and the translator. The rows of a part are sorted by where their code lies, but there can be a million of them, and a
// search by halves waits for memory at most of its 20 steps. So OFF_BLOCK_AT holds, for each KB of code cache, the row to start from: the first block that ends beyond its beginning.
// It is written before the row counts. What is left there from before a reset does no harm: a row that begins at or before the word can't lie behind the right one.
#pragma once
#include "engine_abi.h"

static inline void block_at_note(uint32_t *at, uint32_t row, uint32_t end_before, uint32_t end) { // end_before: where the row before ends, or the part begins
    for (uint32_t k = (end_before + (1u << BLOCK_AT_SHIFT) - 1) >> BLOCK_AT_SHIFT; k << BLOCK_AT_SHIFT < end; k++)
        __atomic_store_n(&at[k], row, __ATOMIC_RELAXED);
}

// The last of these rows that begins at or before word, or count if there is none. t: the part's rows. A row can end before the word: the caller looks.
static inline uint32_t block_at_row(const BlockEntry *t, const uint32_t *at, uint32_t count, uint32_t word) {
    uint32_t i = __atomic_load_n(&at[word >> BLOCK_AT_SHIFT], __ATOMIC_RELAXED), lo = 0, hi = count;
    if (i < count && t[i].arm_off <= word) {
        for (uint32_t n = 0; n < 16; n++, i++)
            if (i + 1 == count || t[i + 1].arm_off > word)
                return i;
        lo = i;
    }
    while (lo < hi) {
        uint32_t mid = lo + (hi - lo) / 2;
        if (t[mid].arm_off <= word)
            lo = mid + 1;
        else
            hi = mid;
    }
    return lo ? lo - 1 : count;
}
