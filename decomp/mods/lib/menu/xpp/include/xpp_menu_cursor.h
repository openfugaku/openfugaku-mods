#ifndef FM_XPP_MENU_CURSOR_H
#define FM_XPP_MENU_CURSOR_H

/* Prefix of the active stock menu node. The body maps the symbol to stock's
 * table pointer, table key and raw row. */
struct FM_XppMenuCursor {
    const void *table;
    unsigned short key, reserved;
    unsigned int row;
    unsigned char trailing[];
};

extern volatile struct FM_XppMenuCursor menu_node;

/* Focus the open stock menu on raw_row (visible index visible_row) by writing
 * only the node cursor fields stock's own cursor keys change: physical row,
 * visible row and visible scroll origin. 1 when the node was updated. */
int xpp_menu_focus_row(unsigned int raw_row, unsigned int visible_row);

/* The open menu's visible row takes OK. */
int xpp_menu_visible_row_selectable(unsigned int visible_row);

/* Focus the selectable row next to visible row `choice`, so that one move
 * reaches it. For a list that applies every row its cursor passes. 0 leaves the
 * cursor where it is, and the caller walks. */
int xpp_menu_focus_beside(unsigned int choice);

#endif
