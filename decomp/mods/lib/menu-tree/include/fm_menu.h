#ifndef FM_MENU_H
#define FM_MENU_H

#include <stdbool.h>
#include <stdint.h>

#include "fm_action.h"
#include "fm_id.h"
#include "fm_menu_kind.h"
#include "fm_menu_revision.h"
#include "fm_stock_menu.h"

typedef uint32_t FM_ViewId;

/* The menu id naming stock-menu's place `place`, or FM_MENU_NONE. The
 * argument is an enum FM_StockMenuPlace; zero is its NONE. */
static inline FM_MenuId FM_Menu_placeId(unsigned int place)
{
    return place == 0 ? FM_MENU_NONE :
        FM_Id_make((uint16_t)(FM_ID_ANCHOR_FIRST + place - 1u), 0);
}


enum FM_MenuStatus {
    FM_MenuStatus_ENABLED,
    FM_MenuStatus_DISABLED,
    FM_MenuStatus_HIDDEN,
};

struct FM_MenuNode {             /* filled by getNode */
    FM_MenuId id;
    enum FM_MenuKind kind;
    enum FM_MenuStatus status;
    int child_count;             /* children of a page or group */
    FM_ActionId action;          /* FM_MenuKind_VALUE, FM_MenuKind_COMMAND: its action */
    FM_MenuId target;            /* FM_MenuKind_LINK: the node it refers to */
    FM_ViewId item_view;         /* 0, or the view that draws it in its parent */
    FM_ViewId detail_view;       /* 0, or the view that draws its detail */
    struct FM_Text label;        /* its name as an item; its title when opened */
    /* An info item's value; a page item's summary; a value item's own
     * short form, shown in place of its current option's caption. */
    struct FM_Text value;
    struct FM_Icon icon;
    /* A page's title when opened, where it says more than its label (the
     * setting a page is for); empty: the label. */
    struct FM_Text title;
    /* Optional stock presentation. Keep the node ABI independent of the
     * target header: a portable consumer can ask a native provider to
     * populate this struct without including the provider's target facts. */
    struct FM_Icon value_icon;
    unsigned char opens;
    unsigned char custom;
    unsigned char row_kind;
    /* A label over the rows that follow it, with no rows of its own: focus
     * passes it. A heading that owns rows is a FM_MenuKind_GROUP with a label,
     * which is not shown while it has no visible row. */
    unsigned char heading;
    unsigned short value_max_width;
};

/* The title node `node` is shown under when opened. */
static inline const char *FM_MenuNode_title(const struct FM_MenuNode *node)
{
    return node->title.utf8[0] ? node->title.utf8 : node->label.utf8;
}

FM_MenuId      FM_Menu_getRootId(void);
enum FM_Result FM_Menu_getNode(FM_MenuId id, struct FM_MenuNode *out);
FM_MenuId      FM_Menu_getParentId(FM_MenuId id);
FM_MenuId      FM_Menu_getChildId(FM_MenuId parent, int index);
enum FM_Result FM_Menu_getChildNode(FM_MenuId parent, int index, struct FM_MenuNode *out);

/* An ID obtained from a read is valid in that read's revision only. */
struct FM_MenuRef {
    FM_MenuId id;
    FM_MenuRevision revision;
};

enum FM_MenuRead {
    FM_MenuRead_OK,
    FM_MenuRead_UNSUPPORTED,
    FM_MenuRead_CHANGED,
};

/* On failure the output is unusable. readChild returns the listed node;
 * readRow follows links and returns the node it presents. */
enum FM_MenuRead FM_Menu_readNode(struct FM_MenuRef ref, struct FM_MenuNode *out);
enum FM_MenuRead FM_Menu_readChild(struct FM_MenuRef parent, int index,
                                  struct FM_MenuNode *out);
enum FM_MenuRead FM_Menu_readRow(struct FM_MenuRef ref, struct FM_MenuNode *out);

/* readRow in the tree as it is now. Another task can publish a change during
 * the read (the EXR II live preview reports each setting stock applies from
 * its timer task): a CHANGED read is read again in the newer revision, up to
 * FM_MENU_READ_TRIES reads, rather than taken for a missing row (Focalized
 * UI dropped the page for a frame and remounted its live picker on stock's
 * stale value). CHANGED only when every read raced a change. */
#define FM_MENU_READ_TRIES 4
enum FM_MenuRead FM_Menu_readRowNow(FM_MenuId id, struct FM_MenuNode *out);

#define FM_MENU_LINK_PATH 4

struct FM_MenuSelection {
    struct FM_MenuRef ref;
    struct FM_MenuNode node;
    FM_MenuId path[FM_MENU_LINK_PATH]; /* listed row through to its resolved target */
    unsigned int path_count;
};

typedef void FM_MenuOperation(const struct FM_MenuSelection *selected, void *context);

/* Reserve selection in the supplied revision, resolve the target and validate
 * the revision when releasing the reservation. The operation runs afterward
 * and must act on that target without resolving the live ID again. A busy
 * selection or a stale, unavailable or unreadable row runs no operation. */
enum FM_Result FM_Menu_dispatch(struct FM_MenuRef ref, FM_MenuOperation *operation,
                                void *context);

/* One row a page lists: its place among the page's children and its node. */
struct FM_MenuRow {
    int index;
    struct FM_MenuNode node;
};

/* Read every row a page lists in one call: each child index that names a
 * node, with that node and the same applied status FM_Menu_getNode reports,
 * in the order the page lists them. Returns the number written, or -1 when
 * `capacity` is too small or a row cannot be read. Reading a whole page this
 * way costs one guest call instead of one per child. */
int FM_Menu_getRows(FM_MenuId parent, struct FM_MenuRow *out, int capacity);

void FM_Menu_enter(FM_MenuId node);
void FM_Menu_leave(FM_MenuId node);
/* Nonzero while a menu interface shows the tree (between its first enter
 * and last leave). */
int FM_Menu_presenting(void);

/* A view draws one node differently from the interface's standard way: as an
 * item in its parent, or as what is shown when it is opened. */
struct FM_MenuView {
    FM_MenuId id;                    /* the node being drawn */
    const struct FM_MenuNode *node;  /* its description */
    bool focused;
    bool stripe;                     /* focused on a root page: wear its accent stripe */
};
typedef void FM_MenuViewFunction(const struct FM_MenuView *view);

/* The view a node names, or null when this build has no such view; the
 * interface then draws the node its standard way. */
FM_MenuViewFunction *FM_MenuView_function(FM_ViewId view);

/* Called by the view of a page or group for each child, where the child
 * goes. The interface that runs the view implements it: it draws the child
 * there with the child's own item view and owns focus and input. */
void FM_Menu_slot(FM_MenuId child);

/* Called by the view of a page: the child whose slot has focus, or
 * FM_MENU_NONE. */
FM_MenuId FM_Menu_focusedSlot(void);

/* Called by the view of a page with the number of slots it places in a row,
 * where a move past a row's last slot carries on at the next row's first.
 * A view that lays its slots out otherwise leaves it unset. */
void FM_Menu_columns(unsigned int columns);

/* Called by the view of a page to leave it, as BACK does. */
void FM_Menu_back(void);

/* Called by a command whose own screen takes the display: the menu closes,
 * in whichever interface shows it. FM_Result_REJECTED when the camera cannot
 * leave its menu now; nothing has changed then, and the command gives up. */
enum FM_Result FM_Menu_close(void);

/* The row a value's detail view is presented over, in screen coordinates:
 * its place and size, or 0 when the view is not presented over a row. The
 * interface's own coordinates, for a view that points at the row it edits. */
struct FM_MenuRect {
    float x, y, width, height;
};
int FM_Menu_anchor(struct FM_MenuRect *out);

#endif
