#ifndef FOCALIZED_MENU_MODEL_H
#define FOCALIZED_MENU_MODEL_H

#include "focal_action_kind.h"
#include "fujimod_actions.h"
#include "focal_footer.h"
#include "Grid.h"

struct fujimod_action;
struct x70_menu_node;
struct x70_menu_item;
struct Focal_Editor;
struct Focalized_MenuSource;

/* A small, stable locator for an on-demand row. Live components keep this
 * instead of copying the menu item's full presentation into UI state. */
/* Exact opening rows disambiguate shared native nodes (custom slots/books). */
struct Focalized_NativeParent {
    const struct x70_menu_node *parent, *node;
    unsigned int key;
};

/* One row of a menu, as Focalized UI presents it: filled on demand from lib/menu
 * by the menu source (Focalized_MenuSource.row) when the app needs the row, and
 * kept only by the app state that opened it (a page's owner, the popup's
 * row). Setting values are read through lib/actions when drawn, never copied
 * here. `choice` may point into the item itself (menu_action, stock_action):
 * copy an item with Focalized_MenuItem_copy. */
struct Focalized_RowDeclaration;

struct Focalized_MenuItem {
    unsigned char kind;                      /* enum Focal_ItemKind */
    unsigned char disabled;                  /* stock availability when read */
    unsigned char custom;                    /* custom settings carry this row's setting */
    unsigned short index;                    /* visible row index in stock_parent */
    unsigned int label;                      /* stock text resource, 0 when label_text */
    /* The row's icon: a font glyph, a vector id (a stock 0xff... bitmap or a
     * mod GVFF declaration) or a stock text resource whose leading glyph it
     * is; the body adapter resolves every other resource to one of these. */
    unsigned int icon_resource;
    const char *label_text;                  /* mod row label (UTF-8), else null */
    const struct fujimod_action *choice;     /* choice action; null when none */
    unsigned char commits_choice;           /* activating applies this row's key */
    const struct x70_menu_item *menu_item;    /* lib/menu choice, if supplied */
    struct fujimod_action menu_action;        /* Focalized UI adapter for lib/menu choices */
    const struct Focal_Editor *editor;       /* EDITOR */
    const struct Focalized_Frames *frames;       /* opens a frame screen (frames.h) */
    const struct x70_menu_node *stock_parent;/* stock menu containing this row */
    const struct x70_menu_node *stock_node;  /* what the row opens: its rows' node */
    unsigned int key;                        /* stock child key */
    /* The label's horizontal scale in stock's catalog, percent; 0 is 100. */
    unsigned char label_width;
    const struct Focal_FooterHint *footer_hints;
    unsigned char footer_hint_count;
    /* Compact stock tree value, distinct from the popup option caption. */
    unsigned int (*value_resource)(const struct Focalized_MenuItem *, unsigned int key);
    /* Stock popup rows: options come from stock_node's own choice table;
     * stock_choice keeps the setting's value semantics. */
    struct fujimod_action stock_action;
    const struct fujimod_action *stock_choice;
    /* Optional stock page title (including its icon) on a full-height popup. */
    unsigned int popup_title_resource;
    const char *popup_title_text;             /* declared page title, when supplied */
    const struct Focal_Grid *grid;            /* SUBMENU: full page tile layout */
    const struct Focalized_NativeParent *native_parents;
    unsigned int native_parent_count;
    const struct Focalized_RowDeclaration *declaration;
};

/* Copy an item, keeping `choice` on the copy's own adapters. */
void Focalized_MenuItem_copy(struct Focalized_MenuItem *out, const struct Focalized_MenuItem *item);

/* One tab of the tab rail (SET-UP 1, SET-UP 2, ...): rows
 * first_row..first_row + row_count - 1 of `node`, the tab's own menu root.
 * The rail holds both roots' tabs; moving between them only moves focus. */
struct Focalized_MenuTab {
    const struct x70_menu_node *node;
    unsigned int title;                      /* section heading text resource */
    unsigned int badge_color;               /* RGBA mode box, 0 uses the theme */
    unsigned int title_vector, tab_vector;   /* GVFF ids, 0 = none */
    unsigned short first_row, row_count;
    const struct Focal_FooterHint *footer_hints;
    unsigned char footer_hint_count;
    unsigned char section_page, section_pages; /* zero-based page, total pages */
    unsigned char accent_kind;  /* Focal_AccentKind, supplied by the body adapter */
};

/* Native identity metadata, including nodes assembled at runtime. The body
 * adapter supplies it; the app and its observers never decode stock tables. */
struct Focalized_MenuNodeInfo {
    unsigned int menu_id, type_code, setting_id;
    const struct x70_menu_node *parent;
};

/* What a Q tile's choices ask of the camera: whether stock lists option
 * `key` of `item` enabled (1 or 0, or -1 to ask the choice's action), and
 * the icon stock draws beside that option's caption, in icon_resource's form
 * (0 for none). The tree menu reads stock through lib/menu instead. */
struct Focalized_MenuSource {
    int (*option_status)(void *context, const struct Focalized_MenuItem *item, unsigned int key);
    unsigned int (*option_icon)(void *context, const struct Focalized_MenuItem *item,
                                unsigned int key);
    void *context;
};

#define FOCALIZED_MENU_TABS 16u

/* The menu opened at one stock root (shooting menu, SET-UP, playback menu):
 * its tab rail and where its rows come from. */
struct Focalized_MenuModel {
    const struct Focalized_MenuSource *source;
    const struct x70_menu_node *root;
    struct Focalized_MenuTab tabs[FOCALIZED_MENU_TABS];
    unsigned short tab_count;
    /* The root is entered directly as `entry`'s page (a tile grid), without
     * a parent page. */
    unsigned char has_entry;
    struct Focalized_MenuItem entry;
};

/* A menu of one empty tab, for an app that follows a native controller (Q). */
int Focalized_menuOpenEmpty(struct Focalized_MenuModel *out);

#endif
