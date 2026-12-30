/* Native XPP list binding ABI. Bindings own stock-prefix copies and pointer hooks;
 * the shared engine appends its declared items and fills copied resources. */
#ifndef XPP_MENU_LISTS_H
#define XPP_MENU_LISTS_H

struct menu_row { unsigned int key, child; };
struct menu_resource { unsigned int words[12]; };
/* The selected firmware's stock table header (struct menu_table), row-end key, ui_info bytes
 * and stock row lists: lib/menu/xpp-layout, generated from the target's menu_layout and the
 * firmware image. */
#ifndef XPP_MENU_LAYOUT_H
#include "xpp_menu_layout.h"
#endif
struct xpp_menu_stock_list {
    char *table;
    const struct menu_resource *stock_resources;
    unsigned int stock_rows, label_word;
    struct xpp_menu_head popup;   /* the header values of the list's stock popups */
    struct menu_row *rows;
    struct menu_resource *resources;
    const struct menu_row *stock_row_source; /* immutable firmware rows for refusal recovery */
};

/* A layout policy may prepare the engine-owned I.Q. stock prefix before first
 * publication. It never changes the immutable firmware resource source. */
extern struct menu_resource xpp_menu_image_resources[];
/* An order for an engine list's stock rows, which a mod may supply (menu_entries.c,
 * xpp_menu_stock_order): order[i] is the stock row position i shows; answer 1 to apply it. */
int xpp_menu_stock_order(unsigned int list, const struct menu_row *stock, unsigned int count,
    unsigned char *order);

#endif
