/* Which rows a button can be given, compiled from menu_entries.c (test_assignable_rows.py puts the engine's own rule in
 * engine_functions.h). A row's list is the one its outermost page stands on. */
#include <assert.h>

enum { XPP_MENU_SETUP_BUTTONS = 4, XPP_MENU_EXCLUDE_FN = 1, XPP_MENU_EXCLUDE_Q = 2 };
struct xpp_menu_list { unsigned int list; };
struct xpp_menu_item {
    const struct xpp_menu_list *parent;
    const struct xpp_menu_item *parent_item;
    unsigned int assignment_exclusions;
};
struct entry_record { unsigned int assignment_exclusions; };
static const struct xpp_menu_list shooting = {1};
static const struct xpp_menu_item
    film_effects = {&shooting, 0, 0}, halation = {0, &film_effects, 0}, no_list = {0, 0, 0},
    rows[] = {{&shooting, 0, 0}, {0, &film_effects, 0}, {0, &halation, 0}, {0, &halation, XPP_MENU_EXCLUDE_FN},
              {0, &no_list, 0}};
static int entry_published(unsigned int e) { return e < sizeof rows / sizeof *rows; }
static unsigned int count_of(unsigned int e) { (void)e; return 5; }
static unsigned int setup_of(unsigned int e) { return rows[e].parent ? rows[e].parent->list : 0; }
static int is_item(unsigned int e) { (void)e; return 1; }
static const struct xpp_menu_item *item(unsigned int e) { return &rows[e]; }
static const struct entry_record *entry(unsigned int e) { static const struct entry_record none; (void)e; return &none; }
static int item_visible(const struct xpp_menu_item *owned) { (void)owned; return 1; }

#include "engine_functions.h"

int main(void)
{
    assert(assignable_entry(0, XPP_MENU_EXCLUDE_FN));                /* on the list itself */
    assert(assignable_entry(1, XPP_MENU_EXCLUDE_FN));                /* on a page */
    assert(assignable_entry(2, XPP_MENU_EXCLUDE_FN) == NESTED);      /* on a page of a page */
    assert(!assignable_entry(3, XPP_MENU_EXCLUDE_FN));
    assert(assignable_entry(3, XPP_MENU_EXCLUDE_Q) == NESTED);
    assert(!assignable_entry(4, XPP_MENU_EXCLUDE_FN));               /* a page on no list */
    return 0;
}
