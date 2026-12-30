#include "x70_record_plane_pool.h"

struct x70_record_plane_group {
    unsigned int group, maximum_planes;
};

static const struct x70_record_plane_group whole_groups[] = {
    {21, 2}, {26, 1}, {27, 2}
};

static unsigned int canonical_address(unsigned int address)
{
    return address & 0x3fffffffu;
}

static int pool_empty(const struct x70_record_plane_pool *pool)
{
    unsigned int i;
    if (pool->lease_count || pool->plane_count) return 0;
    for (i = 0; i < X70_RECORD_PLANE_POOL_MAX_LEASES; ++i)
        if (pool->leases[i].code) return 0;
    return 1;
}

int x70_record_plane_pool_release(struct x70_record_plane_pool *pool)
{
    unsigned int i;
    int status;
    if (!pool) return -22;
    pool->plane_count = 0;
    for (i = 0; i < X70_RECORD_PLANE_POOL_MAX_PLANES; ++i)
        pool->planes[i] = (struct x70_record_plane){0};
    while (pool->lease_count) {
        struct x70_record_memory *lease = &pool->leases[pool->lease_count - 1];
        status = x70_record_memory_release(lease);
        if (status) return status;
        *lease = (struct x70_record_memory){0};
        --pool->lease_count;
    }
    return 0;
}

static int unwind(struct x70_record_plane_pool *pool, int cause)
{
    int status = x70_record_plane_pool_release(pool);
    return status ? status : cause;
}

static int reserve_whole(struct x70_record_plane_pool *pool,
    unsigned int group, unsigned int plane_bytes,
    const struct x70_record_memory_limits *limits)
{
    struct x70_record_memory *lease = &pool->leases[pool->lease_count];
    struct x70_record_plane *plane = &pool->planes[pool->plane_count];
    unsigned int first = pool->lease_count;
    int status;

    status = x70_record_memory_reserve(group, limits, lease);
    if (status) return status;
    ++pool->lease_count;
    if (lease->bytes < plane_bytes) {
        status = x70_record_memory_release(lease);
        if (status) return status;
        *lease = (struct x70_record_memory){0};
        --pool->lease_count;
        return 1;
    }
    plane->address = canonical_address(lease->address);
    plane->bytes = plane_bytes;
    plane->first = first;
    plane->count = 1;
    ++pool->plane_count;
    return 0;
}

/* Remove released (zeroed) handles in [from, lease_count), keeping order. */
static void compact(struct x70_record_plane_pool *pool, unsigned int from)
{
    unsigned int read, write = from;
    for (read = from; read < pool->lease_count; ++read)
        if (pool->leases[read].code) pool->leases[write++] = pool->leases[read];
    for (read = write; read < pool->lease_count; ++read)
        pool->leases[read] = (struct x70_record_memory){0};
    pool->lease_count = write;
}

/* Contiguous group-34 slices. The allocator returns the lowest free slice,
 * so slices stock still holds leave gaps (X-E2S after one shot). At a gap the
 * run restarts; the slices before it stay held until the plane is complete,
 * so the allocator moves past them, and are then released. */
static int reserve_jpeg_plane(struct x70_record_plane_pool *pool,
    unsigned int plane_bytes, const struct x70_record_memory_limits *limits)
{
    struct x70_record_plane *plane = &pool->planes[pool->plane_count];
    unsigned int first = pool->lease_count, run = first, total = 0, address = 0, lease_address, i;
    int status;

    while (total < plane_bytes) {
        struct x70_record_memory *lease;
        if (pool->lease_count == X70_RECORD_PLANE_POOL_MAX_LEASES) return 1;
        lease = &pool->leases[pool->lease_count];
        status = x70_record_memory_reserve(34, limits, lease);
        if (status) return status;
        ++pool->lease_count;
        if (!lease->bytes || total > (~0u) - lease->bytes) {
            status = x70_record_memory_release(lease);
            if (status) return status;
            *lease = (struct x70_record_memory){0};
            --pool->lease_count;
            return -22;
        }
        lease_address = canonical_address(lease->address);
        if (total && lease_address != address + total) {
            run = pool->lease_count - 1;
            total = 0;
        }
        if (!total) address = lease_address;
        total += lease->bytes;
    }
    for (i = run; i > first; --i) {
        status = x70_record_memory_release(&pool->leases[i - 1]);
        if (status) {
            compact(pool, first);
            return status;
        }
        pool->leases[i - 1] = (struct x70_record_memory){0};
    }
    compact(pool, first);
    plane->address = address;
    plane->bytes = plane_bytes;
    plane->first = first;
    plane->count = pool->lease_count - first;
    ++pool->plane_count;
    return 0;
}

static int check_batch(const struct x70_record_plane_pool *pool,
    unsigned int first, unsigned int count)
{
    if (!count) return 0;
    return x70_record_memory_check_many(&pool->leases[first], count);
}

int x70_record_plane_pool_check(const struct x70_record_plane_pool *pool)
{
    unsigned int first = 0, count;
    int status;
    if (!pool || !pool->plane_count || pool->plane_count > X70_RECORD_PLANE_POOL_MAX_PLANES ||
        !pool->lease_count || pool->lease_count > X70_RECORD_PLANE_POOL_MAX_LEASES)
        return -22;
    while (first < pool->lease_count) {
        count = 1;
        while (first + count < pool->lease_count &&
               pool->leases[first + count].group == pool->leases[first].group) ++count;
        status = check_batch(pool, first, count);
        if (status) return status;
        first += count;
    }
    return 0;
}

int x70_record_plane_pool_reserve_budget(struct x70_record_plane_pool *pool,
    unsigned int plane_count, unsigned int plane_bytes,
    const struct x70_record_memory_limits *limits, const unsigned int whole_budget[3])
{
    unsigned int group_index;
    int status;

    if (!pool || !limits || !whole_budget || !plane_count || plane_count > X70_RECORD_PLANE_POOL_MAX_PLANES ||
        !plane_bytes || plane_bytes > X70_RECORD_PLANE_MAX_BYTES)
        return -22;
    for (group_index = 0; group_index < 3; ++group_index)
        if (whole_budget[group_index] > whole_groups[group_index].maximum_planes) return -22;
    if (!pool_empty(pool)) return -16;
    for (group_index = 0; group_index < sizeof(whole_groups) / sizeof(whole_groups[0]); ++group_index) {
        const struct x70_record_plane_group *candidate = &whole_groups[group_index];
        unsigned int count = 0;
        while (count < whole_budget[group_index] && pool->plane_count < plane_count) {
            status = reserve_whole(pool, candidate->group, plane_bytes, limits);
            if (status < 0) return unwind(pool, status);
            if (status > 0) break;
            ++count;
        }
    }
    while (pool->plane_count < plane_count) {
        status = reserve_jpeg_plane(pool, plane_bytes, limits);
        if (status) return unwind(pool, status < 0 ? status : 1);
    }
    status = x70_record_plane_pool_check(pool);
    if (status) return unwind(pool, status);
    return 0;
}

int x70_record_plane_pool_reserve(struct x70_record_plane_pool *pool,
    unsigned int plane_count, unsigned int plane_bytes,
    const struct x70_record_memory_limits *limits)
{
    const unsigned int whole_budget[3] = {2, 1, 2};
    return x70_record_plane_pool_reserve_budget(pool, plane_count, plane_bytes, limits, whole_budget);
}
