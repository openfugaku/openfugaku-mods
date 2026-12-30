/* Test mod for lib/menu's X-T20 implementation: an X70_MENU_ITEM with a dynamic
 * catalog (one initial value, then three with the last refused by allowed())
 * under SAVE DATA SET-UP.
 * The callbacks take the shared struct x70_menu_item, as X70 sources do. Every apply also
 * posts a callback to the `ui` task with x70_menu_post, which counts its runs and asks
 * for a redraw of the page. */
#include "x70_menu.h"
#include "x70_menu_save_data.h"

volatile int catalog_test_current = 1;
volatile unsigned int catalog_test_count = 1;
volatile unsigned int catalog_test_applies;
volatile unsigned int catalog_test_refused;
volatile unsigned int catalog_test_posted, catalog_test_post_result = 0xffffffffu;

static void posted(void) { ++catalog_test_posted; x70_menu_redraw(); }

static const char *const names[] = { "ALPHA", "BRAVO", "CHARLIE" };

static unsigned int count(const struct x70_menu_item *item) { (void)item; return catalog_test_count; }
static const char *label(const struct x70_menu_item *item, unsigned int index)
{ (void)item; return index < 3 ? names[index] : ""; }
static int current(const struct x70_menu_item *item) { (void)item; return catalog_test_current; }
static void apply(const struct x70_menu_item *item, unsigned int index)
{
    (void)item;
    catalog_test_current = (int)index;
    ++catalog_test_applies;
    catalog_test_post_result = (unsigned int)x70_menu_post(posted);
}
static int allowed(const struct x70_menu_item *item, unsigned int index)
{ (void)item; if (index == 2) ++catalog_test_refused; return index != 2; }

static const struct x70_menu_choices catalog = { count, label, current, apply, allowed };

X70_MENU_ITEM(catalog_test_item, VALUE) = {
    .parent = &ui_save_data_menu_node, .key = X70_SAVE_DATA_MENU_KEY(0), .label = "CATALOG",
    .dynamic_choices = &catalog, .choice_capacity = 8,
};
