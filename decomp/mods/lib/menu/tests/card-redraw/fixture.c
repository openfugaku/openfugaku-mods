/* Focused stock-idle proof. Only fixture-owned RAM changes on activation. */
#include "x70mod.h"
#include "fm_event.h"
#include "x70_menu.h"

extern struct x70_menu_node ui_edit_custom_setting_node, ui_select_custom_setting_node;
extern const struct x70_menu_item cr_card;
X70_SHARED unsigned int cr_generation;
X70_SHARED unsigned int cr_activations;
X70_SHARED unsigned int cr_value_reads, cr_last_value;

static const struct x70_menu_page page = { .title = "CARD REDRAW" };
static const char *value(const struct x70_menu_item *item)
{
    (void)item;
    WRITE(cr_value_reads, READ(cr_value_reads) + 1);
    WRITE(cr_last_value, READ(cr_generation));
    return READ(cr_generation) ? "SECOND VALUE" : "FIRST VALUE";
}
static int change(const struct x70_menu_item *item, int event)
{
    (void)item; (void)event;
    WRITE(cr_generation, !READ(cr_generation));
    WRITE(cr_activations, READ(cr_activations) + 1);
    /* The card key handler calls x70_menu_redraw after this returns. */
    return 1;
}
static int select_only(const struct x70_menu_item *item, int event)
{
    (void)item; (void)event; return 1;
}
X70_MENU_ITEM(cr_card, PAGE) = { .label = "CARD REDRAW", .page = &page };
X70_MENU_ITEM(cr_open, PAGE) = { .parent = &ui_edit_custom_setting_node, .key = 0,
    .label = "C1", .open_page = &cr_card, .context = 1 };
#define EDIT_SLOT(n,k) X70_MENU_ITEM(cr_edit_slot_##n, PAGE) = { \
    .parent = &ui_edit_custom_setting_node, .key = k, .label = "C" #n, \
    .open_page = &cr_card, .context = n }
EDIT_SLOT(2,1);
EDIT_SLOT(3,2);
EDIT_SLOT(4,3);
EDIT_SLOT(5,4);
EDIT_SLOT(6,5);
X70_MENU_ITEM(cr_edit_slot_7, PAGE) = { .parent = &ui_edit_custom_setting_node, .key = 6,
    .label = "C7", .open_page = &cr_card, .context = 7 };
X70_MENU_ITEM(cr_select, COMMAND) = { .parent = &ui_select_custom_setting_node, .key = 0,
    .label = "C1", .activate = select_only };
#define SELECT_SLOT(n,k) X70_MENU_ITEM(cr_select_slot_##n, COMMAND) = { \
    .parent = &ui_select_custom_setting_node, .key = k, .label = "C" #n, .activate = select_only }
SELECT_SLOT(2,1);
SELECT_SLOT(3,2);
SELECT_SLOT(4,3);
SELECT_SLOT(5,4);
SELECT_SLOT(6,5);
SELECT_SLOT(7,6);
X70_MENU_ITEM(cr_change, COMMAND) = { .parent_item = &cr_card, .key = 0,
    .label = "CHANGE VALUE", .activate = change };
X70_MENU_ITEM(cr_value, INFO) = { .parent_item = &cr_card, .key = 1,
    .label = "VALUE", .value_text = value };

/* Explicit API refresh: the scanner-context fixture calls this function,
 * then all dispatch, animation, raster and publication run normally. */
void cr_refresh(void)
{
    WRITE(cr_generation, !READ(cr_generation));
    x70_menu_redraw();
}
static volatile unsigned int exported;
static void keep_refresh(void) { exported = (unsigned int)&cr_refresh; }
FM_ON(FM_BootSettings, keep_refresh);

/* Parent-render boundary probe: registered after lib/menu's own resolver,
 * so it records the resolved root and the mode passed through. */
X70_SHARED unsigned int cr_parent_event, cr_parent_mode;
static unsigned int parent_probe(unsigned int event, unsigned int mode)
{
    WRITE(cr_parent_event, event);
    WRITE(cr_parent_mode, mode);
    return event;
}
static const struct x70_menu_selection_tree_handler parent_handler = {
    .resolve_parent = parent_probe
};
int cr_parent_probe(void) { return x70_menu_selection_tree_register(&parent_handler); }
static void keep_parent_probe(void)
{
    exported = (unsigned int)&cr_parent_probe;
    exported = (unsigned int)&x70_menu_list_node;
}
FM_ON(FM_BootSettings, keep_parent_probe);

/* Ordered seam observers: registered explicitly by the native ABI test. */
X70_SHARED unsigned int cr_seam_trace, cr_seam_event, cr_seam_stock;
static unsigned int seam_resolve_first(unsigned int event, unsigned int mode)
{
    (void)mode;
    WRITE(cr_seam_trace, READ(cr_seam_trace) * 10 + 1);
    return event + 1;
}
static unsigned int seam_resolve_second(unsigned int event, unsigned int mode)
{
    (void)mode;
    WRITE(cr_seam_trace, READ(cr_seam_trace) * 10 + 2);
    return event + 1;
}
static void seam_after(unsigned int event, unsigned int mode, int stock_drawn)
{
    (void)mode;
    WRITE(cr_seam_trace, READ(cr_seam_trace) * 10 + 3);
    WRITE(cr_seam_event, event);
    WRITE(cr_seam_stock, stock_drawn);
}
static const struct x70_menu_selection_tree_handler seam_first = {
    .resolve_parent = seam_resolve_first, .after_stock = seam_after
};
static const struct x70_menu_selection_tree_handler seam_second = {
    .resolve_parent = seam_resolve_second
};
int cr_seam_probe(void)
{
    int result = x70_menu_selection_tree_register(&seam_first);
    if (result) return result;
    result = x70_menu_selection_tree_register(&seam_first); /* idempotent */
    if (result) return result;
    return x70_menu_selection_tree_register(&seam_second);
}
static void keep_seam_probe(void) { exported = (unsigned int)&cr_seam_probe; }
FM_ON(FM_BootSettings, keep_seam_probe);
