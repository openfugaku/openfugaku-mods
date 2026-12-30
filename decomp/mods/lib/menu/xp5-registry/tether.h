#ifndef FM_MENU_TETHER_H
#define FM_MENU_TETHER_H

#include "fm_menu_xp5.h"

struct fm_menu_tether_occurrence {
    struct fm_menu_node *picker;
    const struct fm_menu_node *parent;
    int index;
    int setting;
    int parent_key;
};

bool fm_menu_tether_parent_matches(const struct fm_menu_node *node,
    const struct fm_menu_tether_occurrence *occurrence);

struct fm_menu_node *fm_menu_tether_open(struct fm_menu_node *node,
    const struct fm_menu_node *active, const struct fm_menu_row *siblings,
    const struct fm_menu_tether_occurrence *occurrence);

/* The renderer follows registry children by setting and key. Only its
 * lookups use the copied parent; the cursor still owns the stock parent. */
struct fm_menu_node *fm_menu_tether_draw_parent(struct fm_menu_node *registered,
    const struct fm_menu_node *active, const struct fm_menu_tether_occurrence *occurrence);

#endif
