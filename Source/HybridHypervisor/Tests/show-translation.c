// Shows what the translator makes of a piece of x64 code, outside any virtual machine: show-translation CODE.bin OUT.bin
// CODE.bin holds raw x64 bytes. The block they begin with is translated the way a program in Windows is (several processors, fast flags, ring 3).
// OUT.bin gets the ARM instructions. show-translation.sh prints both sides as text.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include "translate.c" // the translator itself, to get at the block it built last

static uint32_t last_code(const uint32_t **words) {
    HostBlock *hb = last_tr_block;
    if (!hb) return 0;
    uint32_t i = (uint32_t)(hb - hblocks);
    BlockEntry *be = (BlockEntry *)(cfg.priv + OFF_BLOCKS) + (i >= BLOCKS_MAX ? i - BLOCKS_MAX + BLOCK_TABLE_PART2 : i);
    *words = (const uint32_t *)(cfg.priv + OFF_CC) + be->arm_off;
    return be->arm_words;
}

#define RAM_BYTES (64ULL << 20)
#define CODE_VA 0x140001000ULL // where Windows puts the code of a program
#define CODE_PA 0x100000ULL
#define TABLES 0x10000ULL

int main(int argc, char **argv) {
    if (argc != 3) { fprintf(stderr, "usage: show-translation CODE.bin OUT.bin\n"); return 2; }
    uint8_t *priv = mmap(0, PRIV_SIZE + (2 << 20), PROT_READ | PROT_WRITE, MAP_ANON | MAP_PRIVATE | MAP_NORESERVE, -1, 0);
    uint8_t *ram = mmap(0, RAM_BYTES, PROT_READ | PROT_WRITE, MAP_ANON | MAP_PRIVATE | MAP_NORESERVE, -1, 0);
    if (priv == MAP_FAILED || ram == MAP_FAILED) { perror("mmap"); return 1; }
    priv = (uint8_t *)(((uintptr_t)priv + (2 << 20) - 1) & ~(uintptr_t)((2 << 20) - 1));

    FILE *in = fopen(argv[1], "rb");
    size_t bytes = in ? fread(ram + CODE_PA, 1, 4096, in) : 0;
    if (!bytes) { fprintf(stderr, "nothing to read in %s\n", argv[1]); return 1; }
    fclose(in);

    // Four levels of page tables for the one page of code
    uint64_t *t = (uint64_t *)(ram + TABLES);
    t[CODE_VA >> 39 & 511] = (TABLES + 0x1000) | 7;
    t[512 + (CODE_VA >> 30 & 511)] = (TABLES + 0x2000) | 7;
    t[1024 + (CODE_VA >> 21 & 511)] = (TABLES + 0x3000) | 7;
    t[1536 + (CODE_VA >> 12 & 511)] = CODE_PA | 7;

    TrConfig config = {.priv = priv, .ram = ram, .ram_size = RAM_BYTES, .has_tzcnt_lzcnt = true, .hybrid = true, .share_user_pfn = true, .inline_shr8 = true,
                    .retain_shared_dead = true, .invalidation_membership = true, .code_cache_bytes = 64ULL << 20};
    ((EngineCtx *)(priv + OFF_CTX))->vcpu_count = 8;
    memset(priv + OFF_PAGEINFO, PI_RAM | PI_CODE, RAM_BYTES >> 12);
    x86_zydis_register();
    tr_init(&config);
    tr_set_walk_mode(TR_WALK_PAE | TR_WALK_NXE);

    FILE *out = fopen(argv[2], "wb");
    if (!out) { perror(argv[2]); return 1; }
    TrResult r = tr_translate(0, TABLES, 3, false, true, CODE_VA, false);
    if (!r.arm) { fprintf(stderr, "not translated (page fault at %llx)\n", r.fetch_fault_va); return 1; }
    const uint32_t *w = 0;
    uint32_t words = last_code(&w);
    fwrite(w, 4, words, out);
    fclose(out);
    printf("%zu bytes of x64 code, %u ARM instructions\n", bytes, words);
    return 0;
}
