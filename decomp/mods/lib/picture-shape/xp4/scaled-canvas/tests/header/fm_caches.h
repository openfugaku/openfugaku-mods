#pragma once
enum { FM_CACHES_CLEAN, FM_CACHES_CLEAN_INVALIDATE };
enum { FM_CACHES_NONE, FM_CACHES_MAY_WALK };
static inline int FM_Caches_transfer(void *pixels, size_t bytes, int operation, int flags)
{
    (void)pixels, (void)bytes, (void)operation, (void)flags;
    return 0;
}
