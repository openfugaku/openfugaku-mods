/* Host stand-in for lib/menu/xpp's stock table types: the fields choices.c reads, with host
 * pointers. */
#ifndef XPP_MENU_LISTS_H
#define XPP_MENU_LISTS_H

struct menu_row { unsigned int key, child; };
struct menu_resource { unsigned int words[12]; };
struct menu_table {
    unsigned short property;
    const struct menu_row *rows;
    const struct menu_resource *resources;
};

#endif
