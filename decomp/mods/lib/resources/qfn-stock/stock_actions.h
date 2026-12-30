#ifndef QFN_STOCK_ACTIONS_H
#define QFN_STOCK_ACTIONS_H
#include "fujimod_actions.h"
#include "x70_mod_settings.h"

struct x70_menu_child;
struct x70_menu_record;

struct qfn_stock_value {
    unsigned int key, caption;
    const char *text;
    unsigned int primary, secondary;
    const char *name;
    unsigned int apply_key, flag;
    unsigned int mode_setting, mode_key;
};

/* Stock value semantics and live stock popup tables. Q/Fn menu records are
 * owned by resources/qfn-stock-menu. */
struct qfn_stock_action {
    struct fujimod_action action;
    /* A values action's choice capacity, or a popup action's live choice
     * count, generated with its table. Zero asks the reader to scan the
     * table for its terminator. */
    unsigned int label, setting, count;
    const struct qfn_stock_value *values;
    unsigned int (*current)(const struct qfn_stock_action *);
    void (*apply)(const struct qfn_stock_action *, unsigned int key);
    const struct x70_menu_child *popup_children;
    const struct x70_menu_record *popup_records;
};

extern const struct qfn_stock_action qfn_stock_actions[];
extern const unsigned int qfn_stock_action_count;
extern const struct qfn_stock_action qfn_stock_popup_actions[];
extern const unsigned int qfn_stock_popup_action_count;
extern const struct fujimod_action_ops qfn_stock_action_ops;

const char *qfn_stock_action_name_for_setting(unsigned int setting);
const struct fujimod_action *qfn_stock_action_for_setting(unsigned int setting);
unsigned int qfn_stock_resource(const struct qfn_stock_action *, unsigned int key);

/* A descriptor's own options, as its native operations read them: no
 * setting's override applies. */
unsigned int qfn_stock_count(const struct qfn_stock_action *);
unsigned int qfn_stock_key(const struct qfn_stock_action *, unsigned int index);
int qfn_stock_index(const struct qfn_stock_action *, unsigned int key);
/* The key the setting holds when an option lists it, else ACTION_VALUE_NONE. */
unsigned int qfn_stock_selected(const struct qfn_stock_action *);
int qfn_stock_allowed(const struct qfn_stock_action *, unsigned int key);
/* Apply as the Q/Fn action does: the descriptor's apply, then the input swap. */
void qfn_stock_commit(const struct qfn_stock_action *, unsigned int key);

unsigned int qfn_stock_current(const struct qfn_stock_action *);
unsigned int qfn_stock_iso_current(const struct qfn_stock_action *);
void qfn_stock_apply(const struct qfn_stock_action *, unsigned int);
/* Read the same native key that the menu applies, before Q/Fn overrides. */
unsigned int qfn_stock_menu_current(const struct qfn_stock_action *);
/* Apply a choice of a stock menu row's choice table as stock's menu does:
 * ui_apply_setting and the input swap, without the Q/Fn action providers
 * (a provider can give a key another meaning on Q/Fn, as aspect-ratio's
 * combined PIXEL action does). */
void qfn_stock_menu_apply(const struct qfn_stock_action *, unsigned int);
unsigned int qfn_stock_drive_current(const struct qfn_stock_action *);
void qfn_stock_drive_apply(const struct qfn_stock_action *, unsigned int);
unsigned int qfn_stock_dial_current(const struct qfn_stock_action *);

#endif
