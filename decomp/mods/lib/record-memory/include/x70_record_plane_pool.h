#ifndef X70_RECORD_PLANE_POOL_H
#define X70_RECORD_PLANE_POOL_H

#include "x70_record_memory.h"

#define X70_RECORD_PLANE_POOL_MAX_PLANES 11
#define X70_RECORD_PLANE_POOL_MAX_LEASES 93
/* A composed canvas is bounded by the encoder's packed422 input class at
 * 64 megapixels, or 128 MiB. Group 34 alone supplies 88 contiguous slices
 * of 2,466,592 bytes (about 207 MiB), so this is a per-plane sanity ceiling,
 * not an allocator limit. */
#define X70_RECORD_PLANE_MAX_BYTES 134217728u

struct x70_record_plane {
    /* Canonical bus address, requested usable size, and lease subrange. */
    unsigned int address, bytes, first, count;
};

struct x70_record_plane_pool {
    struct x70_record_memory leases[X70_RECORD_PLANE_POOL_MAX_LEASES];
    struct x70_record_plane planes[X70_RECORD_PLANE_POOL_MAX_PLANES];
    unsigned int lease_count, plane_count;
};

/* Reserve full planes from caller-selected limits. Initialize pool to zero.
 * Native stock allocation selects every address; this API only joins and
 * validates leases. Success establishes current reservation ownership and
 * contiguity, not coexistence with active capture or safe retention between
 * resource-set transitions. The caller must stop/drain all raster users before
 * release. A positive result means no complete pool could be reserved. */
int x70_record_plane_pool_reserve(struct x70_record_plane_pool *pool,
    unsigned int plane_count, unsigned int plane_bytes,
    const struct x70_record_memory_limits *limits);
/* Limit how many whole slots may be borrowed from groups21,26,27 in that
 * order. Budgets must not exceed2,1,2. The recording owner can preserve stock
 * working slots instead of claiming every slot available in idle REC. */
int x70_record_plane_pool_reserve_budget(struct x70_record_plane_pool *pool,
    unsigned int plane_count, unsigned int plane_bytes,
    const struct x70_record_memory_limits *limits, const unsigned int whole_budget[3]);
/* Revalidate ownership before submitting a plane to DMA, including resource
 * set identity. One ledger traversal per consecutive group batch. */
int x70_record_plane_pool_check(const struct x70_record_plane_pool *pool);

/* Release in reverse order. If one release fails, remaining lease handles and
 * the count stay in the pool so the caller can drain owners and retry. */
int x70_record_plane_pool_release(struct x70_record_plane_pool *pool);

#endif
