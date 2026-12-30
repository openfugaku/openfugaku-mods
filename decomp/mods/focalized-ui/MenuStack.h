#ifndef FOCALIZED_MENU_STACK_H
#define FOCALIZED_MENU_STACK_H

/* The menu, shown from the menu tree (lib/menu-tree/DESIGN.md). Focalized
 * UI keeps a navigation stack of nodes and reads everything it shows
 * through FM_Menu_* and FM_Action_*: it does not know which provider a node
 * comes from.
 *
 * Opening a row enters its node and pushes it onto the stack; BACK leaves
 * it and pops. What a node on the stack shows is up to the node: one that
 * names a detail view is drawn by that view, a page lists its children, the
 * tree root shows tabs, and an ordinary choice presents options over its
 * opening row or directly over the picture when it is itself the root.
 * A value can also declare its own detail view. */

#include "fm_menu.h"

struct Focal_Row;

struct MenuStackProps {
    FM_MenuId root;                 /* the node the menu starts from */
    /* Where it opens: the root's page to show, then each page opened
     * inside the last, and the row of the innermost one to focus. */
    const FM_MenuId *path;
    const unsigned char *path_levels; /* native levels already owned by each path entry */
    int path_count;
    FM_MenuId focused;
    /* A value's picker opens on this option, or FM_ACTION_NONE for the
     * option its action holds now. */
    uint32_t option;
    /* The root opens with focus on its rail. */
    unsigned char rail;
    unsigned char suspended;        /* retain the path while stock draws */
    unsigned char close_picker;     /* closing the entry picker dismisses the session */
#if defined(XP4_TARGET) || defined(XPP_TARGET) || !defined(__arm__)
    unsigned char no_step_from_none; /* UP, DOWN and the dial do nothing while no row has focus */
    unsigned char no_prefetch;      /* lists build no rows ahead while at rest */
#endif
    void (*closed)(void *context);  /* BACK at the first node */
    /* Focus is on `row` of the page on top; `option` is the focused
     * option of its picker, and `rail` says focus is on the root's rail.
     * The same selection can be told again: keep only the latest. */
    void (*selected)(void *context, FM_MenuId row, uint32_t option, int rail);
    /* Synchronize a native page path when the user pushes or pops a page.
     * `page` is the row as the page lists it, which a link keeps for focus
     * and history; `target` is the node it shows (a link's target, else the
     * same id). A push returns how many native levels it opened, or -1 when
     * it cannot open them (the page does not open then); pop_page closes
     * that many. */
    int (*push_page)(void *context, FM_MenuId page, FM_MenuId target, FM_MenuId *focused);
    void (*pop_page)(void *context, FM_MenuId page, FM_MenuId target, unsigned int levels);
    /* A camera key no page took: nonzero takes it. */
    int (*app_key)(void *context, unsigned int key);
    void *context;
};

/* How the stack presents a detail view over the page that opened it. */
struct MenuOverlay {
    uint32_t anchor;       /* the element of the row that opened it, or 0 */
    uint32_t underneath;   /* the page it is presented over */
    unsigned char presented;           /* 0 while it moves out */
    /* A page of operations opens on this operation, or FM_MENU_NONE for
     * the first that can be chosen. */
    FM_MenuId focused;
    void (*dismiss)(void *context);    /* leave it: it moves out */
    void (*dismissed)(void *context);  /* it has moved out */
    /* It gives way to `row`, which opens where it was. */
    void (*open)(void *context, FM_MenuId row);
    void *context;
};

/* The detail view of a screen stock draws itself. */
FM_MenuViewFunction StockScreen;
/* A row's question, presented over the row's page. */
FM_MenuViewFunction MenuConfirmation;
/* A row's value editor: its fields on a page of their own. */
FM_MenuViewFunction MenuEditor;
/* A value previewed over the live image: the stock live picker. */
FM_MenuViewFunction MenuLivePicker;
/* RECIPE EDITOR: the recipe's settings in a column over the live image. The
 * recipe-editor mod defines it; 0 when that mod is absent. */
extern FM_MenuViewFunction MenuRecipeEditor __attribute__((weak));
/* A page of operations, presented over the row that opens it. */
FM_MenuViewFunction MenuActions;
/* A page of check boxes: the same window, whose rows toggle where they are. */
FM_MenuViewFunction MenuChecklist;
/* A row's frame screen, over stock's playback display. */
FM_MenuViewFunction MenuFrames;
/* A button's functions over its row, with stock's title and hints. */
FM_MenuViewFunction MenuFnAssignment;
int Focalized_MenuStack_filmEditorActive(void);

/* A value whose detail view is an editor of its own: the stack presents it
 * as a window over the value's row, and the row reads as an editor. */
int Focalized_MenuStack_valueHasWindow(const struct FM_MenuNode *node);
/* The row about to be opened is a slot of its page's view, an element with
 * no layer of its own: its box on the screen, for the window opened over
 * it. */
void Focalized_MenuStack_openingSlot(const struct FM_MenuRect *slot);

/* While the stack declares a view it presents over a page: how. */
const struct MenuOverlay *Focalized_MenuStack_overlay(void);

void MenuStack(struct MenuStackProps props);
#define MENU_STACK(...) MenuStack((struct MenuStackProps){__VA_ARGS__})

/* What a page on the stack is given. The stack remembers what the page
 * reports, so a page shown again opens where it was. */
struct MenuPageProps {
    FM_MenuId id;       /* the node the page shows */
    FM_MenuId first;    /* the root: its child to show first, or 0 */
    FM_MenuId focused;  /* the row to focus first, or FM_MENU_NONE */
    /* Enter `row`, a child as its parent lists it, and push it. `anchor` is
     * the element it is drawn in, or 0. */
    void (*open)(void *context, struct FM_MenuRef row, uint32_t anchor);
    /* Focus is on `row`, inside these nodes of the page (the chosen tab,
     * the row's groups), outermost first. `cell` is the element the row is
     * drawn in, or 0 when no row has focus. */
    void (*focus)(void *context, FM_MenuId row, const FM_MenuId *within, int count,
                  uint32_t cell);
    /* Leave this page, as BACK does. */
    void (*back)(void *context);
    void *context;
    /* The root: focus its rail first. */
    unsigned char rail;
    /* Focus entered (1) or left (0) the root's rail. */
    void (*rail_focused)(void *context, int focused);
    unsigned char accent;  /* enum Focal_AccentKind */
    /* A live stock list supplies focus. A preview has no selectable rows. */
    unsigned char follow_page_focus, preview;
#if defined(XP4_TARGET) || defined(XPP_TARGET) || !defined(__arm__)
    unsigned char no_step_from_none, no_prefetch;
#endif
};

/* The root: each of its pages as a tab, showing the rows of the chosen one. */
void MenuTabsPage(struct MenuPageProps props);
/* A page: its title over its rows. */
void MenuListPage(struct MenuPageProps props);
/* Whether page `node` is titled by its focused row, as stock's EDIT/SAVE
 * QUICK MENU names the function in its focused slot. A body whose menu has
 * such a page provides it; otherwise every page shows its own title. */
int Focalized_titledByFocus(const struct FM_MenuNode *node);
/* The row page `page` opens on: the one stock's own cursor lands on, or
 * FM_MENU_NONE. A body without such a cursor opens on the first row. */
FM_MenuId Focalized_openingRow(FM_MenuId page);
/* An option whose page `page` is a page of its own: OK chooses the option alone, and RIGHT opens the page and
 * applies nothing. The mark it shows at its right, or null for an option that opens its page as it is chosen. */
const char *Focalized_optionPageMark(FM_MenuId page);

/* A value whose action is a range: its steps on a slider. */
void MenuSlider(struct MenuPageProps props);

/* The rows of a page: its children in order, a group's in place under its
 * label. The toolkit owns focus among them; OK runs a command, flips a
 * toggle and opens anything else. A child that names an item view is drawn
 * by it. A page that names a detail view lays its children out itself with
 * FM_Menu_slot, and focus moves between the slots by their positions. */
struct MenuRowsProps {
    struct MenuPageProps page;
    uint32_t *target;          /* out: what takes focus to focus the rows */
    unsigned char full_page;   /* rows of a pushed page, not of the root's tab */
    unsigned char rail_focused, grouped;
    /* Another tab of the rail scrolls this list, so its rows are built ahead; other tabs jump or swap the list. */
    unsigned char rail_scrolls;
    /* A stock-driven list follows the cursor published with its rows. */
    unsigned char follow_page_focus;
    /* The followed cursor just moved to another tab: show its rows from the
     * first, under their heading. */
    unsigned char section_opened;
    unsigned char preview;       /* The rail owns focus while previewing these rows. */
    void (*focused_row_accessory)(void);
    /* The rail chose a part of the page: listed rows section_first to
     * section_end - 1 show, with the first that can take focus focused. A
     * new serial asks again. */
    int section_first, section_end;
    unsigned int section_serial;
    /* Grouped pages derive the rail's parts from their current layout: equal heights, or, with
     * section_groups, part n from the heading of group section_groups[n] to the next part's. */
    unsigned char section_part, section_parts;
#if defined(XP4_TARGET) || defined(XPP_TARGET) || !defined(__arm__)
    const FM_MenuId *section_groups;
#endif
    void (*section_rows)(void *context, const int *boundaries, unsigned int parts);
    /* The listed row the rail follows: the focused one while it is on
     * screen or the list is headed to it, and otherwise the top one. Called
     * with the page's context. */
    void (*row_shown)(void *context, int row);
};
void MenuRows(struct MenuRowsProps props);
#define MENU_ROWS(...) MenuRows((struct MenuRowsProps){__VA_ARGS__})

/* A value: the options of its action, presented over the page beneath. */
struct MenuPickerProps {
    FM_MenuId id;
    uint32_t anchor;      /* the row it was opened from; 0 presents a sheet */
    uint32_t underneath;  /* the page a sheet covers */
    uint32_t focused_key; /* the option it opens on, or FM_ACTION_NONE */
    unsigned char presented, accent;
    /* Focus moved to the option with this key. */
    void (*focused)(void *context, uint32_t key);
    /* An option opens its child page; BACK returns to this picker. */
    void (*open)(void *context, FM_MenuId page);
    void (*dismiss)(void *context);    /* it should move out */
    void (*dismissed)(void *context);  /* it has moved out */
    void *context;
};
void MenuPicker(struct MenuPickerProps props);
#define MENU_PICKER(...) MenuPicker((struct MenuPickerProps){__VA_ARGS__})

/* What the libraries of the page on top have open over it (menu_modal.h):
 * a dialog over the focused row, a text keyboard over the screen. */
struct MenuModalProps {
    uint32_t anchor;      /* the focused row's element, or 0 */
    uint32_t underneath;  /* the page a dialog is presented over */
    unsigned char accent;
};
void MenuModal(struct MenuModalProps props);
#define MENU_MODAL(...) MenuModal((struct MenuModalProps){__VA_ARGS__})

/* Row "row" as the rows of a page draw it, for tools. A group's heading is
 * its group's id. 0 when the node cannot be read. */
int Focalized_MenuRows_describe(FM_MenuId row, struct Focal_Row *out);
/* Option "index" of "value"'s action as the picker draws it, for tools. */
int Focalized_MenuPicker_describe(FM_MenuId value, int index, struct Focal_Row *out);
/* Operation "index" of page "page" as its list of operations draws it, for
 * tools. */
int Focalized_MenuActions_describe(FM_MenuId page, int index, struct Focal_Row *out);

/* The nodes on the stack being shown: 1 while only the root is. */
int Focalized_MenuStack_depth(void);
/* Where the menu is, for an opening that comes back to it (props `path` and `focused`): the root's page
 * shown and the pages opened inside it. How many it wrote, or 0 when they do not fit. */
int Focalized_MenuStack_place(FM_MenuId *path, int capacity, FM_MenuId *focused);
/* The open detail page, or FM_MENU_NONE at the root or while leaving. */
FM_MenuId Focalized_MenuStack_detail(void);
/* The element the focused row of the page shown is drawn in, or 0: what a
 * list opened from that row by something outside the stack points at. */
uint32_t Focalized_MenuStack_focusedCell(void);
/* The stack's navigation, the layer such a list is over, or 0. */
uint32_t Focalized_MenuStack_navigation(void);

/* The tree changed: what is shown reads it again at the next frame. */
void Focalized_MenuStack_changed(void);
/* Something outside the menu asks for BACK (a command that leaves its page). */
void Focalized_MenuStack_requestBack(void);
/* The page on top answered the options it opened from: its BACK leaves both. */
void Focalized_MenuStack_backThrough(void);
void Focalized_MenuStack_requestBackTo(FM_MenuId node);
FM_MenuId Focalized_MenuStack_photobookFilterOwner(FM_MenuId filter);
void Focalized_MenuStack_editPhotobook(void);
/* Something outside the menu asks it to close. */
void Focalized_MenuStack_requestClose(void);
/* Something outside the menu asks the page on top to open its row "row" (a
 * check box whose activation asks for the page the row opens). */
void Focalized_MenuStack_requestOpen(FM_MenuId row);
/* Carry an open request queued synchronously by a command action past the
 * revision bump emitted when that action finishes applying. */
void Focalized_MenuStack_refreshAppliedOpen(FM_MenuRevision before);

/* The node a listed node shows: a link's target, else the node itself. A
 * link that has a label of its own keeps it, with its icon. 0 when it
 * cannot be read. */
int Focalized_resolveNode(FM_MenuId id, struct FM_MenuNode *out);
/* A menu node's icon as a row's leading icon: its row in a list, or the
 * title of the page it opens. */
void Focalized_menuNodeIcon(struct Focal_Row *row, const struct FM_MenuNode *node);
#endif

