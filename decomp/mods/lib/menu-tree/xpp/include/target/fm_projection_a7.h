#ifndef FM_PROJECTION_A7_H
#define FM_PROJECTION_A7_H

/* The functions of a native row record the build writes for a declared node
 * (fm_projection_a7_records.h). The record's context names the node: its
 * number, and for a row computed while the camera runs its place in the list,
 * plus one, in the high half. A computed list's pages share one page of
 * records, whose places are in the row that opened it. The engine applies a choice as the chooser's
 * cursor moves and applies the one it opened with on DISP/BACK; lib/settings
 * writes nothing while the menu is open, so only the value that stands is
 * saved. */
#include "fm_stock_menu.h"
#include "../../../include/fm_menu.h"
#include "x70_menu.h"

#define FM_PROJECTION_NODE(number) (number)
#define FM_PROJECTION_COMPUTED(number, place) ((number) | ((place) + 1u) << 16)
#define FM_PROJECTION_SHARED_PAGE (1u << 31)
#define FM_PROJECTION_PAGE_ROW(number, place) (FM_PROJECTION_SHARED_PAGE | FM_PROJECTION_COMPUTED(number, place))

/* A row's live value text: the record owns the buffer, which stock's
 * resource points at. */
struct FM_ProjectionText {
    struct xpp_menu_text resource;
    char utf8[sizeof ((struct FM_Text *)0)->utf8];
};
#define FM_PROJECTION_TEXT(name) \
    static struct FM_ProjectionText name = {.resource = {XPP_MENU_TEXT_MAGIC, name.utf8}}

extern const struct x70_menu_choices FM_Projection_choices;
/* The same for an action that keeps and restores its exact value itself. */
extern const struct x70_menu_choices FM_Projection_restoredChoices;
/* The same for a row computed while the camera runs, which has a chooser only
 * while its node is a value; a command or a row of text answers the press in
 * place. */
extern const struct x70_menu_choices FM_Projection_computedChoices;
/* The stock caption an option names, drawn in place of its text; 0 for none. */
unsigned int FM_Projection_choiceResource(const struct x70_menu_item *item, unsigned int index);
/* 1 for a projected value whose action requires an explicit choice (or no
 * longer resolves). Ordinary legacy menu items do not carry an action. */
int FM_Projection_choiceRequiresConfirmation(const struct x70_menu_item *item);
/* The title of a computed list's shared page: the row that opened it. */
const char *FM_Projection_pageTitle(const struct x70_menu_item *page);
int FM_Projection_visible(const struct x70_menu_item *item);
/* The declared node a row's record stands for, or FM_MENU_NONE for a row a mod writes itself. */
FM_MenuId FM_Projection_rowNode(const struct x70_menu_item *item);
/* Whether a mod wrote the record itself (1), and whether it is a place of a computed list (-1); else 0. */
int FM_Projection_rowOwn(const struct x70_menu_item *item);
int FM_Projection_activate(const struct x70_menu_item *item, int event);
int FM_Projection_show(const struct x70_menu_item *item, int event);
void FM_Projection_run(const struct x70_menu_item *item);
/* While a command row runs from stock's menu: answer the engine with `answer`, such as a native
 * page of its own to open, instead of staying on the row. 0 when no row is running. */
int FM_Projection_answer(int answer);
/* That page is about to close: the page it opened from lists its rows again. */
void FM_Projection_returnToRow(void);
/* A command only stock's Fn setting lists: the context is its action number. */
void FM_Projection_fnRun(const struct x70_menu_item *item);
int fm_feature_hidden(unsigned int key);
const char *FM_Projection_labelText(const struct x70_menu_item *item);
unsigned int FM_Projection_valueText(const struct x70_menu_item *item, struct FM_ProjectionText *out);

#endif
