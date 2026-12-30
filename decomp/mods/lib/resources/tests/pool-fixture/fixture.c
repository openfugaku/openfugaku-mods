#include "fm_event.h"
#include "x70_resource_pool.h"
static const char *pool_fixture_text(const struct x70_text_resource *resource)
{
    return (const char *)x70_text_pool_owner(resource);
}
static void pool_fixture_build(const struct x70_text_pool_entry *entry, struct x70_text_resource *resource)
{
    resource->text_fn = pool_fixture_text;
    resource->icon = entry->variant ? 0xff00042au : 0;
    resource->indent = entry->indent;
    resource->row_label = entry->index < 0;
}
/* Current menu ceiling: 28 labels, two 48-entry and 26 16-entry lists. */
X70_TEXT_POOL(pool_fixture, 28 + 2*48 + 26*16, pool_fixture_build);
unsigned int pool_fixture_get(const void *owner, int index, unsigned int variant, int indent)
{
    return x70_text_pool_get(&pool_fixture, owner, index, indent, variant);
}
unsigned int pool_fixture_used(void) { return pool_fixture.used; }
static volatile unsigned int exports;
/* Keep entry points in the linked fixture, without executing them at init. */
static void fixture_init(void)
{
    pool_fixture_get("A", -1, 0, 0);
    exports = (unsigned int)&pool_fixture_used;
    exports = (unsigned int)&x70_text_pool_index;
    exports = (unsigned int)&x70_text_view;
}
FM_ON(FM_BootSettings, fixture_init);
