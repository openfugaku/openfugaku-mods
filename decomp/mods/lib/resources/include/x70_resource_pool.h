/* Capacity-owned text resources. See tests/test_pool.py and bitmaps.md. */
#ifndef X70_RESOURCE_POOL_H
#define X70_RESOURCE_POOL_H
#include "x70_resources.h"
#define X70_TEXT_POOL_LAYOUT_MAGIC 0x58504f4cu

/* One reserved id: the entry's address. An entry holds only what its pool's
 * build callback needs to make the resource on each read (x70_text_view);
 * no text record is stored. owner is null while the entry is free. */
struct x70_text_pool_entry {
    const void *owner;
    short index;
    signed char indent;
    unsigned char variant;  /* the pool's own choice, e.g. which icon a label takes */
};
_Static_assert(sizeof(struct x70_text_pool_entry) == 2 * sizeof(void *), "text pool entry layout");
/* Fill *resource (magic already set, every other field zero) from entry. */
typedef void (*x70_text_pool_build_fn)(const struct x70_text_pool_entry *entry,
                                       struct x70_text_resource *resource);
struct x70_text_pool {
    struct x70_text_pool_entry *entries;
    unsigned int capacity, used;
    x70_text_pool_build_fn build;
    struct x70_text_pool *next;  /* registered pools, linked on first use */
};
#define X70_TEXT_POOL(name, count, build_fn) \
    static struct x70_text_pool_entry name##_entries[count]; \
    static struct x70_text_pool name = { name##_entries, count, 0, build_fn, 0 }

/* Reserve one address per (owner,index), for the pool's lifetime. Changing
 * text callbacks, icons, indentation or visibility never consumes a second
 * entry or changes an id stock may have cached; the latest call's indent and
 * variant are the entry's. Initialize the entry array to zero (as
 * X70_TEXT_POOL does); entries never move or disappear. Size the pool for
 * the sum of declared row capacities, including labels; get returns 0 on a
 * caller capacity error or an index or indent outside the entry's fields.
 * Entries are never reassigned to a different row. */
x70_resource_id x70_text_pool_get(struct x70_text_pool *pool, const void *owner,
                                  int index, int indent, unsigned int variant);
/* Only for a callback installed by a pool's build: the view's entry. */
const void *x70_text_pool_owner(const struct x70_text_resource *resource);
int x70_text_pool_index(const struct x70_text_resource *resource);
#endif
