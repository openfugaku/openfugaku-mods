/* Raw stock child records, independent of visibility and presentation. */
#include "x70_menu_types.h"

int x70_menu_child_next(const struct x70_menu_node *node, unsigned int *raw,
    const struct x70_menu_child **child, const struct x70_menu_record **record)
{
    const struct x70_menu_child *entry;
    if (!node || !node->children_18 || *raw >= 1000u) return 0;
    entry = &node->children_18[*raw];
    if (!entry->node && entry->key == X70_MENU_CHILD_END_KEY) return 0;
    *child = entry;
    if (record) *record = node->records_1c ? &node->records_1c[*raw] : 0;
    ++*raw;
    return 1;
}

unsigned int x70_menu_node_setting(const struct x70_menu_node *node)
{
    return node ? (unsigned int)node->id_8 : 0;
}
