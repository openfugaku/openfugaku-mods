/* lib/resources core: mod text resource declarations, their capacity-owned
 * pools and id validation, on every architecture. Stock drawing integration
 * is a selected target's renderer (overlay_x70.c on the X70 family). */
#include "x70_resources.h"
#include "x70_resource_pool.h"
#include "x70_resource_spill.h"

extern const unsigned char __x70mod_region_start[], __x70mod_region_end[];
/* Runtime linker bounds for the uncached VMA of .x70mod.shared. A host or
 * architecture-specific core build may omit the shared section entirely. */
extern const unsigned char __x70mod_shared_start[] __attribute__((weak));
extern const unsigned char __x70mod_shared_end[] __attribute__((weak));
/* Pools with at least one entry, so an id finds its pool's build. */
static struct x70_text_pool *text_pools;

x70_resource_id x70_text_pool_get(struct x70_text_pool *pool, const void *owner,
                                  int index, int indent, unsigned int variant)
{
    struct x70_text_pool_entry *entry;
    unsigned int slot, probes;
    if (!pool || !pool->entries || !pool->capacity || !pool->build || !owner ||
        pool->used > pool->capacity || index < -0x8000 || index > 0x7fff ||
        indent < -0x80 || indent > 0x7f || variant > 0xff) return 0;
    /* Entries never move or disappear. Open addressing preserves cached IDs
     * while large native value lists avoid scanning every prior resource. */
    slot = (((unsigned int)((x70_resource_id)owner >> 2)) ^ ((unsigned int)index * 2654435761u)) % pool->capacity;
    for (probes = 0; probes < pool->capacity; ++probes) {
        entry = &pool->entries[slot];
        if (!entry->owner) {
            if (pool->used == pool->capacity) return 0;
            entry->owner = owner;
            entry->index = (short)index;
            if (!pool->used++) {
                pool->next = text_pools;
                text_pools = pool;
            }
        } else if (entry->owner != owner || entry->index != index) {
            if (++slot == pool->capacity) slot = 0;
            continue;
        }
        entry->indent = (signed char)indent;
        entry->variant = (unsigned char)variant;
        return (x70_resource_id)entry;
    }
    return 0;
}

/* The assigned entry an id names, with its pool. *pool is also set for an
 * id inside a pool's entries that names no assigned entry. */
static const struct x70_text_pool_entry *pooled_entry(x70_resource_id id, const struct x70_text_pool **pool)
{
    const struct x70_text_pool_entry *entry;
    x70_resource_id start, offset;
    for (*pool = text_pools; *pool; *pool = (*pool)->next) {
        start = (x70_resource_id)(*pool)->entries;
        offset = id - start;
        if (id < start || offset >= (*pool)->capacity * sizeof *entry) continue;
        entry = (const struct x70_text_pool_entry *)id;
        return offset % sizeof *entry || !entry->owner ? 0 : entry;
    }
    return 0;
}

const void *x70_text_pool_owner(const struct x70_text_resource *resource)
{
    return ((const struct x70_text_view *)resource)->owner;
}

int x70_text_pool_index(const struct x70_text_resource *resource)
{
    return ((const struct x70_text_view *)resource)->index;
}

/* The image's spill ranges as start/end pairs (decomp/tools/mod.py
 * spill_range_table); a build without spill has none. */
extern const unsigned int __x70mod_spill_ranges_start[] __attribute__((weak));
extern const unsigned int __x70mod_spill_ranges_end[] __attribute__((weak));

int x70_resource_spilled(x70_resource_id address, unsigned int size)
{
    const unsigned int *range;
    for (range = __x70mod_spill_ranges_start; range + 1 < __x70mod_spill_ranges_end; range += 2)
        if (address >= range[0] && address < range[1] && range[1] - address >= size) return 1;
    return 0;
}

/* A declaration's id, outside every pool. */
static const struct x70_text_resource *declared(x70_resource_id id)
{
    const struct x70_text_resource *resource = (const struct x70_text_resource *)id;
    x70_resource_id shared_start = (x70_resource_id)__x70mod_shared_start;
    x70_resource_id shared_end = (x70_resource_id)__x70mod_shared_end;
    x70_resource_id region_start = (x70_resource_id)__x70mod_region_start;
    x70_resource_id region_end = (x70_resource_id)__x70mod_region_end;
    int primary = region_end >= region_start && id >= region_start && id <= region_end &&
        region_end - id >= sizeof *resource;
    int shared = shared_end >= shared_start && shared_start && id >= shared_start &&
        id <= shared_end && shared_end - id >= sizeof *resource;
    if ((!primary && !shared && !x70_resource_spilled(id, sizeof *resource)) || (id & 3) ||
        resource->magic != X70_TEXT_RESOURCE_MAGIC)
        return 0;
    return resource;
}

const struct x70_text_resource *x70_text_view(x70_resource_id id, struct x70_text_view *view)
{
    const struct x70_text_pool *pool;
    const struct x70_text_pool_entry *entry = pooled_entry(id, &pool);
    struct x70_text_resource *resource;
    if (pool) {
        if (!entry || !view) return 0;
        resource = &view->resource;
        resource->magic = X70_TEXT_RESOURCE_MAGIC;
        resource->text = 0;
        resource->text_fn = 0;
        resource->icon = 0;
        resource->indent = 0;
        resource->row_label = 0;
        resource->dimmed = 0;
        resource->fit_width = 0;
        resource->fit_label = 0;
        view->owner = entry->owner;
        view->index = entry->index;
        pool->build(entry, resource);
        resource->magic = X70_TEXT_RESOURCE_MAGIC;
        return resource;
    }
    if (view) {
        view->owner = 0;
        view->index = 0;
    }
    return declared(id);
}

int x70_text_id(x70_resource_id id)
{
    const struct x70_text_pool *pool;
    return pooled_entry(id, &pool) || (!pool && declared(id));
}
