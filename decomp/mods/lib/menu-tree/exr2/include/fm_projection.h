#ifndef FM_PROJECTION_H
#define FM_PROJECTION_H

/* Stock's own menus as an interface over the menu tree (lib/menu-tree
 * DESIGN.md, "Stock's own menus").
 *
 * The build writes, for each declared node stock's screens can draw, a
 * lib/menu record whose `tree_node` is the node's id and whose functions
 * are the ones below. lib/menu writes the record into stock's table as it
 * does any other; everything the row shows and does is read from the node
 * and done through its action, so the record says nothing of its own. The
 * implementation is compiled with lib/menu-tree, so every consumer of the
 * tree has the generated records. */

#include "fm_stock_menu.h"
#include "../../include/fm_menu.h"
#include "x70_menu.h"

/* The record the build wrote for node `node`, or null: a tool that knows a
 * row by its record finds the node's with this. A row computed while the
 * camera runs is found by its node too: its record names the list and the
 * place in it that the node answers. */
const struct x70_menu_item *FM_Projection_record(FM_MenuId node);

/* The tree's id for a page of stock's menu, from the body's stock menu
 * provider once it publishes; null while there is none, and a declared page
 * then lists only its own rows. */
extern FM_MenuId (*FM_Projection_stockPage)(const struct x70_menu_node *node);

/* 1 when the record's row is listed by a labeled group, whose own record is
 * its heading row: the tree lists the group as one child. */
int FM_Projection_listedByGroup(const struct x70_menu_item *item);

/* The tree row a record stands for: a record the build wrote for a row of
 * computed content names its list in tree_node and its place, plus one, in
 * context, so the row is FM_Menu_getChildId(list, place); past the list's
 * end there is none. The list's pages share one page of records, and a
 * record there names its place with FM_PROJECTION_PAGE_ROW: it stands for
 * the child at that place of the row that opened the page, and for nothing
 * while the page is closed. Any other record stands for the node tree_node
 * names. */
#define FM_PROJECTION_SHARED_PAGE 0x10000u
#define FM_PROJECTION_PAGE_ROW(place) (FM_PROJECTION_SHARED_PAGE | ((place) + 1u))
FM_MenuId FM_Projection_rowNode(const struct x70_menu_item *item);

/* A row of computed content: its label, as its node gives it. */
const char *FM_Projection_labelText(const struct x70_menu_item *item);
/* The title of a computed list's shared page: the label of the row that
 * opened it. */
const char *FM_Projection_pageTitle(const struct x70_menu_item *page);

/* A value: its action's options, as the record's choices. Rows of a computed
 * list share one record's choice storage (choice_values), and that record
 * answers for whichever of them has its popup open. */
extern const struct x70_menu_choices FM_Projection_choices;
/* A value's option name: what saved settings keep the option by (its own
 * name, or its caption when it gives none), or 0 past the options. */
const char *FM_Projection_choiceName(const struct x70_menu_item *item, unsigned int index);
/* A value of an action that declares a preview: stock's popup stages a
 * choice by asking the action to show it, and ends the preview when it
 * closes without committing (x70_menu.h, staged_changed and
 * staged_discarded). */
void FM_Projection_staged(const struct x70_menu_item *item, int index);
void FM_Projection_discarded(const struct x70_menu_item *item, int previous);
/* A value whose options carry artwork: the caption resource of choice
 * `index`, or 0 when it names none (x70_menu.h, choice_resource_fn). */
unsigned int FM_Projection_choiceResource(const struct x70_menu_item *item, unsigned int index);
/* A command: OK applies its action. */
int FM_Projection_activate(const struct x70_menu_item *item, int event);
/* A row of text: the node's value, and the artwork resource its text
 * function names (a row that shows its option's pictogram shows this). */
const char *FM_Projection_valueText(const struct x70_menu_item *item);
unsigned int FM_Projection_iconResource(const struct x70_menu_item *item);
unsigned int FM_Projection_valueResource(const struct x70_menu_item *item);
/* The node is not hidden, and is what the record shows: a row that opens a
 * page has a record of its own beside the one that shows a value. The node is
 * disabled, or its action is. */
int FM_Projection_visible(const struct x70_menu_item *item);
int FM_Projection_disabled(const struct x70_menu_item *item);
/* Nonzero while a record answers for one of stock's own lists (its menus,
 * its Q tiles on the same keys). A node whose status depends on the list it
 * is in reads stock's list context then; otherwise the menu tree is listing
 * it in its own place. */
int FM_Projection_answering(void);

#endif
