#ifndef X70_MENU_PAGE_BODY_H
#define X70_MENU_PAGE_BODY_H

/* A declared page's body (struct x70_menu_page.body) and what it receives
 * from the presenter that shows it. */

struct Focal_Row;
struct x70_menu_item;

/* A row the body lets the owner focus: a declared row by its index, or one
 * of the body's own (declared < 0) by a key of its own. */
struct x70_menu_page_body_row {
    int declared;
    unsigned int key;
    const char *label;
};

/* The body's focusable rows in focus order, the focused one (-1: none) and
 * whether a popup of the body's own holds the keys. */
struct x70_menu_page_body_focus {
    const struct x70_menu_page_body_row *rows;
    unsigned int count;
    int focused;
    unsigned char popup;
};

/* What a page body receives from its presenter. */
struct x70_menu_page_body_props {
    const struct x70_menu_item *opener;
    /* Leave the page, as BACK at its top would. */
    void (*back)(void *context);
    /* The rows declared under the page, as the row list would show them:
     * row() fills one and returns 0 when it is absent; select() acts on it
     * as OK on it would in the list, a popup it opens pointing at the
     * element `anchor`. */
    unsigned int row_count;
    int (*row)(const void *context, unsigned int index, struct Focal_Row *row);
    void (*select)(void *context, unsigned int index, unsigned int anchor);
    /* Absent, or told the body's focus after each layout, for the
     * presenter's observers. */
    void (*focus)(void *context, const struct x70_menu_page_body_focus *focus);
    void *context;
    unsigned char accent; /* the menu's accent: enum Focal_AccentKind */
};

#endif
