/* Node table: the pages a mod owns, keyed by the stock page each was copied
 * from. The table is the generalization of the earlier single `page`/`list`
 * statics; with one page registered every lookup answers as before. */
#include "fm_menu_nodes.h"

struct fm_menu_node_entry *fm_menu_nodes_find(struct fm_menu_nodes *nodes,
                                              const struct fm_menu_node *stock)
{
    for (unsigned int i = 0; i < nodes->count; ++i)
        if (nodes->entries[i].stock == stock)
            return &nodes->entries[i];
    return 0;
}

struct fm_menu_node_entry *fm_menu_nodes_find_owned(struct fm_menu_nodes *nodes,
                                                    const struct fm_menu_node *node)
{
    for (unsigned int i = 0; i < nodes->count; ++i) {
        const struct fm_menu_node_entry *entry = &nodes->entries[i];
        if (node == entry->page || node == entry->list)
            return &nodes->entries[i];
    }
    return 0;
}

int fm_menu_nodes_add(struct fm_menu_nodes *nodes, struct fm_menu_node *stock,
                      struct fm_menu_node *page)
{
    if (!stock || !page || nodes->count >= FM_MENU_NODE_CAPACITY)
        return -1;
    nodes->entries[nodes->count].stock = stock;
    nodes->entries[nodes->count].page = page;
    nodes->entries[nodes->count].list = 0;
    ++nodes->count;
    return 0;
}
