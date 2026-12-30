#ifndef FM_MENU_NODES_H
#define FM_MENU_NODES_H

#include "fm_menu_xp5.h"

struct fm_menu_shadow_choice;

/* A page the mod owns: the stock page it was copied from, the copy the cursor
 * sees, the setting list attached under it (null when the page has none), what
 * stock reads that list as while it draws (null for the list itself), and the
 * list's choice-editor rows. A node table holds one entry per page; the
 * count is the number registered. */
struct fm_menu_node_entry {
    struct fm_menu_node *stock;
    struct fm_menu_node *page;
    struct fm_menu_node *list;
    struct fm_menu_node *view;
    struct fm_menu_shadow_choice *choices;
    unsigned int choice_count;
};

/* The compile-time number of pages the node table holds: the FUJIMOD page's 16
 * setting lists and the lists nested in them, that page in each of the shooting,
 * movie and playback menus, and one more page; registration past it is refused,
 * never overwritten. */
#define FM_MENU_NODE_CAPACITY 40

struct fm_menu_nodes {
    unsigned int count;
    struct fm_menu_node_entry entries[FM_MENU_NODE_CAPACITY];
};

/* The page entry for a stock page, or null. Linear over the table. */
struct fm_menu_node_entry *fm_menu_nodes_find(struct fm_menu_nodes *nodes,
                                              const struct fm_menu_node *stock);

/* The page entry for an owned page or list node, or null. Linear over the
 * table. */
struct fm_menu_node_entry *fm_menu_nodes_find_owned(struct fm_menu_nodes *nodes,
                                                    const struct fm_menu_node *node);

/* Append an entry. Returns 0, or -1 when the table is full (the table is
 * never overwritten) or the page is null. */
int fm_menu_nodes_add(struct fm_menu_nodes *nodes, struct fm_menu_node *stock,
                      struct fm_menu_node *page);

#endif
