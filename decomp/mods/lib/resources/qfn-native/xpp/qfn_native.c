/* resources/qfn-native on the X-Processor Pro 2.11: Q/Fn enrollment onto lib/menu's
 * automatic Fn and Q rows (README.md).
 *
 * The X70 object composes native append-only Q and Fn catalogs from the enrolled
 * declarations. On this body lib/menu's engine (lib/menu/xpp) already gives every
 * X70_MENU_ITEM with values a row in the stock Fn and Q value lists, so enrolling such an
 * item adds nothing: x70_qfn_menu_register() checks the declaration with the X70 rules
 * this body can apply, records it in the caller's adapter and returns 0, and
 * x70_qfn_native_bind() has nothing to build. An action-only item's .fn_action
 * supplies a direct Fn row through lib/menu; .activate alone serves its list row.
 *
 * Every other function of x70_qfn_native.h, x70_qfn_menu.h and x70_qfn.h is not defined
 * here (the assignment views, pickers, value nodes, catalog builders), so a mod that needs
 * one fails to link and the builder reports the name. No stock code is called, no stock
 * word is patched and nothing is written outside the adapters and this object's RAM. */
#include "x70mod.h"
#include "x70_qfn_native.h"

extern const struct x70_menu_item __x70_menu_items_start[], __x70_menu_items_end[];

/* Bits of x70_qfn_native_status: why an enrollment was refused. */
#define STATUS_BAD_DECLARATION 1u   /* the X70 would refuse it too */
#define STATUS_NOT_ON_CARD 2u       /* not an X70_MENU_ITEM declaration of this card */
#define STATUS_TILE 4u              /* a default Q tile: this body has no tile assignment */

X70_SHARED unsigned int x70_qfn_native_status;
/* Accepted enrollments: items with values (served by lib/menu's Fn and Q rows), and
 * action-only items (Fn row when they declare .fn_action). */
X70_SHARED unsigned int x70_qfn_native_rows, x70_qfn_native_actions;

static int refuse(unsigned int status)
{
    x70_qfn_native_status |= status;
    return -1;
}

/* The engine's own item table is built at the boot table walk, possibly after a mod's
 * init enrolls, so membership is read from the declarations' link section instead. */
static int on_card(const struct x70_menu_item *item)
{
    const struct x70_menu_item *declared;
    for (declared = __x70_menu_items_start; declared < __x70_menu_items_end; ++declared)
        if (declared == item) return 1;
    return 0;
}

int x70_qfn_menu_register(struct x70_qfn_menu_binding *adapter,
    const struct x70_menu_item *item, x70_action_t action, unsigned int tile, unsigned int label,
    x70_qfn_record *q_records, unsigned int records_capacity, unsigned int assignments)
{
    int choices;
    if (!adapter || !item || !label || adapter->item || assignments & ~X70_QFN_ASSIGN_BOTH ||
        ((assignments & X70_QFN_ASSIGN_Q) && !item->q_assignable) ||
        (item->parent_item && item->parent_item->page && !item->q_context_free))
        return refuse(STATUS_BAD_DECLARATION);
    if (!on_card(item)) return refuse(STATUS_NOT_ON_CARD);
    choices = item->dynamic_choices || item->choices;
    if (choices) {
        if (!q_records || !records_capacity || item->page ||
            (item->dynamic_choices ? !item->dynamic_choices->apply : !item->value))
            return refuse(STATUS_BAD_DECLARATION);
        /* The X70 seeds a default tile; here the owner assigns it in the stock Q editor. */
        if (tile != X70_QFN_NO_TILE) return refuse(STATUS_TILE);
    } else if ((!item->activate && !item->fn_action) || q_records || records_capacity ||
               tile != X70_QFN_NO_TILE || (assignments & X70_QFN_ASSIGN_Q)) {
        /* Direct Fn callbacks use lib/menu's Fn-only row. Legacy .activate-only
         * enrollment remains accepted for row actions. Neither has a Q value. */
        return refuse(STATUS_BAD_DECLARATION);
    }
    adapter->item = item;
    adapter->binding = (struct x70_qfn_binding) {
        .owner = item, .setting = &adapter->committed, .tile = tile, .label = label,
        .short_label = item->short_label, .assignments = assignments,
    };
    (void)action;
    if (choices) ++x70_qfn_native_rows;
    else ++x70_qfn_native_actions;
    return 0;
}

/* lib/menu builds the Fn and Q rows from the declarations themselves; nothing to compose. */
int x70_qfn_native_bind(void)
{
    return 0;
}
