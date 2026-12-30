/* Host stand-in for lib/menu/xpp's stock table types: the X-T3 5.11 header
 * fields in the target's menu_layout order, with host pointers. */
#ifndef XPP_MENU_LISTS_H
#define XPP_MENU_LISTS_H

#define XPP_MENU_ROW_END 0x7ffffffeu

struct menu_row { unsigned int key, child; };
struct menu_resource { unsigned int words[12]; };
struct menu_table {
    unsigned short index;
    unsigned char kind;
    unsigned char flags;
    unsigned short property;
    unsigned short reserved;
    unsigned int rows_per_page;
    unsigned int zero;
    unsigned int parent;
    const struct menu_row *rows;
    const struct menu_resource *resources;
    unsigned int id;
};

/* The button stock's Fn list has open (lib/menu's generated layout names stock's byte). */
extern volatile unsigned char check_fn_index;
#define XPP_UI_INFO_FN_INDEX (&check_fn_index)

#endif
