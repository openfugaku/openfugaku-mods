/* Resource ids are pointer-wide declaration addresses, usable in static tables. */
#include "x70_resources.h"
#include "x70_resource_pool.h"

X70_TEXT_RESOURCE(fixture_label) = { .magic = X70_TEXT_RESOURCE_MAGIC, .text = "LABEL" };
X70_SHARED X70_TEXT_RESOURCE(fixture_shared_label) = {
    .magic = X70_TEXT_RESOURCE_MAGIC, .text = "SHARED LABEL"
};
X70_SHARED X70_TEXT_RESOURCE(fixture_shared_bad_magic) = { .text = "BAD MAGIC" };
static const struct x70_text_resource fixture_unmarked = { .text = "UNMARKED" };
static const x70_resource_id fixture_ids[] = {
    X70_RESOURCE_ID(fixture_label), X70_RESOURCE_ID(fixture_unmarked)
};
static void fixture_build(const struct x70_text_pool_entry *entry, struct x70_text_resource *resource)
{
    resource->text = entry->index == 1 ? "ONE" : "OTHER";
}
X70_TEXT_POOL(fixture_texts, 4, fixture_build);

/* 1: the static id names the declaration. */
int fixture_declared(void)
{
    struct x70_text_view view;
    return (x70_text_view(fixture_ids[0], &view) == &fixture_label) |
        (x70_text_view(X70_RESOURCE_ID(fixture_shared_label), &view) == &fixture_shared_label) << 1;
}

/* Bit 0: an owner/index pair keeps its id; bit 1: a second index gets another
 * id; bit 2: both ids build marked resources into the view. */
int fixture_pool(void)
{
    struct x70_text_view view;
    const struct x70_text_resource *resource;
    x70_resource_id first = x70_text_pool_get(&fixture_texts, &fixture_texts, 1, 0, 0);
    x70_resource_id again = x70_text_pool_get(&fixture_texts, &fixture_texts, 1, 0, 0);
    x70_resource_id second = x70_text_pool_get(&fixture_texts, &fixture_texts, 2, 0, 0);
    int built = x70_text_id(first) && x70_text_id(second);
    resource = x70_text_view(first, &view);
    built = built && resource == &view.resource && resource->magic == X70_TEXT_RESOURCE_MAGIC &&
        view.owner == &fixture_texts && view.index == 1 && resource->text[0] == 'O' && resource->text[1] == 'N';
    resource = x70_text_view(second, &view);
    built = built && resource == &view.resource && view.index == 2 && resource->text[1] == 'T';
    return (first && first == again) | (second && second != first) << 1 | built << 2;
}

/* 0 when every invalid id is refused: a stock id, an unmarked declaration,
 * a misaligned id and a marked resource outside the mod region. */
int fixture_rejects(void)
{
    volatile struct x70_text_resource outside;
    outside.magic = X70_TEXT_RESOURCE_MAGIC;
    extern const unsigned char __x70mod_shared_end[];
    x70_resource_id truncated = (x70_resource_id)__x70mod_shared_end - sizeof(struct x70_text_resource) + 4;
    return (x70_text_id(0x895) != 0) | (x70_text_id(fixture_ids[1]) != 0) << 1 |
        (x70_text_id(fixture_ids[0] + 2) != 0) << 2 |
        (x70_text_id((x70_resource_id)&outside) != 0) << 3 |
        (x70_text_id(truncated) != 0) << 4 |
        (x70_text_id(X70_RESOURCE_ID(fixture_shared_bad_magic)) != 0) << 5;
}
