#ifndef FM_MENU_STOCK_CHOICES_H
#define FM_MENU_STOCK_CHOICES_H

#include <stdbool.h>
#include <stdint.h>

#include "fm_menu_shadow_choices.h"

int FM_MenuStock_choiceSetting(unsigned int index);
const struct fm_menu_node *FM_MenuStock_choiceLayout(void);
/* After FM_MenuShadow_choice: the rows stock draws on a page of options. */
void FM_MenuStock_fitChoice(struct fm_menu_shadow_choice *choice);
int FM_MenuStock_prepareChoices(void);
/* The highlighted row of the list or detail the cursor is in, counted from its first row. */
unsigned int FM_MenuStock_choiceCursorRow(void);
/* What stock reads `list` as while it draws: the list, less the lists its rows open. */
void FM_MenuStock_setListView(const struct fm_menu_node *list, struct fm_menu_node *view);
void FM_MenuStock_setChoices(struct fm_menu_node *list,
                             struct fm_menu_shadow_choice *choices, unsigned int count);

/* A choice a body's binding edits outside the FUJIMOD page, such as a copied
 * stock picker. The binding registers it at FM_BootSettings; one per body. */
struct FM_MenuStockChoiceExtension {
    /* The choice active edits, or null. */
    const struct fm_menu_shadow_choice *(*choice)(const struct fm_menu_node *active);
    /* The node the registry answers for index while active is the cursor, or null. */
    struct fm_menu_node *(*lookup)(int index, const struct fm_menu_node *active);
    /* Called when OK is pressed on active at row; return true if handled. */
    bool (*confirm)(const struct fm_menu_node *active, unsigned int row);
    /* Return true to suppress stock's setting commit message on active at row. */
    bool (*suppress_commit)(const struct fm_menu_node *active, unsigned int row);
    /* Return true while active is a list whose highlighted row stock must not store: stock stores
     * the row under the highlight at once, and its own value for a key it does not know. OK on a
     * row still commits it, unless suppress_commit says otherwise. */
    bool (*stores_on_confirm)(const struct fm_menu_node *active);
    /* Put back what the extension wrote into stock's own nodes; called once at TEARDOWN. */
    void (*restore)(void);
    bool shadow_setting;
};
bool FM_MenuStock_extendChoices(const struct FM_MenuStockChoiceExtension *extension);

/* What stock's setting value map (menu_setting_value_map) calls with: the same
 * call, answered by stock's own mapping. */
typedef int (*FM_MenuStockValueMapStock)(unsigned int setting, int value, int from, int to);
/* A body feature answers the value map before stock does: `from` and `to` name
 * the value's domain (0 the row key, 1 storage, others codes stock's tables
 * hold). It may change the call, call `stock` and change its answer. One per
 * body, registered at FM_BootSettings; false when taken. */
typedef int (*FM_MenuStockValueMap)(unsigned int setting, int value, int from, int to,
                                    FM_MenuStockValueMapStock stock);
bool FM_MenuStock_extendValueMap(FM_MenuStockValueMap map);

/* A body feature sees every setting stock's menu command loops apply, with the
 * option (a row key) the cursor chose, and returns the option stock gets. A
 * highlight that only moves the cursor is not an apply. One per body,
 * registered at FM_BootSettings; false when taken. */
typedef unsigned int (*FM_MenuStockApply)(unsigned int setting, unsigned int option);
bool FM_MenuStock_extendApply(FM_MenuStockApply apply);

/* Whether `node` is the node of one of `count` choice rows at `rows`. The
 * rows are one array, so the address answers: no row is read. */
static inline bool FM_MenuStock_isChoiceRow(const struct fm_menu_shadow_choice *rows, unsigned int count,
                                            const struct fm_menu_node *node)
{
    uintptr_t first, offset;
    if (!rows || !count) return false;
    first = (uintptr_t)&rows[0].node;
    offset = (uintptr_t)node - first;
    return (uintptr_t)node >= first && offset % sizeof rows[0] == 0 && offset / sizeof rows[0] < count;
}

#endif
