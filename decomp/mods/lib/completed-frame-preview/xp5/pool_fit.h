#ifndef FM_FRAME_PREVIEW_XP5_POOL_FIT_H
#define FM_FRAME_PREVIEW_XP5_POOL_FIT_H

#include <stdint.h>

/* The address fc_graphics_allocate will hand out for a 128-byte aligned
 * request of `bytes` from graphics pool 0, read from the pool's own
 * description before anything is allocated; 0 if the description is not the
 * one this preview knows, or no free extent fits. `root` is
 * graphics_pool_root, `extents` graphics_pool_extent_root. */
uintptr_t FM_FramePreviewXp5_fittingBlock(uintptr_t root, uintptr_t extents, uint32_t pool_size,
                                          uint32_t bytes);

#endif
