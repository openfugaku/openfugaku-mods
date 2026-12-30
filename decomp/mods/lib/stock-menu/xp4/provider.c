/* The X-Processor 4 stock menu catalog: stock's menu tables read in place
 * and never written (../include/fm_stock_menu.h).
 *
 * Stock keeps each menu as a table header (struct FM_StockMenuXp4Table)
 * referencing a sentinel-terminated row list {key, child} and a parallel
 * array of 12-word resource records (word 0 title, word 1 caption, word 2
 * help). Keyed roots are looked up in the checked key_list table without
 * assuming a single-body layout; bodies with a separate MOVIE tab table
 * expose FM_STOCK_MENU_MOVIE while bodies whose MOVIE tab lives under the
 * REC tab table answer 0 for FM_STOCK_MENU_MOVIE.
 *
 * Lists that only stock's menu can run classify as FM_STOCK_MENU_COMMAND with
 * child = 0 and setting = 0, matching the fm_stock_menu.h contract: both
 * generated FM_STOCK_MENU_XP4_STOCK_ONLY_PROPERTIES (FORMAT, RESET, FACE/EYE
 * DETECTION SETTING, AF RANGE LIMITER) and structural row-choice lists whose
 * child table is a non-tab page-kind table with a non-zero word 1 value badge
 * resource (indicating the cursor row is the setting itself).
 *
 * Q menu and function-button layouts are not served by this read-only table
 * provider (capabilities reports {0, 0}). */
#include "fm_stock_menu_xp4_provider.h"

#define ROW_BITS 12u
#define ROW_MASK ((1u << ROW_BITS) - 1u)
#define ROW_HIDDEN 3u
#define MAX_PLACE_DEPTH 3u

enum {
    TITLE_WORD = 0,
    CAPTION_WORD = 1,
    /* On a non-tab page-kind table with child rows, word 1 holds the value
     * badge shown beside the parent row when the cursor row is the setting
     * itself; plain submenu pages leave word 1 zero and use word 2. */
    ROW_VALUE_WORD = 1,
    HELP_WORD = 2
};

static const unsigned int stockOnlyProperties[] = {
#define STOCK_ONLY_PROP(prop) (prop),
    FM_STOCK_MENU_XP4_STOCK_ONLY_PROPERTIES(STOCK_ONLY_PROP)
#undef STOCK_ONLY_PROP
};

struct PlaceEntry {
    FM_StockMenuPlace place;
    unsigned int tab_key;
    unsigned int depth;
    unsigned int keys[MAX_PLACE_DEPTH];
};

static const struct PlaceEntry places[] = {
#define PLACE_ROW(place, tab, depth, k0, k1, k2) {place, tab, depth, {k0, k1, k2}},
    FM_STOCK_MENU_XP4_PLACES(PLACE_ROW)
#undef PLACE_ROW
};

static const struct FM_StockMenuXp4Table *pages[FM_STOCK_MENU_XP4_PAGE_LIMIT];
static unsigned int pageCount;

#ifdef FM_STOCK_MENU_XP4_TEST_RESET
void FM_StockMenuXp4_reset(void)
{
    unsigned int i;
    for (i = 0; i < pageCount; ++i) pages[i] = 0;
    pageCount = 0;
}
#endif

static int alignedPtr(const void *ptr)
{
    return ptr && !((uintptr_t)ptr & 3u);
}

static int readable(const struct FM_StockMenuXp4Table *table)
{
    return alignedPtr(table) && alignedPtr(table->rows);
}

static int rowTotal(const struct FM_StockMenuXp4Table *table)
{
    unsigned int raw;
    if (!readable(table)) return -1;
    for (raw = 0; raw < FM_STOCK_MENU_XP4_ROW_LIMIT; ++raw)
        if (table->rows[raw].key == (uint32_t)FM_STOCK_MENU_XP4_ROW_END)
            return (int)raw;
    return -1;
}

static FM_StockMenuPage pageId(const struct FM_StockMenuXp4Table *table)
{
    unsigned int index;
    if (!table) return 0;
    for (index = 0; index < pageCount; ++index)
        if (pages[index] == table) return index + 1u;
    if (pageCount == FM_STOCK_MENU_XP4_PAGE_LIMIT) return 0;
    pages[pageCount++] = table;
    return pageCount;
}

static const struct FM_StockMenuXp4Table *pageTable(FM_StockMenuPage page)
{
    return page && page <= pageCount ? pages[page - 1u] : 0;
}

static FM_StockMenuRow rowId(FM_StockMenuPage page, unsigned int raw)
{
    return (page << ROW_BITS) | (raw + 1u);
}

static const struct FM_StockMenuXp4Table *tableByKey(unsigned int key)
{
    const struct FM_StockMenuXp4KeyEntry *entries = FM_STOCK_MENU_XP4_KEY_ENTRIES();
    unsigned int i;
    if (key == FM_STOCK_MENU_XP4_NO_KEY || !alignedPtr(entries)) return 0;
    for (i = 0; i < FM_STOCK_MENU_XP4_KEY_LIMIT; ++i) {
        if (!entries[i].table) return 0;
        if (entries[i].key == key)
            return readable(entries[i].table) ? entries[i].table : 0;
    }
    return 0;
}

static const struct FM_StockMenuXp4Table *rootTable(enum FM_StockMenuRoot root)
{
    const struct FM_StockMenuXp4Table *tab, *shooting;
    switch (root) {
    case FM_STOCK_MENU_SHOOTING:
        tab = tableByKey(FM_STOCK_MENU_XP4_REC_TAB_KEY);
        return tab && readable(tab->parent) ? tab->parent : 0;
    case FM_STOCK_MENU_SETUP:
        return tableByKey(FM_STOCK_MENU_XP4_SETUP_TAB_KEY);
    case FM_STOCK_MENU_PLAYBACK:
        tab = tableByKey(FM_STOCK_MENU_XP4_PLAYBACK_TAB_KEY);
        return tab && readable(tab->parent) ? tab->parent : 0;
    case FM_STOCK_MENU_MOVIE:
        tab = tableByKey(FM_STOCK_MENU_XP4_MOVIE_TAB_KEY);
        if (!tab || !readable(tab->parent)) return 0;
        shooting = rootTable(FM_STOCK_MENU_SHOOTING);
        return tab->parent != shooting ? tab->parent : 0;
    default:
        return 0;
    }
}

static int isTabTable(const struct FM_StockMenuXp4Table *table)
{
    if (!table || table->parent) return 0;
    return table == rootTable(FM_STOCK_MENU_SHOOTING) ||
        table == rootTable(FM_STOCK_MENU_PLAYBACK) ||
        table == rootTable(FM_STOCK_MENU_MOVIE);
}

static int playing(void)
{
    unsigned int mode = FM_STOCK_MENU_XP4_MODE();
    return mode == FM_STOCK_MENU_XP4_MODE_PLAY ||
        mode == FM_STOCK_MENU_XP4_MODE_SETUP_PLAY;
}

static int tableListed(const struct FM_StockMenuXp4Table *table)
{
    const struct FM_StockMenuXp4Table *setup = rootTable(FM_STOCK_MENU_SETUP);
    const struct FM_StockMenuXp4Table *playback = rootTable(FM_STOCK_MENU_PLAYBACK);
    const struct FM_StockMenuXp4Table *shooting = rootTable(FM_STOCK_MENU_SHOOTING);
    const struct FM_StockMenuXp4Table *movie = rootTable(FM_STOCK_MENU_MOVIE);
    const struct FM_StockMenuXp4Table *cur = table;
    unsigned int depth;
    for (depth = 0; cur && depth < FM_STOCK_MENU_XP4_DEPTH_LIMIT; ++depth) {
        if (setup && cur == setup) return 1;
        if (playback && cur == playback) return playing();
        if ((shooting && cur == shooting) || (movie && cur == movie)) return !playing();
        if (!cur->parent) return 1;
        cur = cur->parent;
    }
    return 1;
}

static int rowStatus(const struct FM_StockMenuXp4Table *table, unsigned int raw)
{
    int status = FM_STOCK_MENU_XP4_AVAILABILITY(
        (unsigned int)table->property, (unsigned int)table->rows[raw].key);
    return status >= 0 && status <= (int)ROW_HIDDEN ? status : -1;
}

static int isStockOnlyProperty(unsigned int property)
{
    unsigned int i;
    if (!property) return 0;
    for (i = 0; i < sizeof stockOnlyProperties / sizeof stockOnlyProperties[0]; ++i)
        if (stockOnlyProperties[i] == property) return 1;
    return 0;
}

static int isPageKind(unsigned int kind)
{
    return kind < 31u && ((1u << kind) & FM_STOCK_MENU_XP4_PAGE_KINDS) != 0;
}

static int isPageTable(const struct FM_StockMenuXp4Table *child, unsigned int total)
{
    unsigned int raw;
    if (!isPageKind(child->kind) || !total) return 0;
    for (raw = 0; raw < total; ++raw)
        if (child->rows[raw].child) return 1;
    return 0;
}

static FM_StockResource resourceWord(const struct FM_StockMenuXp4Table *table,
                                     unsigned int raw, unsigned int word)
{
    if (!alignedPtr(table->resources) || word >= FM_STOCK_MENU_XP4_RECORD_WORDS)
        return 0;
    return (FM_StockResource)table->resources[raw].word[word];
}

/* A non-tab page-kind table whose rows carry a non-zero word 1 (row value
 * badge) is a row-choice list where the cursor row is the setting itself
 * (FACE/EYE DETECTION SETTING, AF RANGE LIMITER, MF ASSIST, EVF BRIGHTNESS,
 * TIME DIFFERENCE, MIC LEVEL ADJUSTMENT, EDIT/SAVE QUICK MENU): plain
 * submenu pages leave word 1 zero and store captions in word 2. */
static int isRowChoiceTable(const struct FM_StockMenuXp4Table *child, unsigned int total)
{
    unsigned int raw;
    if (!alignedPtr(child->resources)) return 0;
    for (raw = 0; raw < total; ++raw)
        if (resourceWord(child, raw, ROW_VALUE_WORD) != 0) return 1;
    return 0;
}

static int fillRow(FM_StockMenuPage page, unsigned int index, struct FM_StockMenuItem *item)
{
    const struct FM_StockMenuXp4Table *table = pageTable(page), *child;
    int total, status, childTotal;
    FM_StockMenuPage childPage;
    if (!item) return -1;
    if (!table) return 0;
    total = rowTotal(table);
    if (total < 0) return -1;
    if (index >= (unsigned int)total) return 0;
    status = rowStatus(table, index);
    if (status < 0) return -1;

    child = table->rows[index].child;
    item->id = rowId(page, index);
    item->artwork = 0;
    item->child = 0;
    item->setting = 0;
    item->caption = resourceWord(table, index, CAPTION_WORD);

    if (isTabTable(table) && readable(child)) {
        childPage = pageId(child);
        if (!childPage) return -1;
        item->kind = FM_STOCK_MENU_PAGE;
        item->child = childPage;
        if (!item->caption && rowTotal(child) > 0)
            item->caption = resourceWord(child, 0, TITLE_WORD);
    } else if (!child || !readable(child)) {
        item->kind = FM_STOCK_MENU_COMMAND;
    } else {
        childTotal = rowTotal(child);
        if (childTotal < 0) return -1;
        if (childTotal == 0 || isStockOnlyProperty((unsigned int)child->property)) {
            item->kind = FM_STOCK_MENU_COMMAND;
        } else if (isPageTable(child, (unsigned int)childTotal)) {
            if (isRowChoiceTable(child, (unsigned int)childTotal)) {
                item->kind = FM_STOCK_MENU_COMMAND;
            } else {
                childPage = pageId(child);
                if (!childPage) return -1;
                item->kind = FM_STOCK_MENU_PAGE;
                item->child = childPage;
            }
        } else {
            item->kind = FM_STOCK_MENU_SETTING;
            item->setting = (FM_StockSetting)child->property;
        }
    }

    item->listed = status != (int)ROW_HIDDEN && tableListed(table);
    item->key = (unsigned int)table->rows[index].key;
    item->status = (unsigned int)status;
    return 1;
}

static int findRowByKey(const struct FM_StockMenuXp4Table *table, unsigned int key,
                        unsigned int *index)
{
    int total = rowTotal(table);
    unsigned int raw;
    if (total < 0) return -1;
    for (raw = 0; raw < (unsigned int)total; ++raw) {
        if (table->rows[raw].key == key) {
            *index = raw;
            return 1;
        }
    }
    return 0;
}

static int resolveRow(FM_StockMenuRow row, FM_StockMenuPage *page, unsigned int *index)
{
    FM_StockMenuPage p;
    unsigned int raw;
    if (!row) return 0;
    p = row >> ROW_BITS;
    raw = row & ROW_MASK;
    if (!raw || !pageTable(p)) return 0;
    *page = p;
    *index = raw - 1u;
    return 1;
}

int FM_StockMenu_capabilities(struct FM_StockMenuCapabilities *out)
{
    if (!out) return -1;
    out->q_layout = 0;
    out->fn_layout = 0;
    return 1;
}

int FM_StockMenu_root(enum FM_StockMenuRoot root, FM_StockMenuPage *page)
{
    const struct FM_StockMenuXp4Table *table;
    FM_StockMenuPage id;
    if (!page) return -1;
    table = rootTable(root);
    if (!table) return 0;
    id = pageId(table);
    if (!id) return -1;
    *page = id;
    return 1;
}

int FM_StockMenu_place(FM_StockMenuPlace place, FM_StockMenuRow *row)
{
    unsigned int i, step, raw;
    const struct PlaceEntry *entry = 0;
    const struct FM_StockMenuXp4Table *cur, *parent;
    FM_StockMenuPage id;
    int total, found;
    if (!row) return -1;
    for (i = 0; i < sizeof places / sizeof places[0]; ++i) {
        if (places[i].place == place) {
            entry = &places[i];
            break;
        }
    }
    if (!entry) return 0;
    cur = tableByKey(entry->tab_key);
    if (!cur) return 0;
    if (entry->depth == 0) {
        parent = cur->parent;
        if (!readable(parent)) return 0;
        total = rowTotal(parent);
        if (total < 0) return -1;
        for (raw = 0; raw < (unsigned int)total; ++raw) {
            if (parent->rows[raw].child != cur) continue;
            id = pageId(parent);
            if (!id) return -1;
            *row = rowId(id, raw);
            return 1;
        }
        return 0;
    }
    for (step = 0; step + 1u < entry->depth; ++step) {
        found = findRowByKey(cur, entry->keys[step], &raw);
        if (found <= 0) return found;
        cur = cur->rows[raw].child;
        if (!readable(cur)) return 0;
    }
    found = findRowByKey(cur, entry->keys[entry->depth - 1u], &raw);
    if (found <= 0) return found;
    id = pageId(cur);
    if (!id) return -1;
    *row = rowId(id, raw);
    return 1;
}

int FM_StockMenu_rowCount(FM_StockMenuPage page, unsigned int *count)
{
    const struct FM_StockMenuXp4Table *table = pageTable(page);
    int total;
    if (!count) return -1;
    if (!table) return 0;
    total = rowTotal(table);
    if (total < 0) return -1;
    *count = (unsigned int)total;
    return 1;
}

int FM_StockMenu_row(FM_StockMenuPage page, unsigned int index,
                     struct FM_StockMenuItem *item)
{
    return fillRow(page, index, item);
}

int FM_StockMenu_find(FM_StockMenuRow row, struct FM_StockMenuItem *item)
{
    FM_StockMenuPage page;
    unsigned int index;
    if (!item) return -1;
    if (!resolveRow(row, &page, &index)) return 0;
    return fillRow(page, index, item);
}

int FM_StockMenu_rowPage(FM_StockMenuRow row, FM_StockMenuPage *page, unsigned int *index)
{
    if (!page || !index) return -1;
    return resolveRow(row, page, index);
}

int FM_StockMenu_parent(FM_StockMenuPage page, FM_StockMenuPage *parent, unsigned int *index)
{
    const struct FM_StockMenuXp4Table *table = pageTable(page), *up;
    int total;
    unsigned int raw;
    FM_StockMenuPage id;
    if (!parent || !index) return -1;
    if (!table || !readable(table->parent)) return 0;
    up = table->parent;
    total = rowTotal(up);
    if (total < 0) return -1;
    for (raw = 0; raw < (unsigned int)total; ++raw) {
        if (up->rows[raw].child != table) continue;
        id = pageId(up);
        if (!id) return -1;
        *parent = id;
        *index = raw;
        return 1;
    }
    return 0;
}

int FM_StockMenu_rowByKey(FM_StockMenuPage page, unsigned int key, FM_StockMenuRow *row)
{
    const struct FM_StockMenuXp4Table *table = pageTable(page);
    unsigned int raw;
    int found;
    if (!row) return -1;
    if (!table) return 0;
    found = findRowByKey(table, key, &raw);
    if (found <= 0) return found;
    *row = rowId(page, raw);
    return 1;
}

int FM_StockMenu_pageSetting(FM_StockMenuPage page, FM_StockSetting *setting)
{
    const struct FM_StockMenuXp4Table *table = pageTable(page);
    if (!setting) return -1;
    if (!table || !table->property) return 0;
    *setting = (FM_StockSetting)table->property;
    return 1;
}

int FM_StockMenu_rowChoice(FM_StockMenuRow row, unsigned int *key)
{
    (void)row;
    return key ? 0 : -1;
}

int FM_StockMenu_rowValue(FM_StockMenuRow row, FM_StockResource *text, FM_StockResource *artwork)
{
    (void)row;
    return text && artwork ? 0 : -1;
}

int FM_StockMenu_rowHelp(FM_StockMenuRow row, FM_StockResource *text)
{
    FM_StockMenuPage page;
    unsigned int index;
    const struct FM_StockMenuXp4Table *table;
    int total;
    FM_StockResource help;
    if (!text) return -1;
    if (!resolveRow(row, &page, &index)) return 0;
    table = pageTable(page);
    total = rowTotal(table);
    if (total < 0) return -1;
    if (index >= (unsigned int)total) return 0;
    help = resourceWord(table, index, HELP_WORD);
    if (!help) return 0;
    *text = help;
    return 1;
}

unsigned int FM_StockMenu_qCount(void) { return 0; }

int FM_StockMenu_qSetting(unsigned int slot, FM_StockSetting *setting)
{
    (void)slot;
    return setting ? 0 : -1;
}

int FM_StockMenu_qKey(unsigned int slot, unsigned int *key)
{
    (void)slot;
    return key ? 0 : -1;
}

int FM_StockMenu_qVisitChoices(unsigned int slot, FM_StockMenuQVisitor visit, void *context)
{
    (void)slot;
    (void)context;
    return visit ? 0 : -1;
}

int FM_StockMenu_qChoiceCount(unsigned int slot, unsigned int *count)
{
    (void)slot;
    return count ? 0 : -1;
}

int FM_StockMenu_qChoiceKey(unsigned int slot, unsigned int index, unsigned int *key)
{
    (void)slot;
    (void)index;
    return key ? 0 : -1;
}

int FM_StockMenu_qChoiceAllowed(unsigned int slot, unsigned int key, unsigned int *allowed)
{
    (void)slot;
    (void)key;
    return allowed ? 0 : -1;
}

int FM_StockMenu_qTileRecord(unsigned int slot, unsigned int word, FM_StockResource *resource)
{
    (void)slot;
    (void)word;
    return resource ? 0 : -1;
}

int FM_StockMenu_qRecord(FM_StockSetting setting, unsigned int key, unsigned int word,
                         FM_StockResource *resource)
{
    (void)setting;
    (void)key;
    (void)word;
    return resource ? 0 : -1;
}

unsigned int FM_StockMenu_fnCount(void) { return 0; }

int FM_StockMenu_fnSetting(unsigned int button, FM_StockSetting *setting)
{
    (void)button;
    return setting ? 0 : -1;
}
