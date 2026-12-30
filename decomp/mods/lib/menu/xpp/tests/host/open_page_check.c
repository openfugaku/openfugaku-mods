/* The page the open table belongs to: menu_table_by_key_hook answers stock's search for a page's screen number with it,
 * and stock draws what it finds behind an open list of choices. And the row a page is left on when such a list closes.
 * And what a list still in the node means after the menu closed: nothing.
 * engine_functions.h is lib/menu's own code (test_open_page.py). */
#define XP4_TARGET 1
#include "xpp_menu_context.h"
#include "xpp_menu_entries.h"
#include <assert.h>

struct menu_table { unsigned int words[8]; };
struct menu_row { unsigned int key, child; };
enum { FILM_EFFECTS, LIGHT_LEAKS, PAGES };
enum { LEAKS, COLOR, OF_A_LIST, ROWS, DATE = ROWS, OF_SET_UP, ALL };       /* XPP_MENU_ENTRY rows, then items */
enum { REC_NUMBER = 0x93, PAGE_KEY = 0x99, ROW_END = 0x7ffffffe };

static const struct xpp_menu_item pages[PAGES], items[ALL - ROWS] = {{.parent_item = &pages[FILM_EFFECTS]}, {0}};
static const struct xpp_menu_entry rows[ROWS] = {[LEAKS] = {.parent_item = &pages[LIGHT_LEAKS]},
                                                 [COLOR] = {.parent_item = &pages[LIGHT_LEAKS]}};
static struct menu_table xpp_menu_pages[PAGES], xpp_menu_setup_options[ALL], stocks;
static unsigned int menu_node[3];           /* the open table, its id, the cursor's row */
static unsigned int ui_mode, menu_open;
static const struct xpp_menu_item focals, *focal_page_opener = &focals, *page_opener;
static const struct xpp_menu_item *page_openers[PAGES] = {&pages[FILM_EFFECTS], &pages[LIGHT_LEAKS]};
static int preparing_page;
static const unsigned int page_count = PAGES, entries = ALL, xpp_entries = ROWS, page_rows_of[PAGES] = {2, 2};
static const struct menu_row page_rows[PAGES][3] = {{{0x7f72, 0}, {0x7f73, 0}, {ROW_END, 0}},
                                                    {{0x7f17, 0}, {0x7f18, 0}, {ROW_END, 0}}};
#define PAGE_ROW_RECORDS(p) page_rows[p]

static int is_item(unsigned int e) { return e >= xpp_entries; }
static const struct xpp_menu_item *item(unsigned int e) { return &items[e - xpp_entries]; }
static const struct xpp_menu_entry *entry(unsigned int e) { return &rows[e]; }
static int page_index(const struct xpp_menu_item *page) { return (int)(page - pages); }
static unsigned int rec_page_index(unsigned int p) { (void)p; return REC_NUMBER; }

#include "engine_functions.h"

static int page_while_open(const struct menu_table *table)
{
    menu_node[0] = (unsigned int)table;
    return open_page();
}

static unsigned int key_after(const struct menu_table *table, unsigned int row, unsigned int number)
{
    menu_node[0] = (unsigned int)table;
    menu_node[2] = row;
    return returned_row_key(number);
}

static unsigned int found(unsigned int number)
{
    search(&number);
    return number;
}

static unsigned int found_by_one_number(unsigned int number)     /* a target without XPP_REC_PAGE_INDEX */
{
    search_of_set_up(&number);
    return number;
}

int main(void)
{
    (void)xpp_entries;
    assert(page_while_open(&stocks) == -1);
    assert(page_while_open(&xpp_menu_pages[FILM_EFFECTS]) == FILM_EFFECTS);
    assert(page_while_open(&xpp_menu_pages[LIGHT_LEAKS]) == LIGHT_LEAKS);
    assert(page_while_open(&xpp_menu_setup_options[LEAKS]) == LIGHT_LEAKS);
    assert(page_while_open(&xpp_menu_setup_options[COLOR]) == LIGHT_LEAKS);
    assert(page_while_open(&xpp_menu_setup_options[OF_A_LIST]) == -1);
    assert(page_while_open(&xpp_menu_setup_options[DATE]) == FILM_EFFECTS);
    assert(page_while_open(&xpp_menu_setup_options[OF_SET_UP]) == -1);

    assert(key_after(&xpp_menu_pages[LIGHT_LEAKS], 1, REC_NUMBER) == 0x7f18);
    assert(key_after(&xpp_menu_pages[FILM_EFFECTS], 1, REC_NUMBER) == 0x7f73);
    /* Stock's own answer stands: a page that opens, no such row, another list's memory, a list of stock, choices. */
    assert(key_after(&xpp_menu_pages[LIGHT_LEAKS], 0, REC_NUMBER) == ROW_END);
    assert(key_after(&xpp_menu_pages[LIGHT_LEAKS], 2, REC_NUMBER) == ROW_END);
    assert(key_after(&xpp_menu_pages[LIGHT_LEAKS], 1, 0x5e) == ROW_END);
    assert(key_after(&stocks, 1, REC_NUMBER) == ROW_END);
    assert(key_after(&xpp_menu_setup_options[COLOR], 1, REC_NUMBER) == ROW_END);

    /* Stock's menu is open on a list of LIGHT_LEAKS's. A half-press closes it, the node keeps the list, and Fujimod's menu
     * opens (focals). */
    menu_node[0] = (unsigned int)&xpp_menu_setup_options[LEAKS];
    ui_mode = MODE_REC;
    menu_open = 1;
    assert(found(REC_NUMBER) == (unsigned int)&xpp_menu_pages[LIGHT_LEAKS]);
    assert(found_by_one_number(PAGE_KEY) == (unsigned int)&xpp_menu_pages[LIGHT_LEAKS]);
    assert(found(0x5e) == 0x5e && found_by_one_number(0x5e) == 0x5e);
    assert(active_page_opener() == &pages[LIGHT_LEAKS]);
    menu_open = 0;
    assert(found(REC_NUMBER) == REC_NUMBER);
    assert(found_by_one_number(PAGE_KEY) == PAGE_KEY);
    assert(active_page_opener() == &focals);
    return 0;
}
