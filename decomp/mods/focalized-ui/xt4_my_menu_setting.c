/* X-T4 2.12: SET UP > MY MENU SETTING, for the still pictures and for the movies. Stock keeps each list in 16
 * settings, packed, and fills its own pages from them in code of its own; here the same tables are read through
 * lib/menu-provider-stock/xp4 (FM_StockMenu_xp4OwnRow):
 *
 * - ADD ITEMS: stock's items by category, each ON while the list holds it. OK adds the item at the end, or takes it out.
 * - RANK ITEMS: the list. OK takes an item up (MOVE), OK on another row puts it there.
 * - REMOVE ITEMS: the list. OK asks stock's REMOVE or CANCEL. */
#include "fm_stock_menu_xp4.h"
#include "fm_stock_settings_xp4.h"
#include "xt4_own_settings.h"
#include "xpp_menu_lists.h"
#include <string.h>

extern unsigned int setp_get(unsigned int property, unsigned int bank);
extern void setp_set(unsigned int property, unsigned int value, unsigned int bank);
extern unsigned int conv_lookup(unsigned int property, unsigned int value, unsigned int from, unsigned int to);
/* Stock builds its MY MENU tab again at the next opening. */
extern volatile unsigned char my_menu_changed;
/* REMOVE and CANCEL, as stock's own page asks. */
extern const struct menu_table my_menu_remove_choices;

enum {
    SLOTS = 16, NO_ITEM = FM_XP4_SETTING_DEFAULT, EMPTY_KEY = 0x8d, NOT_HELD = -1,
    ITEMS_STILL = 0x380, ITEMS_MOVIE = 0x390,   /* the first slot of each list, and the tables of its items */
    SETTING_STILL = 0x37a, SETTING_MOVIE = 0x37b, LIST_STILL = 0x37e, LIST_MOVIE = 0x37f,
    MARK = 0x37c, MARK_ON = 0, MARK_OFF = 1, REMOVE = 0x37d, REMOVE_YES = 0,
    PAGES = 9,                                  /* a table that only groups rows */
    MENU_ROWS = 9,                              /* the conversion table of the menu's row keys */
    ADD_ROW = 0, RANK_ROW = 1,                  /* the rows of the setting's page */
    ROW_WORD = 1, CAPTION_WORD = 2, ROWS_MOST = 32, KEY = 0, STORED = 1, IN_USE = 0,
    SHARED_KIND = 7,                            /* SCREEN SET-UP's items, one table for both lists */
};

static unsigned char entered_movie;
static int taken = NOT_HELD;            /* the place RANK ITEMS has taken up */
static unsigned int taken_from;

static const struct menu_table *table_at(unsigned int address) { return FM_StockMenu_xp4Table(address); }

/* A slot holds an item as the first slot's conversion table numbers it, in both lists; an empty one reads back as a
 * row of the menu's own table that names nothing. */
static unsigned int item_key(unsigned int value) { return conv_lookup(ITEMS_STILL, value, STORED, KEY); }
static int empty(unsigned int value) { return value == NO_ITEM || conv_lookup(MENU_ROWS, value, STORED, KEY) == EMPTY_KEY; }

/* The list's items as stored, up to the first empty slot. */
static unsigned int read_list(unsigned int list, unsigned int items[SLOTS])
{
    unsigned int count;
    for (count = 0; count < SLOTS; ++count) {
        items[count] = setp_get(list + count, IN_USE);
        if (empty(items[count])) break;
    }
    return count;
}

static int write_list(unsigned int list, const unsigned int items[SLOTS], unsigned int count)
{
    unsigned int slot;
    if (!FM_StockSettingsXp4OnUiTask()) return 0;
    for (slot = 0; slot < SLOTS; ++slot) {
        const unsigned int value = slot < count ? items[slot] : NO_ITEM, was = setp_get(list + slot, IN_USE);
        if (slot < count ? was != value : !empty(was))
            setp_set(list + slot, value, IN_USE);
    }
    my_menu_changed = 1;
    taken = NOT_HELD;
    return 1;
}

static int held_at(unsigned int list, unsigned int item)
{
    unsigned int items[SLOTS], at, count = read_list(list, items);
    for (at = 0; at < count; ++at)
        if (item_key(items[at]) == item) return (int)at;
    return NOT_HELD;
}

/* The name of row key `item` among the tables of the items stock offers for the list. */
static unsigned int named_in(const struct menu_table *page, unsigned int item, struct FM_Text *name)
{
    unsigned int row;
    for (row = 0; page && row < ROWS_MOST && page->rows[row].key != (unsigned int)XPP_MENU_ROW_END; ++row) {
        if (page->rows[row].key != item || !page->rows[row].child) continue;
        FM_StockMenu_xp4Text(name, page->resources[row].words[page->resources[row].words[ROW_WORD] ? ROW_WORD :
                                                                CAPTION_WORD]);
        return 1;
    }
    return 0;
}

static const struct menu_table *setting_page(unsigned int list)
{
    return FM_StockMenu_xp4TableOf(list == ITEMS_MOVIE ? FOCAL_XP4_TABLE_MY_MENU_MOVIE : FOCAL_XP4_TABLE_MY_MENU_STILL);
}

static unsigned int item_name(unsigned int list, unsigned int item, struct FM_Text *name)
{
    const struct menu_table *setting = setting_page(list);
    const struct menu_table *add = setting ? table_at(setting->rows[ADD_ROW].child) : 0;
    unsigned int row, inner;
    for (row = 0; add && row < ROWS_MOST && add->rows[row].key != (unsigned int)XPP_MENU_ROW_END; ++row) {
        const struct menu_table *category = table_at(add->rows[row].child);
        if (!category) continue;
        if (category->property == ITEMS_STILL || category->property == ITEMS_MOVIE) {
            if (named_in(category, item, name)) return 1;
            continue;
        }
        for (inner = 0; inner < ROWS_MOST && category->rows[inner].key != (unsigned int)XPP_MENU_ROW_END; ++inner)
            if (category->rows[inner].child && named_in(table_at(category->rows[inner].child), item, name)) return 1;
    }
    return 0;
}

/* The list a table of items, or of the list itself, belongs to; 0 for any other table. */
static unsigned int list_of(const struct menu_table *table)
{
    switch (table->property) {
    case ITEMS_STILL: return table->kind == SHARED_KIND && entered_movie ? ITEMS_MOVIE : ITEMS_STILL;
    case ITEMS_MOVIE: return ITEMS_MOVIE;
    case LIST_STILL: return ITEMS_STILL;
    case LIST_MOVIE: return ITEMS_MOVIE;
    default: return 0;
    }
}

static int ranks(const struct menu_table *table)
{
    const struct menu_table *setting = table_at(table->parent);
    return setting && table_at(setting->rows[RANK_ROW].child) == table;
}

/* The words of a category, whose rows stock draws as its menu's tabs. */
static const char *category_name(unsigned int key)
{
    switch (key) {
    case 0x177: return "IMAGE QUALITY SETTING";
    case 0x178: return "AF/MF SETTING";
    case 0x179: return "SHOOTING SETTING";
    case 0x17a: return "FLASH SETTING";
    case 0x17b: return "MOVIE SETTING";
    case 0x17c: return "AUDIO SETTING";
    case 0x17d: return "TIME CODE SETTING";
    case 0x17e: return "SET UP";
    default: return 0;
    }
}

static void category_row(const struct menu_table *table, unsigned int raw, struct FM_StockMenuXp4OwnRow *out)
{
    const struct menu_table *up = table_at(table->parent);
    const char *name;
    if (!up) return;
    if (up->property == SETTING_STILL || up->property == SETTING_MOVIE) {
        name = category_name(table->rows[raw].key);
        if (!name) return;
        out->own = 1;
        strcpy(out->label, name);
        return;
    }
    /* SET UP's pages: the ones with items. */
    up = up->property == PAGES ? table_at(up->parent) : 0;
    if (up && (up->property == SETTING_STILL || up->property == SETTING_MOVIE)) {
        out->own = 1;
        out->hidden = !table->rows[raw].child;
    }
}

void Focalized_xt4MyMenuRow(const struct menu_table *table, unsigned int raw, struct FM_StockMenuXp4OwnRow *out)
{
    unsigned int items[SLOTS], count, list;
    int held;
    struct FM_Text name = {0};
    if (table->property == PAGES) {
        category_row(table, raw, out);
        return;
    }
    if (table->property == SETTING_STILL || table->property == SETTING_MOVIE) {
        if (table->rows[raw].key == ADD_ROW) return;
        out->own = 1;
        out->disabled = !read_list(table->property == SETTING_MOVIE ? ITEMS_MOVIE : ITEMS_STILL, items);
        return;
    }
    list = list_of(table);
    if (!list) return;
    out->own = 1;
    if (table->property == ITEMS_STILL || table->property == ITEMS_MOVIE) {
        const struct menu_table *mark = table_at(table->rows[raw].child);
        out->hidden = !mark || mark->property != MARK;
        if (out->hidden) return;
        out->has_key = 1;
        held = held_at(list, table->rows[raw].key) != NOT_HELD;
        out->key = held ? MARK_ON : MARK_OFF;
        out->disabled = !held && read_list(list, items) == SLOTS;
        return;
    }
    count = read_list(list, items);
    out->hidden = raw >= count;
    if (out->hidden) return;
    (void)item_name(list, item_key(items[raw]), &name);
    if (raw >= 9u) out->label[0] = '1';
    out->label[raw >= 9u] = (char)('0' + (raw + 1u) % 10u);
    out->label[1 + (raw >= 9u)] = ' ';
    memcpy(out->label + 2 + (raw >= 9u), name.utf8, sizeof out->label - 4u);
    out->label[sizeof out->label - 1u] = 0;
    if (ranks(table)) {
        out->command = 1;
        if (taken == (int)raw && taken_from == list) strcpy(out->value, "MOVE");
        return;
    }
    out->options = &my_menu_remove_choices;
    out->has_key = 1;
    out->key = FM_ACTION_NONE;
}

/* RANK ITEMS' OK. */
int Focalized_xt4MyMenuRun(const struct menu_table *table, unsigned int raw)
{
    unsigned int items[SLOTS], at, count, item;
    const unsigned int list = list_of(table);
    if (!list || !ranks(table)) return 0;
    count = read_list(list, items);
    if (raw >= count) return 0;
    if (taken == NOT_HELD || taken_from != list || (unsigned int)taken >= count) {
        taken = (int)raw;
        taken_from = list;
        return 1;
    }
    item = items[taken];
    for (at = (unsigned int)taken; at < raw; ++at) items[at] = items[at + 1u];
    for (; at > raw; --at) items[at] = items[at - 1u];
    items[raw] = item;
    return write_list(list, items, count);
}

/* An item's mark (ADD ITEMS) or REMOVE (REMOVE ITEMS), chosen on row `raw`. */
enum FM_StockMenuXp4Own Focalized_xt4MyMenuChoose(const struct menu_table *table, unsigned int raw,
                                                  unsigned int property, unsigned int key)
{
    unsigned int items[SLOTS], count, at;
    const unsigned int list = list_of(table);
    if (!list) return FM_STOCK_MENU_NOT_OWN;
    count = read_list(list, items);
    if (property == MARK) {
        const int held = held_at(list, table->rows[raw].key);
        if ((held == NOT_HELD) == (key == MARK_OFF)) return FM_STOCK_MENU_OWN_DONE;
        if (held == NOT_HELD) {
            if (count == SLOTS) return FM_STOCK_MENU_OWN_REFUSED;
            items[count++] = conv_lookup(ITEMS_STILL, table->rows[raw].key, KEY, STORED);
            return write_list(list, items, count) ? FM_STOCK_MENU_OWN_DONE : FM_STOCK_MENU_OWN_REFUSED;
        }
        raw = (unsigned int)held;
    } else if (key != REMOVE_YES) {
        return FM_STOCK_MENU_OWN_DONE;
    }
    if (raw >= count) return FM_STOCK_MENU_OWN_REFUSED;
    for (at = raw, --count; at < count; ++at) items[at] = items[at + 1u];
    return write_list(list, items, count) ? FM_STOCK_MENU_OWN_DONE : FM_STOCK_MENU_OWN_REFUSED;
}

int Focalized_xt4MyMenuOwns(unsigned int property) { return property == MARK || property == REMOVE; }

void FM_StockMenu_xp4Entered(const struct menu_table *page)
{
    if (page->property == SETTING_STILL || page->property == SETTING_MOVIE) {
        entered_movie = page->property == SETTING_MOVIE;
        taken = NOT_HELD;
    }
}
