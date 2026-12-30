#ifndef QFN_STOCK_MENU_H
#define QFN_STOCK_MENU_H
#include "x70_qfn_native.h"
#include "x70_stock_actions.h"
#include "../qfn-stock/stock_actions.h"

struct qfn_stock_field_group {
    unsigned int setting;
    const struct x70_menu_node *popup;
    const struct x70_menu_child *children;
    const struct x70_menu_record *records;
    const struct x70_menu_child *q_children;
    const struct x70_menu_record *q_records;
};

struct qfn_stock_menu_popup_source {
    unsigned int setting;
    const struct x70_menu_node *popup;
    const struct x70_menu_child *children;
    const struct x70_menu_record *records;
    const struct x70_menu_child *q_children;
    const struct x70_menu_record *q_records;
    /* Live choice counts, generated with the tables. */
    unsigned int count, q_count;
};

struct qfn_stock_menu_action_artwork {
    unsigned int setting;
    const struct x70_menu_child *q_children;
    const struct x70_menu_record *q_records;
};

extern const struct qfn_stock_menu_popup_source qfn_stock_menu_popup_sources[];
extern const unsigned int qfn_stock_menu_popup_source_count;
extern const struct qfn_stock_menu_action_artwork qfn_stock_menu_action_artwork[];
extern const unsigned int qfn_stock_menu_action_artwork_count;
extern const struct x70_menu_choices qfn_stock_menu_choices;
extern const struct qfn_stock_field_group qfn_stock_field_groups[];
extern const unsigned int qfn_stock_field_group_count;
extern int qfn_stock_status;

const struct x70_qfn_binding *qfn_stock_menu_popup_binding_for_setting(unsigned int);
const struct x70_qfn_binding *qfn_stock_binding_for_setting(unsigned int);
const char *qfn_stock_menu_label(const struct x70_menu_item *);
unsigned int qfn_stock_menu_resource(const struct x70_menu_item *, unsigned int);
const char *qfn_stock_menu_value_name(void *, unsigned int);
int qfn_stock_menu_choice(void *, unsigned int, struct x70_qfn_stock_choice *);
void qfn_stock_menu_tile(const struct x70_menu_item *, unsigned int,
                         struct x70_menu_qtile_value *);
unsigned int qfn_stock_menu_column(const struct x70_menu_item *, unsigned int);

#endif
