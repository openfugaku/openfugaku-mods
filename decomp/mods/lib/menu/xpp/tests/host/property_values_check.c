/* xpp_menu_property_values and the accessors beside it, compiled from menu_entries.c (test_property_values.py puts the
 * engine's own functions in engine_functions.h): a catalog whose count changes after the engine built its tables. */
#include <assert.h>
#include <stddef.h>
#include <string.h>

enum { STATUS_TOO_MANY = 1, STATUS_BAD_ENTRY = 2, XPP_MENU_VALUES = 128, ENTRY_PROPERTY = 0x7000 };

struct xpp_menu_item;
struct xpp_menu_choices {
    unsigned int (*count)(const struct xpp_menu_item *);
    const char *(*label)(const struct xpp_menu_item *, unsigned int);
    int (*current)(const struct xpp_menu_item *);
    void (*apply)(const struct xpp_menu_item *, unsigned int);
    int (*allowed)(const struct xpp_menu_item *, unsigned int);
    int (*checkpoint)(void), (*restore)(void);
};
struct xpp_menu_choice { const char *name; int value; };
struct xpp_menu_item {
    const struct xpp_menu_choices *dynamic_choices;
    unsigned int choice_capacity;
    const struct xpp_menu_choice *choices;
    const char *const *choice_labels;
    int *value;
    void (*activate)(const struct xpp_menu_item *, unsigned int);
    const void *page;
};
struct xpp_menu_entry { unsigned int count, (*get)(void); };

static unsigned int xpp_menu_status, xpp_entries = 1, entries = 3, item_counts[2];
static unsigned int second(void) { return 1; }
static const struct xpp_menu_entry stock_like = {3, second};
static const struct xpp_menu_item *items[2];
static char labels[1][1];
static void prepare(void) {}
static int is_item(unsigned int e) { return e >= xpp_entries; }
static const struct xpp_menu_item *item(unsigned int e) { return items[e - xpp_entries]; }
static const struct xpp_menu_entry *entry(unsigned int e) { (void)e; return &stock_like; }
static int row_activates(const struct xpp_menu_item *owned) { return owned->activate != 0; }
static int item_visible(const struct xpp_menu_item *owned) { (void)owned; return 1; }
static const struct xpp_menu_choice *choice(const struct xpp_menu_item *owned, unsigned int n) { return owned->choices + n; }
static unsigned int value_label(unsigned int e, unsigned int v) { (void)e; (void)v; return 0; }

#include "engine_functions.h"

static unsigned int live;
static int in_use;
static const char *const names[] = {"DEFAULT", "A", "B", "C", "D", "REGISTERED LATER"};
static unsigned int count(const struct xpp_menu_item *owned) { (void)owned; return live; }
static const char *label(const struct xpp_menu_item *owned, unsigned int index) { (void)owned; return names[index]; }
static void apply(const struct xpp_menu_item *owned, unsigned int index) { (void)owned; (void)index; }
static int current(const struct xpp_menu_item *owned) { (void)owned; return in_use; }
static int not_the_second(const struct xpp_menu_item *owned, unsigned int index) { (void)owned; return index != 1; }
static const struct xpp_menu_choices catalog = {count, label, current, apply, not_the_second, 0, 0},
    deeds = {count, label, 0, apply, 0, 0, 0};
static const struct xpp_menu_choice two[] = {{"OFF", 0}, {"ON", 1}, {0, 0}};
static const char *const two_labels[] = {"OFF", "ON"};
static int two_value;
static const struct xpp_menu_item catalog_row = {.dynamic_choices = &catalog, .choice_capacity = 7},
    deeds_row = {.dynamic_choices = &deeds, .choice_capacity = 7},
    plain_row = {.choices = two, .choice_labels = two_labels, .value = &two_value};
static void open_editor(const struct xpp_menu_item *owned, unsigned int event) { (void)owned; (void)event; }
static const struct xpp_menu_item editor_row = {.choices = two, .choice_labels = two_labels, .value = &two_value,
    .activate = open_editor};

int main(void)
{
    enum { ENTRY = ENTRY_PROPERTY, CATALOG = ENTRY_PROPERTY + 2, PLAIN = ENTRY_PROPERTY + 4, NOBODY = ENTRY_PROPERTY + 6 };
    items[0] = &catalog_row;
    items[1] = &plain_row;
    live = 5;                                   /* the tables are built */
    item_counts[0] = choices_count(items[0]);
    item_counts[1] = choices_count(items[1]);
    assert(xpp_menu_property_values(CATALOG) == 5 && xpp_menu_property_values(PLAIN) == 2);
    assert(xpp_menu_property_values(ENTRY) == 3 && xpp_menu_property_values(NOBODY) == 0);
    assert(!xpp_menu_property_label(CATALOG, 5));

    live = 6;                                   /* a mod registers one more choice */
    assert(xpp_menu_property_values(CATALOG) == 6);
    assert(xpp_menu_property_label(CATALOG, 5) == names[5] && xpp_menu_property_allowed(CATALOG, 5));
    assert(!xpp_menu_property_allowed(CATALOG, 1) && !xpp_menu_property_label(CATALOG, 6));
    assert(count_of(1) == 6 && count_of(2) == 2);       /* the count the row's stored value is read against */

    live = 2;                                   /* and a shorter list does not offer what is gone */
    assert(xpp_menu_property_values(CATALOG) == 2 && !xpp_menu_property_label(CATALOG, 2));
    live = 0;                                   /* no answer keeps the last count */
    assert(xpp_menu_property_values(CATALOG) == 2 && xpp_menu_status == 0);
    live = 8;                                   /* more than the row declares is refused, not cut */
    assert(xpp_menu_property_values(CATALOG) == 2 && xpp_menu_status == STATUS_TOO_MANY);
    assert(xpp_menu_property_values(PLAIN) == 2 && xpp_menu_property_values(ENTRY) == 3);

    live = 5;                                   /* the value in use, not the 0 stock's getter needs */
    assert(xpp_menu_property_values(CATALOG) == 5);
    for (in_use = 0; in_use < 5; ++in_use) assert(xpp_menu_property_current(CATALOG) == in_use);
    assert(xpp_menu_property_current(CATALOG) == -1);   /* 5, past the list */
    in_use = -1;                                /* RECIPES before a recipe is applied */
    assert(get_of(1) == 0 && xpp_menu_property_current(CATALOG) == -1);
    two_value = 1;
    assert(xpp_menu_property_current(PLAIN) == 1 && xpp_menu_property_current(ENTRY) == 1);
    assert(xpp_menu_property_current(NOBODY) == -1);
    items[0] = &deeds_row;                      /* a catalog that names none ever */
    assert(xpp_menu_property_current(CATALOG) == -1);

    items[0] = &editor_row;                     /* a row whose .activate opens an editor: its value has a label, no list */
    item_counts[0] = 2;
    assert(xpp_menu_property_values(CATALOG) == 0 && xpp_menu_property_current(CATALOG) == -1);
    assert(xpp_menu_property_label(CATALOG, 1) && !strcmp(xpp_menu_property_label(CATALOG, 1), "ON"));
    assert(!xpp_menu_property_label(CATALOG, 2));
    return 0;
}
