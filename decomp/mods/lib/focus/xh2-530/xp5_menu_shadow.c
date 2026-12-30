#include "xp5_menu_shadow.h"

void xp5_menu_copy(void *to, const void *from, size_t size)
{
    uint8_t *dst = (uint8_t *)to;
    const uint8_t *src = (const uint8_t *)from;
    for (size_t i = 0; i < size; ++i)
        dst[i] = src[i];
}

static int row_count(const struct xp5_menu_node *node)
{
    if (!node || !node->children)
        return -1;
    for (uint32_t i = 0; i <= XP5_MENU_MAX_ROWS; ++i)
        if (node->children[i].key == XP5_MENU_END_KEY)
            return (int)i;
    return -1;
}

static int row_index(const struct xp5_menu_node *node, int32_t key)
{
    int count = row_count(node);
    for (int i = 0; i < count; ++i)
        if (node->children[i].key == key)
            return i;
    return -1;
}

static void *take(struct xp5_menu_shadow *shadow, size_t size)
{
    size_t at = (shadow->used + 15u) & ~(size_t)15u;
    if (at + size > shadow->capacity)
        return 0;
    shadow->used = at + size;
    return shadow->arena + at;
}

int xp5_menu_attach_page(struct xp5_menu_shadow *shadow, struct xp5_menu_shadow_page *page,
                         struct xp5_menu_node *root, const struct xp5_menu_node *layout,
                         const struct xp5_menu_page_layout *attachment,
                         uint32_t title, uint32_t caption)
{
    shadow->used = 0u;
    shadow->levels = 0u;
    int root_count = row_count(root);
    int tab_idx = row_index(root, attachment->tab_key);
    if (root_count <= 0 || tab_idx < 0)
        return -1;
    struct xp5_menu_node *tab = root->children[tab_idx].child;
    int tab_count = row_count(tab);
    if (!tab || tab_count <= 0 || !tab->records || (uint32_t)tab_count >= XP5_MENU_MAX_ROWS)
        return -1;
    if (row_index(tab, attachment->page_key) >= 0)
        return -1;

    struct xp5_menu_node *root_copy = (struct xp5_menu_node *)take(shadow, sizeof *root_copy);
    struct xp5_menu_row *root_rows = (struct xp5_menu_row *)take(shadow, sizeof *root_rows * (size_t)(root_count + 1));
    struct xp5_menu_node *tab_copy = (struct xp5_menu_node *)take(shadow, sizeof *tab_copy);
    struct xp5_menu_row *tab_rows = (struct xp5_menu_row *)take(shadow, sizeof *tab_rows * (size_t)(tab_count + 2));
    uint8_t *tab_recs = (uint8_t *)take(shadow, XP5_MENU_RECORD_BYTES * (size_t)(tab_count + 2));
    if (!root_copy || !root_rows || !tab_copy || !tab_rows || !tab_recs)
        return -1;

    xp5_menu_copy(root_copy, root, sizeof *root_copy);
    xp5_menu_copy(root_rows, root->children, sizeof *root_rows * (size_t)(root_count + 1));
    root_rows[tab_idx].child = tab_copy;
    root_copy->children = root_rows;

    xp5_menu_copy(tab_copy, tab, sizeof *tab_copy);
    tab_copy->parent = root_copy;
    xp5_menu_copy(tab_rows, tab->children, sizeof *tab_rows * (size_t)tab_count);
    tab_rows[tab_count] = (struct xp5_menu_row){.key = attachment->page_key, .reserved = 0, .child = &page->node};
    tab_rows[tab_count + 1] = tab->children[tab_count];

    size_t stock_bytes = XP5_MENU_RECORD_BYTES * (size_t)tab_count;
    xp5_menu_copy(tab_recs, tab->records, stock_bytes);
    uint32_t entry[XP5_MENU_RECORD_BYTES / 4u] = {0};
    xp5_menu_copy(entry, tab->records, sizeof entry[0]);
    entry[2] = title;
    xp5_menu_copy(tab_recs + stock_bytes, entry, XP5_MENU_RECORD_BYTES);
    xp5_menu_copy(tab_recs + stock_bytes + XP5_MENU_RECORD_BYTES, tab->records + stock_bytes, XP5_MENU_RECORD_BYTES);
    tab_copy->children = tab_rows;
    tab_copy->records = tab_recs;

    shadow->stock[0] = root;
    shadow->copy[0] = root_copy;
    shadow->stock[1] = tab;
    shadow->copy[1] = tab_copy;
    shadow->levels = 2u;

    xp5_menu_copy(&page->node, layout, sizeof page->node);
    page->node.setting = tab->setting;
    page->node.parent = tab_copy;
    page->node.children = page->rows;
    page->node.records = (uint8_t *)page->records;
    page->rows[0] = (struct xp5_menu_row){.key = attachment->row_key, .reserved = 0, .child = 0};
    page->rows[1] = (struct xp5_menu_row){.key = XP5_MENU_END_KEY, .reserved = 0, .child = 0};
    for (uint32_t w = 0u; w < XP5_MENU_RECORD_BYTES / 4u; ++w) {
        page->records[0][w] = 0u;
        page->records[1][w] = UINT32_MAX;
    }
    page->records[0][0] = title;
    page->records[0][4] = caption;
    return 0;
}

int xp5_menu_build_choice(struct xp5_menu_shadow_choice *choice,
                          const struct xp5_menu_node *layout, struct xp5_menu_node *parent,
                          int32_t setting, uint32_t title, const uint32_t *labels,
                          struct xp5_menu_row *rows, uint32_t (*records)[XP5_MENU_RECORD_BYTES / 4u])
{
    if (!choice->current || !choice->apply || !choice->count || choice->count > XP5_MENU_MAX_ROWS)
        return -1;
    xp5_menu_copy(&choice->node, layout, sizeof choice->node);
    choice->node.parent = parent;
    choice->node.setting = setting;
    choice->node.children = rows;
    choice->node.records = (uint8_t *)records;
    for (uint32_t value = 0u; value < choice->count; ++value) {
        rows[value] = (struct xp5_menu_row){.key = (int32_t)value, .reserved = 0, .child = 0};
        for (uint32_t w = 0u; w < XP5_MENU_RECORD_BYTES / 4u; ++w)
            records[value][w] = 0u;
        records[value][0] = title;
        records[value][2] = labels[value];
        records[value][4] = labels[value];
    }
    rows[choice->count] = (struct xp5_menu_row){.key = XP5_MENU_END_KEY, .reserved = 0, .child = 0};
    for (uint32_t w = 0u; w < XP5_MENU_RECORD_BYTES / 4u; ++w)
        records[choice->count][w] = UINT32_MAX;
    return 0;
}

int xp5_menu_choice_commit(const struct xp5_menu_shadow_choice *choice, uint32_t value)
{
    return value < choice->count && choice->apply(choice->context, value);
}

struct xp5_menu_node *xp5_menu_shadow_map(const struct xp5_menu_shadow *shadow, struct xp5_menu_node *node)
{
    for (uint32_t i = 0u; i < shadow->levels; ++i)
        if (shadow->stock[i] == node)
            return shadow->copy[i];
    return node;
}

int xp5_menu_shadow_owns(const struct xp5_menu_shadow *shadow, const void *ptr)
{
    const uint8_t *p = (const uint8_t *)ptr;
    return p >= shadow->arena && p < shadow->arena + shadow->used;
}
