/* A page whose rows come after the tables were built (HIDE FILMS: the films register once the mods start). Its row has
 * a place in the list from the start, is hidden while the page is empty, and the other rows stay where they are.
 * engine_functions.h is lib/menu's own code (test_late_rows.py). */
#include "xpp_menu_entries.h"
#include "xpp_menu_hidden.h"
#include <assert.h>

struct menu_table { unsigned int property; };
struct menu_row { unsigned int key, child; };
struct menu_resource { unsigned int words[1]; };
struct xpp_menu_stock_list {
    struct menu_table *table;
    const struct menu_resource *stock_resources;
    unsigned int stock_rows;
    struct menu_row *rows;
    struct menu_resource *resources;
    const struct menu_row *stock_row_source;
};
enum { FILMS, TOOLS, NOTHING, PAGES };                  /* NOTHING declares no row */
enum { FILM_ROW, TOOL_ROW, ITEMS };
enum { SET_UP = 1, MENUCOM_PROPERTY = 6, ENTRY_ITEM = 0x7e80, PAGE_ITEM = 0x7ef8, ROW_END = 0x7ffffffe,
       STOCK_ORDER_ROWS = 64, STATUS_TOO_MANY = 1, STOCK_KEY = 0x20, ROOM = 2 };

static const struct xpp_menu_list set_up = {.list = SET_UP};
static const struct xpp_menu_item page_items[PAGES] = {
    {.parent = &set_up, .key = 1}, {.parent = &set_up, .key = 2}, {.parent = &set_up, .key = 3}};
static const struct xpp_menu_item *pages[PAGES] = {&page_items[FILMS], &page_items[TOOLS], &page_items[NOTHING]};
static const struct xpp_menu_item items[ITEMS] = {{.parent_item = &page_items[FILMS]},
                                                  {.parent_item = &page_items[TOOLS]}};
static const unsigned int page_count = PAGES, entries = ITEMS, xpp_entries = 0;
static unsigned int page_rows_of[PAGES], films, counted, xpp_menu_status;
static struct menu_table xpp_menu_pages[PAGES], xpp_menu_setup_options[ITEMS];

static const struct menu_row stock_row[1] = {{STOCK_KEY, 0}};
static const struct menu_resource stock_resource[1];
static struct menu_row rows[1 + ROOM + 1];
static struct menu_resource resources[1 + ROOM];
static const struct xpp_menu_stock_list list = {0, stock_resource, 1, rows, resources, stock_row};

static const struct xpp_menu_item *item(unsigned int e) { return &items[e]; }
static int page_index(const struct xpp_menu_item *page) { return (int)(page - page_items); }
static int page_of(unsigned int e) { return page_index(items[e].parent_item); }
static int is_item(unsigned int e) { (void)e; return 1; }
static int key_of(const struct xpp_menu_item *owned) { return owned->key; }
static int entry_published(unsigned int e) { (void)e; return 1; }
static int item_visible(const struct xpp_menu_item *owned) { return owned != &items[FILM_ROW] || films; }
/* What refresh_page_tree leaves: how many of the page's rows are visible. */
static void refresh_page(unsigned int p)
{
    unsigned int e;
    ++counted;
    page_rows_of[p] = 0;
    for (e = 0; e < entries; ++e) page_rows_of[p] += page_of(e) == (int)p && item_visible(item(e));
}
static const struct xpp_menu_stock_list *list_of(unsigned int l) { return l == SET_UP ? &list : 0; }
static unsigned int list_room(unsigned int l) { (void)l; return ROOM; }
static unsigned int rows_list(unsigned int l) { return l; }
static unsigned int setup_of(unsigned int e) { (void)e; return 0; }
static int stock_order(unsigned int l, const struct xpp_menu_stock_list *of, unsigned char *order)
{
    (void)l; (void)of; (void)order;
    return 0;
}
static void append_row(const struct xpp_menu_stock_list *to, unsigned int *n, unsigned int key,
                       const struct menu_table *child, unsigned int label)
{
    (void)child; (void)label;
    to->rows[to->stock_rows + (*n)++] = (struct menu_row){key, 0};
}
static const struct menu_table *caption_child(const struct xpp_menu_item *owned, const struct menu_table *child)
{
    (void)owned;
    return child;
}
static unsigned int entry_item(unsigned int e) { return ENTRY_ITEM + e; }
static unsigned int title_label(unsigned int e) { return e; }
static unsigned int page_label(unsigned int p) { return p; }
static int refresh_alias_page(const struct xpp_menu_item *opener, unsigned int parent, unsigned int l, unsigned int depth)
{
    (void)opener; (void)parent; (void)l; (void)depth;
    return 0;
}
static unsigned int custom_save_after_key_of(unsigned int e) { (void)e; return 0; }
static int item_property(unsigned int property) { return property == MENUCOM_PROPERTY; }
static int func_property(unsigned int property) { (void)property; return 0; }
static int quick_property(unsigned int property) { (void)property; return 0; }
static int entry_by_key(unsigned int key) { (void)key; return -1; }
static int entry_by_property(unsigned int property) { (void)property; return -1; }
static int entry_hidden(unsigned int e) { (void)e; return 0; }
static unsigned int count_of(unsigned int e) { (void)e; return 0; }
static int menu_mode(void) { return 1; }
static void note_open(void) {}
static void (*xpp_menu_stock_like)(unsigned int property, unsigned int *key);

#include "engine_functions.h"

static unsigned int state(unsigned int key)
{
    unsigned int args[2] = {MENUCOM_PROPERTY, key};
    return menucom_request_hook(args) ? args[0] : ~0u;
}

static void the_list_is_the_same(void)
{
    assert(rows[0].key == STOCK_KEY && rows[1].key == PAGE_ITEM + FILMS && rows[2].key == PAGE_ITEM + TOOLS);
    assert(rows[3].key == ROW_END && !xpp_menu_status);     /* and it holds no row for NOTHING */
}

int main(void)
{
    unsigned int p;
    for (p = 0; p < PAGES; ++p) refresh_page(p);            /* the boot table walk: no film yet */
    build_list_rows(SET_UP);
    the_list_is_the_same();
    assert(state(PAGE_ITEM + FILMS) == XPP_MENU_ROW_HIDDEN);
    assert(state(PAGE_ITEM + TOOLS) == XPP_MENU_ROW_ENABLED);
    films = 1;
    assert(state(PAGE_ITEM + FILMS) == XPP_MENU_ROW_ENABLED);
    assert(page_rows_of[FILMS] == 1);
    the_list_is_the_same();
    counted = 0;
    assert(state(PAGE_ITEM + FILMS) == XPP_MENU_ROW_ENABLED && !counted);   /* a page with rows is not counted again */
    assert(state(PAGE_ITEM + PAGES) == ~0u);                /* no page of ours: stock answers */
    return 0;
}
