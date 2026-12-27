#pragma once
// The state of the block being built, one set per thread that builds, so that vCPUs can translate side by side. tr_internal.h includes this when TR_PER_THREAD is
// defined; without it these are plain variables, and one block is built at a time.
// A register reserved for it (-ffixed-x28) makes every use one instruction, as with a plain variable. As _Thread_local variables, each use a call for the
// address, the same translator took an eighth longer.
typedef struct {
    u32 *cc;
    u64 ad_page;
    struct TrNear nearby;
    u64 const_gpr[16];
    u32 const_gpr_mask, zext8_mask, zext16_mask, byte_masks;
    int cpl, part;
    u16 zext32_cur;
    bool has_avx, x87_resident, fpcr_merges_scalar, compat, single_step, edx_is_cdq, rdx_is_cqo, muldiv_hi_live, step;
} TrWork;
register TrWork *tr_w __asm__("x28");

// Behind it, at fixed distances, what one file alone uses.
#define TR_WORK_INT 512
#define TR_WORK_SSE 1024
#define TR_WORK_BUILD 2048 // translate.c, up to the end
#define TR_WORK_AT(type, offset) ((type *)((u8 *)tr_w + (offset)))
void tr_sse_work_init(void); // values that don't start as zero

#define tr_cc (tr_w->cc)
#define tr_ad_page (tr_w->ad_page)
#define tr_near (tr_w->nearby)
#define tr_const_gpr (tr_w->const_gpr)
#define tr_const_gpr_mask (tr_w->const_gpr_mask)
#define tr_zext8_mask (tr_w->zext8_mask)
#define tr_zext16_mask (tr_w->zext16_mask)
#define tr_byte_masks (tr_w->byte_masks)
#define tr_zext32_cur (tr_w->zext32_cur)
#define tr_cpl (tr_w->cpl)
#define cur_part (tr_w->part)
#define tr_has_avx (tr_w->has_avx)
#define tr_x87_resident (tr_w->x87_resident)
#define tr_fpcr_merges_scalar (tr_w->fpcr_merges_scalar)
#define tr_compat (tr_w->compat)
#define tr_single_step (tr_w->single_step)
#define tr_step (tr_w->step)
#define tr_edx_is_cdq (tr_w->edx_is_cdq)
#define tr_rdx_is_cqo (tr_w->rdx_is_cqo)
#define tr_muldiv_hi_live (tr_w->muldiv_hi_live)
