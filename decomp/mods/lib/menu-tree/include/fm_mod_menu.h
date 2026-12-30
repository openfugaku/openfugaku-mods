#ifndef FM_MOD_MENU_H
#define FM_MOD_MENU_H

#include "fm_menu.h"

/* A body may place interface pages in its root without stock rows. */
struct FM_ModMenuRootPage {
    FM_MenuId page;
    enum FM_StockMenuPlace anchor;
    enum FM_StockMenuPlace before; /* FM_STOCK_MENU_PLACE_COUNT appends after the native tabs */
};
const struct FM_ModMenuRootPage *FM_ModMenu_rootPages(unsigned int *count);

/* The mod menu merges declared trees with the body's pages.
 *
 * The build writes the tables below from the mods' declarations. A node's
 * number is FM_ID_MOD_FIRST plus its place in FM_modMenuNodes, and a node's
 * children are consecutive, so a record holds only where they start. A tree
 * attached to another mod's node is already in that node's children; only a
 * tree attached to a stock node has an attachment record. The text, ROWS,
 * hook and view tables hold at most one row per node, in node order, and
 * each row starts with its node's number: the tree finds a node's row by
 * halving. */

struct FM_ModMenuNode {          /* 12 bytes */
    const char *label;           /* UTF-8; null for a value or command, which shows its action's */
    uint16_t parent;             /* node number, or 0 for a tree attached to a stock node */
    uint16_t first_child;        /* node number of the first child */
    uint16_t ref;                /* action number, or a link's target node number */
    uint8_t child_count;
    uint8_t kind;                /* enum FM_MenuKind */
};

struct FM_ModMenuAttachment {    /* 4 bytes */
    uint16_t root;               /* node number of the attached tree's root */
    uint8_t anchor;              /* enum FM_StockMenuPlace */
    uint8_t place;               /* FM_MOD_MENU_IN, _AFTER or _REPLACE */
};

enum FM_ModMenuPlace {
    FM_MOD_MENU_IN,              /* the tree's root is a child of the anchor */
    FM_MOD_MENU_AFTER,           /* the tree's root follows the anchor row */
    FM_MOD_MENU_REPLACE,         /* the tree's root takes the anchor row's place */
};

/* A record's kind for ROWS: not a node, but the place in its parent where
 * the computed rows go. */
#define FM_MOD_MENU_ROWS 0xffu

struct FM_ModMenuText {          /* a node's live text */
    uint16_t node;               /* node number */
    void (*text)(struct FM_Text *out);
    void (*label)(struct FM_Text *out);
};

struct FM_ModMenuRows {          /* ROWS: rows computed while the camera runs */
    uint16_t node;               /* the ROWS record's number; a row's id is this with its handle */
    int (*count)(uint32_t parent);
    void (*describe)(uint32_t item, struct FM_MenuNode *out);
    uint32_t (*item)(uint32_t parent, int index);   /* null: the handle is the position plus one */
    uint32_t (*parent)(uint32_t item);              /* null: every row is a row of the page */
};

/* A node's own callbacks: STATUS says whether it is hidden or disabled, and
 * a page's ENTER and LEAVE run when it is opened and closed. A page stock
 * lists through a body page runs those around that page: entered after the
 * body page is entered, left before it is left. ICON writes the node's icon. */
struct FM_ModMenuHooks {
    uint16_t node;
    uint16_t feature;                    /* one-based index into FM_modMenuFeatureKeys, 0 for none */
    enum FM_MenuStatus (*status)(void);  /* null: nothing to ask */
    void (*enter)(void);                 /* null: nothing on entering */
    void (*leave)(void);                 /* null: nothing on leaving */
    void (*icon)(struct FM_Icon *out);   /* null: the icon stays as it is */
};

struct FM_ModMenuViews {         /* ITEM_VIEW, DETAIL_VIEW */
    uint16_t node;
    uint16_t item_view, detail_view;
};

extern const struct FM_ModMenuNode FM_modMenuNodes[];
extern const uint16_t FM_modMenuNodeCount;
/* A tree with several places has one record per place, in the order written;
 * the first whose anchor the body maps is used. */
extern const struct FM_ModMenuAttachment FM_modMenuAttachments[];
extern const uint16_t FM_modMenuAttachmentCount;
extern const struct FM_ModMenuText FM_modMenuTexts[];
extern const uint16_t FM_modMenuTextCount;
extern const struct FM_ModMenuRows FM_modMenuRows[];
extern const uint16_t FM_modMenuRowsCount;
extern const uint32_t FM_modMenuFeatureKeys[];
extern const struct FM_ModMenuHooks FM_modMenuHooks[];
extern const uint16_t FM_modMenuHookCount;
extern const struct FM_ModMenuViews FM_modMenuViews[];
extern const uint16_t FM_modMenuViewsCount;
/* The declared views; view number 1 is the first. */
extern FM_MenuViewFunction *const *const FM_menuViews[];
extern const uint16_t FM_menuViewCount;

/* The label of declared node `index` (its place in FM_modMenuNodes) in the
 * camera's UI language, or null to show the declared English
 * (decomp/mods/locales/README.md): lib/actions' fm_text_pack.c answers it
 * from the SD card's language pack; this library's default, for a build
 * that writes no pack, answers null. */
const char *FM_ModMenu_label(unsigned int index);

/* A declared link in the subtree of page, or FM_MENU_NONE. This reads
 * declaration records only, including links whose targets are hidden. A
 * link to a stock row that a tree REPLACEs is a link to that tree too. */
FM_MenuId FM_ModMenu_linkTo(FM_MenuId page, FM_MenuId target);

/* The declared path of mod node `id` as "mod:<path>", or null for a node the
 * build names none of: a computed row, a group, and an interface's own nodes
 * (the build leaves an interface tree unnamed so it cannot pin itself). */
const char *FM_ModMenu_reference(FM_MenuId id);

/* The declared node a "mod:<path>" reference names, or FM_MENU_NONE. */
FM_MenuId FM_ModMenu_named(const char *reference);

/* Trees that can be placed at once. */
#define FM_MOD_MENU_PLACED 64

/* Publish the merged tree once the body is ready. The public readers
 * check readiness and normalize child indexes before calling these. */
void FM_ModMenu_publish(void);
enum FM_Result FM_ModMenu_getNode(FM_MenuId id, struct FM_MenuNode *out);
FM_MenuId FM_ModMenu_getChildId(FM_MenuId parent, int index);
FM_MenuId FM_ModMenu_getParentId(FM_MenuId id);
FM_MenuId FM_ModMenu_getRootId(void);
void FM_ModMenu_enter(FM_MenuId id);
void FM_ModMenu_leave(FM_MenuId id);

/* The body's page that holds what stock lists under declared page `page`, or
 * FM_MENU_NONE when stock lists nothing there the tree did not declare. The
 * projection answers for a page whose record `lib/menu` still holds
 * hand-written rows; the weak default answers none. */
FM_MenuId FM_ModMenu_bodyPage(FM_MenuId page);

/* Which row of the body's page `parent` stands for declared tree `root`, for
 * a body whose rows keep ids of their own (the records the build writes into
 * X-Processor 4's menus): the tree attached to that page takes the row's
 * place. -1 when no row does; the weak default knows of none. */
int FM_ModMenu_bodyRow(FM_MenuId parent, FM_MenuId root);

/* 0 when the record the body holds for an attached tree's root is hidden
 * with its feature: a tree attached in place of a stock row then leaves
 * that row listed. The weak default shows every tree. */
int FM_ModMenu_rootShown(FM_MenuId root);

/* The artwork the body's own record for `node` declares (the row icon its
 * mod's assets give the record), for a node that names no icon itself. The
 * projection answers; the weak default leaves `out` as it is. */
void FM_ModMenu_bodyIcon(FM_MenuId node, struct FM_Icon *out);
/* The id the body's settings know that record's value by, for a stock screen
 * that shows a mod's value beside its own; 0 for none, the weak default. */
unsigned int FM_ModMenu_bodySetting(FM_MenuId node);

/* Row `index` of the ROWS record `list` names: `list` is that record's
 * number, with the handle of the item whose rows they are (zero for a page's
 * own rows). A row's id carries its handle, and the provider reads a list's
 * rows from the id of one of them, so a list with no parent item is read
 * here rather than by naming a child of its own number. */
FM_MenuId FM_ModMenu_computedRow(FM_MenuId list, int index);

/* A declared or computed node as its mod describes it, without asking the
 * provider inside: a page moved a row at a time reports its declared
 * children. FM_Result_REJECTED for a node that is not a mod's. For the
 * records the build writes into stock's menus: stock asks them while it
 * reads its own tables, and an answer that read those tables again would
 * nest without end. */
enum FM_Result FM_ModMenu_ownNode(FM_MenuId id, struct FM_MenuNode *out);

#endif
