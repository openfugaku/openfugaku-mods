#ifndef FM_STILL_DIFFUSION_MEMORY_H
#define FM_STILL_DIFFUSION_MEMORY_H

/* Four of the filter's planes lie in the shared effect arena's LOW and HIGH
 * slices, which other passes' memory overlaps; its tables, five more planes
 * and the accumulators are lent for the run. */
#define FM_STILL_HAS_DIFFUSION 1
#define FM_STILL_DIFFUSION_BLOCK 783552u    /* diffusion_tables.c checks it */
void FM_StillDiffusionLend(void *memory);
#define FM_STILL_DIFFUSION_MEMORY \
    .storage = 4u /* XPP_STILL_ARENA */, .table_bytes = FM_STILL_DIFFUSION_BLOCK, .lend_tables = FM_StillDiffusionLend

#endif
