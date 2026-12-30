/* lib/menu/rows: menu rows read on demand.
 *
 * lib/menu is the single source of what the menus contain: stock tables plus
 * the mod rows its bindings merge into them. A caller asks for visible row
 * `index` of a node and gets a small struct filled from the tables at that
 * moment; nothing keeps a copy of a menu tree. Availability, labels and
 * values are read live on every call. Visible rows skip hidden ones (stock
 * availability 3, or a declaration whose visible callback returns 0).
 *
 * Rows of a declared lib/menu page (X70_MENU_ROW_DECLARED_PAGE) are read
 * inside its presentation scope (x70_menu_page_present), which installs the
 * opener their callbacks read. */
#ifndef X70_MENU_ROWS_H
#define X70_MENU_ROWS_H

#include "x70_menu_types.h"

struct fujimod_action;
struct x70_menu_item;

enum x70_menu_row_kind {
    X70_MENU_ROW_CHOICE,    /* one option of `choice`, or of the declaration's choices */
    X70_MENU_ROW_PAGE,      /* a list of `node`'s rows */
    X70_MENU_ROW_NATIVE,    /* stock owns the screen */
    X70_MENU_ROW_HEADING,   /* label only; the cursor skips it */
    X70_MENU_ROW_CHECKLIST, /* a page of `node`'s independent ON/OFF rows */
    X70_MENU_ROW_ACTIONS,   /* a popup of `node`'s native operations */
    X70_MENU_ROW_BACK,      /* the BACK row of an action popup */
    X70_MENU_ROW_COMMAND,   /* a declaration's activate (x70_menu_activate) */
    X70_MENU_ROW_VALUE,     /* a declaration that only shows its value; OK does nothing */
};

/* `node` is a declared lib/menu page. */
#define X70_MENU_ROW_DECLARED_PAGE 0x01u
/* The parent is an action popup; kind is BACK or NATIVE. */
#define X70_MENU_ROW_IN_ACTIONS 0x02u
/* `child` is an action popup. */
#define X70_MENU_ROW_OPENS_ACTIONS 0x04u
/* The declaration supplies its own choices (x70_menu_item_choice_*). */
#define X70_MENU_ROW_ITEM_CHOICES 0x08u
/* The value column shows a live stock caption, not the current option. */
#define X70_MENU_ROW_LIVE_CAPTION 0x10u
/* A declared checkbox row; X70_MENU_ROW_CHECKED is its state. */
#define X70_MENU_ROW_CHECKBOX 0x20u
#define X70_MENU_ROW_CHECKED 0x40u
/* Another setting holds this row's setting (face detection holds PHOTOMETRY):
 * stock draws the row in its disabled gray. */
#define X70_MENU_ROW_HELD 0x80u

struct x70_menu_row {
    const struct x70_menu_node *parent;
    const struct x70_menu_node *child;   /* parent's child-table node; null for options */
    const struct x70_menu_node *node;    /* what the row opens: child, or a declared page's node */
    const struct x70_menu_item *item;    /* mod declaration; null for stock rows */
    const struct fujimod_action *choice; /* the setting's action; null for none */
    unsigned int key;                    /* child key in parent */
    unsigned int label;                  /* stock text resource; 0 with label_text */
    const char *label_text;              /* declared label (UTF-8) */
    unsigned int icon;                   /* declared artwork or glyph; 0 for none */
    unsigned int setting;                /* setting ID; 0 for none */
    unsigned short raw;                  /* index in parent's child table */
    unsigned short index;                /* visible index */
    unsigned char kind;                  /* enum x70_menu_row_kind */
    unsigned char status;                /* stock availability: 0 or 1 enabled, 2 disabled */
    unsigned char flags;                 /* X70_MENU_ROW_* */
};

/* Visible rows of `node`; -1 when it has no readable table or a stock
 * availability is out of range. */
int x70_menu_node_row_count(const struct x70_menu_node *node);
/* Structural table bounds, including hidden rows. These do not read row
 * availability, labels or values. Unreadable tables have zero rows. */
unsigned int x70_menu_node_raw_count(const struct x70_menu_node *node);
/* Fill visible row `index` of `node`. Returns 0, or -1 past the last row. */
int x70_menu_node_row(const struct x70_menu_node *node, unsigned int index,
                      struct x70_menu_row *row);
/* Read row `raw` of `node`'s child table, shown or not: 1 with the row
 * filled for a shown row, 0 for a hidden one (its place, key, kind and what
 * it opens are filled, with status 3 and no label), -1 past the last row or
 * when unreadable. `index` is not
 * filled. */
int x70_menu_node_raw_row(const struct x70_menu_node *node, unsigned int raw,
                          struct x70_menu_row *row);
/* Stock availability (0..3) of the row with child key `key` in `node`, with
 * the declaration's heading and visibility applied (a hidden row is 3); -1
 * when `node` has no such row or is unreadable. */
int x70_menu_node_key_status(const struct x70_menu_node *node, unsigned int key);
/* The compact value stock's tree draws in the row's value column for option
 * `key` of `node` (record word 0), the live caption of LIVE_CAPTION rows, or
 * the artwork stock's caption draws in their place; 0 draws nothing. */
unsigned int x70_menu_row_value_resource(const struct x70_menu_row *row, unsigned int key);

/* A declaration's own choices (X70_MENU_ROW_ITEM_CHOICES): count, the
 * current index (ACTION_VALUE_NONE when unset) and an index's label. */
unsigned int x70_menu_item_choice_count(const struct x70_menu_item *item);
unsigned int x70_menu_item_choice_current(const struct x70_menu_item *item);
const char *x70_menu_item_choice_label(const struct x70_menu_item *item, unsigned int index);

/* Options of a stock choice table, as stock's option popup lists them:
 * hidden options (availability 3) are left out, except in numeric field
 * tables. `shown` returns the option's raw index or -1. */
int x70_menu_node_option_shown(const struct x70_menu_node *node, unsigned int key);
unsigned int x70_menu_node_option_count(const struct x70_menu_node *node);
/* Shown option `index`'s key; ACTION_VALUE_NONE past the end. */
unsigned int x70_menu_node_option_key(const struct x70_menu_node *node, unsigned int index);
/* The option's popup caption (UTF-8, truncated on a character boundary);
 * omit_icon removes its leading glyph when the caller draws the separate
 * artwork below. Empty when the option is not shown or has artwork only. */
void x70_menu_node_option_caption(const struct x70_menu_node *node, unsigned int key,
                                  int omit_icon, char *out, unsigned int capacity);
unsigned int x70_menu_node_option_artwork(const struct x70_menu_node *node, unsigned int key);

/* One tab of a menu root's tab rail. Its rows are rows
 * first_row..first_row + row_count - 1 of `root`; a foreign tab previews
 * another root, which entering it switches to. */
struct x70_menu_tab {
    const struct x70_menu_node *root;
    unsigned int title, title_vector;    /* section heading text resource and vector */
    unsigned int tab_vector;             /* stock tab artwork; 0 for none */
    unsigned int badge_color;            /* RGBA mode box; 0 for the theme's */
    unsigned short first_row, row_count;
    unsigned char section_page, section_pages; /* zero-based page, total pages */
    unsigned char foreign;
};

#define X70_MENU_TAB_LIMIT 16u
/* The tab rail of the menu opened at `root`. Returns the tab count (at most
 * `capacity`), or -1 for an unsupported root or one that does not fit. */
int x70_menu_root_tabs(const struct x70_menu_node *root, struct x70_menu_tab *tabs,
                       unsigned int capacity);

#endif
