/* The X-Processor 4 stock menu provider (X-T3 5.11, X-T4 2.12): stock's menu tables
 * as a menu tree, read in place and never written. What differs between the bodies is
 * data: the target's facts (table kinds, property numbers) and bodies/<firmware>.json
 * (anchors, sections, lists stock runs), which generate.py writes into
 * fm_stock_menu_facts.h.
 *
 * Stock lists the menu as tables (struct menu_table, lib/menu/xpp-layout).
 * A table's rows are {key, child} pairs ending at the row-end key, with one
 * 0x30-byte resource record per row. A row's child is another table or
 * nothing. A child table is a page when it is a tab of a tab table, or when
 * it holds settings as lib/focal/xpp-menu-model reads them: a table of a
 * page kind (the X-T3's 4 and 6, the X-T4's 7 and 3) with a row that opens a
 * table of its own, or a table whose rows open such a page. A live picker's
 * table never is one: the X-T4's WHITE BALANCE rows open each mode's shift.
 * Nor is a list only stock's menu can run (FM_STOCK_MENU_STOCK_LISTS and
 * _ROW_CHOICE_LISTS): its row is a value without an action, which a front end
 * hands to stock's menu. Any other child table holds a value's options. Every
 * page names the table that lists it as its parent, as every page reachable
 * from the two tab tables of the 5.11 image does. The root lists the tabs of
 * both tab tables, the REC one's first; the tab tables themselves are not
 * nodes. The row state stock's menu draws from is menucom_request(table
 * property, row key): 2 dims a row, 3 leaves it out (lib/focal/xpp-menu-model
 * reads the same answers). The same call answers for lib/menu/xpp's rows
 * (keys from XPP_MENU_ENTRY_ITEM): the engine's hook dims an item that is not visible, a
 * heading or a catalog without values, and takes a rule's gray answer
 * (XPP_MENU_ROW_RULE), as in stock's menu.
 *
 * A row of lib/menu/xpp's is a value when its child
 * table's property belongs to one of the engine's entries (xpp_menu_property.h:
 * the declaration lists and chooses its values), a command when it is an action row, a page when
 * its child is one of the engine's pages, else a heading or an info row that shows what it says.
 *
 * The engine's own pages (xpp_menu_property.h: a mod's page under a stock tab or under another
 * page, and the page of a row that shows its value) are pages here like any other, but never
 * stock's: they are not in stock's table array, so each takes a number of its own just below the
 * root's (ENGINE_FIRST + its index), and a row of one reads its caption in word 2. Stock's menu
 * cannot reach a row of one (FM_StockMenu_xp4Route refuses it): a front end draws these rows.
 *
 * The shared anchors the body maps (fm_stock_menu_facts.h) replace the ids
 * of the pages and value rows they name.
 *
 * In an image with lib/my-menu (its named settings documents), the root lists
 * the interface's MY MENU page where stock lists its MY MENU tab, as the
 * X-T20's provider does; stock's MY MENU page keeps its anchor's id and its
 * rows here, read through this provider. */
#include "fm_menu_body.h"
#include "fm_stock_menu.h"
#include "fm_stock_menu_xp4.h"
#include "fm_mod_menu.h"
#include "fm_stock_menu_facts.h"
#include "fm_menu_events.h"
#include "fm_menu_revision.h"
#include "xpp_menu_lists.h"
#include "xpp_menu_row_key.h"
#include <stdint.h>
#include <string.h>
#ifdef FM_SETTINGS_NAMED_DOCUMENTS
#include "fm_menu_declarations.h"
#endif

/* Stock calls (target symbols). */
extern struct menu_table *menu_table_by_key(unsigned int key);
extern unsigned int setp_effective_get(unsigned int property);
/* lib/menu/xpp (xpp_menu_property.h): the values of the entry that owns a property, and the
 * engine's built pages. */
extern unsigned int xpp_menu_property_values(unsigned int property) __attribute__((weak));
extern int xpp_menu_property_allowed(unsigned int property, unsigned int index) __attribute__((weak));
extern const struct menu_table *xpp_menu_property_page(unsigned int property) __attribute__((weak));
extern const struct menu_table *xpp_menu_property_shared_page(unsigned int property) __attribute__((weak));
extern unsigned int xpp_menu_property_caption(unsigned int property) __attribute__((weak));
extern int xpp_menu_property_page_index(const struct menu_table *table) __attribute__((weak));
extern const struct menu_table *xpp_menu_property_page_at(unsigned int index) __attribute__((weak));
extern int xpp_menu_property_heading(unsigned int key) __attribute__((weak));
extern int xpp_menu_property_activates(unsigned int key) __attribute__((weak));
extern int xpp_menu_row_is_action(unsigned int key) __attribute__((weak));
extern const char *xpp_menu_row_identity(unsigned int key) __attribute__((weak));
extern int xpp_menu_pages_refresh(void) __attribute__((weak));
struct xpp_menu_item;
extern const struct xpp_menu_item *xpp_menu_item_of_row_key(unsigned int key) __attribute__((weak));
/* lib/menu-tree/xpp: the declared node the record of an engine row stands for. */
extern FM_MenuId FM_Projection_rowNode(const struct xpp_menu_item *item) __attribute__((weak));
extern int FM_Projection_rowOwn(const struct xpp_menu_item *item) __attribute__((weak));

/* A table named by its 32-bit address, and the table stock's table array
 * holds at an id. A host check names its own tables. */
#ifndef FM_STOCK_MENU_TABLE_AT
#define FM_STOCK_MENU_TABLE_AT(address) ((const struct menu_table *)(uintptr_t)(address))
#endif
#ifndef FM_STOCK_MENU_TABLE_OF_ID
#define FM_STOCK_MENU_TABLE_OF_ID(id) \
    FM_STOCK_MENU_TABLE_AT(((const volatile unsigned int *)FM_STOCK_MENU_TABLE_ARRAY)[id])
#endif
/* The UI mode byte (the ui_mode fact). */
#ifndef FM_STOCK_MENU_MODE
#define FM_STOCK_MENU_MODE() (*(const volatile unsigned char *)FM_STOCK_MENU_MODE_ADDRESS)
#endif

enum {
    ROW_DISABLED = 2,       /* menucom_request: the row is drawn dimmed */
    ROW_HIDDEN = 3,         /* menucom_request: the row is left out */
    PAGE_KIND = FOCAL_XP4_MENU_PAGE_KIND,   /* table kinds that open a page of settings */
    PAGE_KIND_ALT = FOCAL_XP4_MENU_PAGE_KIND_ALT,
    LIVE_PICKER_KIND = FOCAL_XP4_MENU_LIVE_PICKER_KIND, /* pickers that apply the focused option */
    TITLE_WORD = 0,         /* a tab's title, in each row's resource record */
    CAPTION_WORD = 1,       /* a row's caption, in a tab's records */
    GROUP_CAPTION_WORD = 2, /* where a page below a tab keeps it: SCREEN SET-UP's records are
                             * {0x5d9, 0, caption}, as lib/focal/xpp-menu-model reads them */
    ENGINE_CAPTION_WORD = 2, /* an engine page's rows: word 1 copies a stock record's caption */
    MOD_ROW_KEY = XPP_MENU_ENTRY_ITEM, /* lib/menu/xpp's rows take keys from here */
    MAX_ROWS = 1024,        /* the longest 5.11 list (table 446) has 1000 rows */
    NEST_LIMIT = 8,         /* tables a page's settings are looked for through */
    PAGE_PICKER_PROPERTY = FOCAL_XP4_PROPERTY_ISO_AUTO, /* values that each lead to a page, a picker */
    VALUE_WORD = 2,         /* an option's caption, in its table's records */
};
/* Resource words from here on are stock icon ids (GVFF artwork), not text. */
#define STOCK_ICON_ID 0xff000000u

/* Page numbers are FM_ID_STOCK_MENU_FIRST plus a table id; the root takes the last number, and the
 * engine's pages the XPP_MENU_PAGES_MAX numbers below the one before it (page p: ENGINE_FIRST + p).
 * A stock table id is below ID_LIMIT: the 5.11 image's highest is FM_STOCK_MENU_TABLE_ID_MAX. */
#ifndef XPP_MENU_PAGES_MAX
#error "XPP_MENU_PAGES_MAX comes from the target header (lib/menu/xpp pages)"
#endif
#define ENGINE_FIRST (FM_ID_STOCK_MENU_LAST - 1 - XPP_MENU_PAGES_MAX)
#define ID_LIMIT (ENGINE_FIRST - FM_ID_STOCK_MENU_FIRST)
#define ROOT_ID FM_Id_make(FM_ID_STOCK_MENU_LAST, 0)
_Static_assert(FM_STOCK_MENU_TABLE_ID_MAX < ID_LIMIT, "a stock table id reaches the engine pages' numbers");

static const unsigned int tab_keys[FM_STOCK_MENU_TAB_COUNT] = FM_STOCK_MENU_TAB_KEYS;

/* Stock's record mode, which the STILL/MOVIE lever sets. */
extern volatile unsigned char input_record_mode;

/* The body's lists of option tables by property, each ended by 0 (generate.py LISTS). */
static const unsigned short display_properties[] = FM_STOCK_MENU_DISPLAY_PROPERTIES;
static const unsigned short quick_slot_properties[] = FM_STOCK_MENU_QUICK_SLOT_PROPERTIES;
static const unsigned short stock_lists[] = FM_STOCK_MENU_STOCK_LISTS;
static const unsigned short row_choice_lists[] = FM_STOCK_MENU_ROW_CHOICE_LISTS;
static const unsigned short back_restores[] = FM_STOCK_MENU_BACK_RESTORES;
static const struct {
    unsigned short picker, steps[2];
} shift_grids[] = FM_STOCK_MENU_SHIFT_GRIDS;
static const unsigned short tone_editors[] = FM_STOCK_MENU_TONE_EDITORS;

static const unsigned short grouped_lists[] = FM_STOCK_MENU_GROUPED_LISTS;
static const unsigned short check_boxes[] = FM_STOCK_MENU_CHECK_BOXES;
static const unsigned short opening_lists[] = FM_STOCK_MENU_OPENING_LISTS;
static const unsigned short unchecked_lists[] = FM_STOCK_MENU_UNCHECKED_LISTS;
static const struct {
    unsigned short property, key;
} immediate_commands[] = FM_STOCK_MENU_IMMEDIATE_COMMANDS, hidden_rows[] = FM_STOCK_MENU_HIDDEN_ROWS;
static const unsigned short command_pages[] = FM_STOCK_MENU_COMMAND_PAGES;
static const unsigned short movie_lists[] = FM_STOCK_MENU_MOVIE_LISTS;
static const struct {
    unsigned short property;
    const char *text;
} captions[] = FM_STOCK_MENU_CAPTIONS;
static const struct {
    unsigned short property, key;
    const char *text;
} option_names[] = FM_STOCK_MENU_OPTION_NAMES;
static const struct {
    unsigned short property, key, page;
} paged_lists[] = FM_STOCK_MENU_PAGED_LISTS;

static int listed_in(const unsigned short *list, unsigned int property)
{
    for (; *list; ++list)
        if (*list == property) return 1;
    return 0;
}

int FM_StockMenu_xp4StockRuns(const struct menu_table *setting)
{
    return listed_in(stock_lists, setting->property) || listed_in(row_choice_lists, setting->property) ||
        listed_in(quick_slot_properties, setting->property);
}

int FM_StockMenu_xp4GroupedList(unsigned int property) { return listed_in(grouped_lists, property); }
static int command_page(const struct menu_table *table) { return listed_in(command_pages, table->property); }
int FM_StockMenu_xp4Unchecked(unsigned int property) { return listed_in(unchecked_lists, property); }
int FM_StockMenu_xp4CheckBox(unsigned int property) { return listed_in(check_boxes, property); }

const char *FM_StockMenu_xp4OptionName(unsigned int property, unsigned int key)
{
    unsigned int at;
    for (at = 0; option_names[at].property; ++at)
        if (option_names[at].property == property && option_names[at].key == key) return option_names[at].text;
    return 0;
}

/* A list each of whose options opens a page (MOUNT ADAPTOR SETTING's lenses): no option has this key. */
enum { EVERY_KEY = 0xffff };

int FM_StockMenu_xp4PagedKey(unsigned int property)
{
    unsigned int at;
    for (at = 0; paged_lists[at].property; ++at)
        if (paged_lists[at].property == property) return paged_lists[at].key;
    return -1;
}

/* A page one option of a list opens (AF-C CUSTOM SETTINGS' SET 6) holds that option's settings: stock shows
 * it only while the option is held, and an apply writes the settings of whichever option is. */
static int page_off(const struct menu_table *table)
{
    unsigned int at;
    for (at = 0; paged_lists[at].property; ++at)
        if (paged_lists[at].page == table->property)
            return setp_effective_get(paged_lists[at].property) != paged_lists[at].key;
    return 0;
}

static int movie_position(void);

/* Row `raw` of `table` leads to a setting (or is one of a page) that stock's applier leaves the still modes
 * for: at the STILL position, which only MY MENU's rows reach it from, it is dimmed. */
static int movie_off(const struct menu_table *table, unsigned int raw)
{
    const struct menu_table *child;
    if (!movie_lists[0] || movie_position()) return 0;
    child = FM_StockMenu_xp4Table(table->rows[raw].child);
    return listed_in(movie_lists, table->property) || (child && listed_in(movie_lists, child->property));
}

/* The body's caption for a row that opens `child`, over stock's own words, or null. */
static const char *caption_of(const struct menu_table *child)
{
    unsigned int at;
    if (!child || !child->property) return 0;
    for (at = 0; captions[at].property; ++at)
        if (captions[at].property == child->property) return captions[at].text;
    return 0;
}

/* What each mapped anchor names: a tab key and the row keys below it. */
static const struct {
    unsigned char row;      /* a row anchor; else a page anchor */
    unsigned int tab, keys[2];
} anchors[FM_STOCK_MENU_PLACE_COUNT] = {
#define PAGE(place, tab, first, second) [place] = {0, tab, {first, second}},
    FM_STOCK_MENU_PAGE_ANCHORS(PAGE)
#undef PAGE
#define ROW(place, tab, first, second) [place] = {1, tab, {first, second}},
    FM_STOCK_MENU_ROW_ANCHORS(ROW)
#undef ROW
};

/* The table with id `id`, or null when no table answers to it. */
static const struct menu_table *table_of(unsigned int id)
{
    const struct menu_table *table;
    if (id >= ID_LIMIT) return 0;
    table = FM_STOCK_MENU_TABLE_OF_ID(id);
    return table && table->id == id && table->rows ? table : 0;
}

/* The index of an engine page among the built pages, or -1 for any other table. */
static int engine_index(const struct menu_table *table)
{
    return table && xpp_menu_property_page_index ? xpp_menu_property_page_index(table) : -1;
}

/* A stock table, or one of the engine's pages. */
static const struct menu_table *table_at(unsigned int address)
{
    const struct menu_table *table = address ? FM_STOCK_MENU_TABLE_AT(address) : 0;
    return table && (table_of(table->id) == table || engine_index(table) >= 0) ? table : 0;
}

/* The page row `raw` of `table` shares with other rows (lib/menu/xpp .open_page), or null for any
 * other row. */
static const struct menu_table *shared_page(const struct menu_table *table, unsigned int raw)
{
    const unsigned int address = table->rows[raw].child;
    const struct menu_table *child = address ? FM_STOCK_MENU_TABLE_AT(address) : 0;
    return child && xpp_menu_property_shared_page ? xpp_menu_property_shared_page(child->property) : 0;
}

/* The table row `raw` of `table` opens: its child, or, for a row that shows its page's value (a
 * caption copy of the page in the engine's list, whose property names the page), the page. Reading
 * a shared page this way gives it no row's context: FM_MenuBody_enter does. */
static const struct menu_table *row_child(const struct menu_table *table, unsigned int raw)
{
    const unsigned int address = table->rows[raw].child;
    const struct menu_table *child = address ? FM_STOCK_MENU_TABLE_AT(address) : 0;
    const struct menu_table *page = shared_page(table, raw);
    if (!page && child && xpp_menu_property_page) page = xpp_menu_property_page(child->property);
    return page && engine_index(page) >= 0 ? page : table_at(address);
}

/* The REC tab table (the parent of the first tab), the PLAY one (PLAYBACK's), and the movie position's
 * where the body has one (FM_STOCK_MENU_MOVIE_TAB). Cached once resolved: stock's tab tables sit at
 * fixed addresses. */
enum { TABS_REC, TABS_PLAY, TABS_MOVIE, TAB_TABLES };
static const struct menu_table *cached_tab_tables[TAB_TABLES];

static const struct menu_table *tab_table(unsigned int slot)
{
    if (slot == TABS_MOVIE && !FM_STOCK_MENU_MOVIE_TAB) return 0;
    if (!cached_tab_tables[slot]) {
        const struct menu_table *tab = menu_table_by_key(slot == TABS_PLAY ? FM_STOCK_MENU_PLAYBACK_ROOT :
                                                         slot == TABS_MOVIE ? FM_STOCK_MENU_MOVIE_TAB : tab_keys[0]);
        cached_tab_tables[slot] = tab ? table_at(tab->parent) : 0;
    }
    return cached_tab_tables[slot];
}

static int playing(void)
{
    unsigned int mode = FM_STOCK_MENU_MODE();
    return mode == FM_STOCK_MENU_MODE_PLAY || mode == FM_STOCK_MENU_MODE_SETUP_PLAY;
}

/* A table's rows, or 0 when they do not end within MAX_ROWS. */
static unsigned int row_count(const struct menu_table *table)
{
    unsigned int count = 0;
    while (table->rows[count].key != (unsigned int)XPP_MENU_ROW_END)
        if (++count == MAX_ROWS) return 0;
    return count;
}

static int is_tab_table(const struct menu_table *table)
{
    return table && (table == tab_table(TABS_REC) || table == tab_table(TABS_PLAY) || table == tab_table(TABS_MOVIE));
}

/* The rows of tab table `slot`, or 0 when the camera has no such table. */
static unsigned int tab_rows(unsigned int slot)
{
    const struct menu_table *tabs = tab_table(slot);
    return tabs ? row_count(tabs) : 0;
}

/* Nonzero when `table` holds settings rather than a value's options: it is
 * of a page kind and a row opens a table of its own, or a row opens a table
 * that holds settings (EDIT/SAVE CUSTOM SETTING's slots) or one the body
 * captions (the two axes of a colour grid: EVF COLOR ADJUSTMENT). */
static int holds_settings(const struct menu_table *table, unsigned int depth)
{
    unsigned int raw, count;
    int page = table->kind == PAGE_KIND || table->kind == PAGE_KIND_ALT;
    if (command_page(table)) return 1;
    if (table->property == PAGE_PICKER_PROPERTY || table->kind == LIVE_PICKER_KIND ||
        FM_StockMenu_xp4PagedKey(table->property) >= 0 || FM_StockMenu_xp4GroupedList(table->property) ||
        listed_in(opening_lists, table->property) || FM_StockMenu_xp4StockRuns(table))
        return 0;
    count = row_count(table);
    for (raw = 0; raw < count; ++raw) {
        const struct menu_table *child = row_child(table, raw);
        if (child && (page || caption_of(child) || (depth < NEST_LIMIT && holds_settings(child, depth + 1))))
            return 1;
    }
    return 0;
}

/* A reading pass (FM_StockMenu_xp4ReadingPass) names the same nodes and asks for the same rows' pages many times, and
 * each answer looks through the tables below. They are kept for the pass, until the menu tree's revision advances:
 * the engine builds its pages again only with it. `reading` numbers those spans, 0 outside a pass. */
enum { NODES = 128 };
static struct {
    uint32_t reading;
    const struct menu_table *table, *page;
    unsigned int raw;
} pages_read[NODES];
static struct {
    uint32_t reading;
    FM_MenuId id;
    const struct menu_table *table;
    int raw;
} nodes_read[NODES];

static uint32_t reading(void)
{
    static uint32_t span, pass;
    static FM_MenuRevision revision;
    const uint32_t now = FM_StockMenu_xp4ReadingPass ? FM_StockMenu_xp4ReadingPass() : 0;
    if (!now) return 0;
    if (now != pass || revision != FM_Menu_revision()) {
        pass = now;
        revision = FM_Menu_revision();
        if (!++span) span = 1;
    }
    return span;
}

static const struct menu_table *read_row_page(const struct menu_table *table, unsigned int raw);

/* The page row `raw` of `table` opens, wherever that page belongs, or null
 * when the row opens none. */
static const struct menu_table *row_page(const struct menu_table *table, unsigned int raw)
{
    const uint32_t now = reading();
    const unsigned int at = (table->id * 13u + raw) % NODES;
    const struct menu_table *page;
    if (now && pages_read[at].reading == now && pages_read[at].table == table && pages_read[at].raw == raw)
        return pages_read[at].page;
    page = read_row_page(table, raw);
    if (now) {
        pages_read[at].reading = now;
        pages_read[at].table = table;
        pages_read[at].raw = raw;
        pages_read[at].page = page;
    }
    return page;
}

static const struct menu_table *read_row_page(const struct menu_table *table, unsigned int raw)
{
    const struct menu_table *child = row_child(table, raw);
    if (!child) return 0;
    return engine_index(child) >= 0 || is_tab_table(table_at(child->parent)) || holds_settings(child, 0) ?
        child : 0;
}

static int row_of_key(const struct menu_table *table, unsigned int key)
{
    unsigned int raw, count = row_count(table);
    for (raw = 0; raw < count; ++raw)
        if (table->rows[raw].key == key) return (int)raw;
    return -1;
}

/* The STILL/MOVIE lever is at MOVIE, on a body whose tabs change with it. */
static int movie_position(void)
{
    return FM_STOCK_MENU_MOVIE_TAB && !playing() && input_record_mode == FM_STOCK_MENU_MOVIE_MODE &&
        tab_table(TABS_MOVIE);
}

/* Nonzero when the tab row `raw` of tab table `table` is one of the tabs shown now. The movie position
 * shows its own table's tabs; the ones the REC table lists by the same key (SET UP, whose two tables
 * share an id and their rows, and MY MENU, the interface's own) are the REC table's in both. */
static int tab_applies(const struct menu_table *table, unsigned int raw)
{
    const unsigned int key = table->rows[raw].key;
    if (playing()) return table == tab_table(TABS_PLAY);
    if (!movie_position()) return table == tab_table(TABS_REC);
    return table == tab_table(TABS_MOVIE) ? row_of_key(tab_table(TABS_REC), key) < 0 :
        table == tab_table(TABS_REC) && row_of_key(tab_table(TABS_MOVIE), key) >= 0;
}

/* What `anchor` names: a page (raw = -1), or a row of the returned table.
 * Null when the anchor is not mapped, when its keys lead nowhere, or when
 * it names another sort of node than its own (a page anchor a row that
 * opens no page, a row anchor a row that opens one). Stock tables never
 * move, so resolved anchors are cached on first use. */
static struct {
    const struct menu_table *table;
    int raw;
} anchor_cache[FM_STOCK_MENU_PLACE_COUNT];
static unsigned char anchor_cache_ready;
/* One bit for each table id an anchor names: most tables have none, and need no look at the anchors. */
static uint32_t anchored[FM_STOCK_MENU_TABLE_ID_MAX / 32u + 1u];

static const struct menu_table *resolve_anchor_target(unsigned int anchor, int *raw)
{
    const struct menu_table *table;
    unsigned int at;
    int row = -1;
    if (anchor >= FM_STOCK_MENU_PLACE_COUNT || !anchors[anchor].tab) return 0;
    table = menu_table_by_key(anchors[anchor].tab);
    if (!table || table_of(table->id) != table) return 0;
    for (at = 0; at < 2 && anchors[anchor].keys[at] != FM_STOCK_MENU_NO_KEY; ++at) {
        if (row >= 0 && !(table = row_page(table, (unsigned int)row))) return 0;
        if ((row = row_of_key(table, anchors[anchor].keys[at])) < 0) return 0;
    }
    if (anchors[anchor].row) {
        if (row < 0 || row_page(table, (unsigned int)row)) return 0;
        *raw = row;
        return table;
    }
    if (row >= 0) table = row_page(table, (unsigned int)row);
    else if (!is_tab_table(table_at(table->parent))) table = 0;
    *raw = -1;
    return table;
}

static void ensure_anchor_cache(void)
{
    unsigned int anchor;
    if (anchor_cache_ready) return;
    if (!tab_table(TABS_REC)) return;
    for (anchor = 0; anchor < FM_STOCK_MENU_PLACE_COUNT; ++anchor) {
        int raw = -1;
        anchor_cache[anchor].table = resolve_anchor_target(anchor, &raw);
        anchor_cache[anchor].raw = raw;
        if (anchor_cache[anchor].table && anchor_cache[anchor].table->id <= FM_STOCK_MENU_TABLE_ID_MAX)
            anchored[anchor_cache[anchor].table->id / 32u] |= 1u << anchor_cache[anchor].table->id % 32u;
    }
    anchor_cache_ready = 1;
}

/* Nonzero when an anchor may name `table` or a row of it. */
static int may_be_anchored(const struct menu_table *table)
{
    ensure_anchor_cache();
    return !anchor_cache_ready || table->id > FM_STOCK_MENU_TABLE_ID_MAX ||
        (anchored[table->id / 32u] >> table->id % 32u & 1u);
}

static const struct menu_table *anchor_target(unsigned int anchor, int *raw)
{
    if (anchor >= FM_STOCK_MENU_PLACE_COUNT || !anchors[anchor].tab) return 0;
    ensure_anchor_cache();
    if (!anchor_cache_ready) return resolve_anchor_target(anchor, raw);
    *raw = anchor_cache[anchor].raw;
    return anchor_cache[anchor].table;
}

/* The number of a table's page and rows: an engine page's is ENGINE_FIRST + its index, a stock
 * table's FM_ID_STOCK_MENU_FIRST + its id. */
static unsigned int table_number(const struct menu_table *table)
{
    const int engine = engine_index(table);
    return engine >= 0 ? ENGINE_FIRST + (unsigned int)engine : FM_ID_STOCK_MENU_FIRST + table->id;
}

/* A page's id: its anchor's, else its table's number. No anchor names an engine page. */
static FM_MenuId page_id(const struct menu_table *table)
{
    unsigned int anchor;
    int raw;
    if (may_be_anchored(table) && engine_index(table) < 0)
        for (anchor = 0; anchor < FM_STOCK_MENU_PLACE_COUNT; ++anchor)
            if (!anchors[anchor].row && anchor_target(anchor, &raw) == table)
                return FM_Menu_placeId(anchor);
    return FM_Id_make((uint16_t)table_number(table), 0);
}

/* A row's id: its anchor's, else its table's number and its place. */
static FM_MenuId row_id(const struct menu_table *table, unsigned int raw)
{
    unsigned int anchor;
    int at;
    if (may_be_anchored(table) && engine_index(table) < 0)
        for (anchor = 0; anchor < FM_STOCK_MENU_PLACE_COUNT; ++anchor)
            if (anchors[anchor].row && anchor_target(anchor, &at) == table && at == (int)raw)
                return FM_Menu_placeId(anchor);
    return FM_Id_make((uint16_t)table_number(table), (uint16_t)(raw + 1));
}

/* Nonzero when row `raw` is where `page` sits: `page` names `table` as its
 * parent and no earlier row of `table` opens it. */
static int owns_page(const struct menu_table *table, unsigned int raw, const struct menu_table *page)
{
    unsigned int earlier;
    if (table_at(page->parent) != table) return 0;
    for (earlier = 0; earlier < raw; ++earlier)
        if (table->rows[earlier].child == table->rows[raw].child) return 0;
    return 1;
}

/* Nonzero when `table` is a page: a tab table, a tab, one of the engine's pages, or a table of
 * settings. */
static int is_page(const struct menu_table *table)
{
    return engine_index(table) >= 0 || is_tab_table(table) || is_tab_table(table_at(table->parent)) ||
        holds_settings(table, 0);
}

static FM_MenuId child_id(const struct menu_table *table, unsigned int raw)
{
    const struct menu_table *page = row_page(table, raw);
    /* A row that shares its page is a link with its own id: following it says which row opened the
     * page, and BACK and MY MENU name it rather than its siblings. */
    return page && !shared_page(table, raw) && owns_page(table, raw, page) ? page_id(page) : row_id(table, raw);
}

static const struct menu_table *read_named(FM_MenuId id, int *raw);

/* Which table and row an id names. A page id gives raw = -1. */
static const struct menu_table *named(FM_MenuId id, int *raw)
{
    const uint32_t now = reading();
    const unsigned int at = (FM_Id_number(id) * 13u + FM_Id_item(id)) % NODES;
    const struct menu_table *table;
    int found = -1;
    if (now && nodes_read[at].reading == now && nodes_read[at].id == id) {
        *raw = nodes_read[at].raw;
        return nodes_read[at].table;
    }
    table = read_named(id, &found);
    if (table) *raw = found;
    if (now && table) {
        nodes_read[at].reading = now;
        nodes_read[at].id = id;
        nodes_read[at].table = table;
        nodes_read[at].raw = found;
    }
    return table;
}

static const struct menu_table *read_named(FM_MenuId id, int *raw)
{
    const struct menu_table *table;
    unsigned int number = FM_Id_number(id), item = FM_Id_item(id);
    if (number >= FM_ID_ANCHOR_FIRST && number < FM_ID_ANCHOR_FIRST + FM_STOCK_MENU_PLACE_COUNT - 1u)
        return item ? 0 : anchor_target(number - FM_ID_ANCHOR_FIRST + 1u, raw);
    if (id == ROOT_ID || number < FM_ID_STOCK_MENU_FIRST || number >= FM_ID_STOCK_MENU_LAST) return 0;
    if (number >= ENGINE_FIRST && number < ENGINE_FIRST + XPP_MENU_PAGES_MAX)
        table = xpp_menu_property_page_at ? xpp_menu_property_page_at(number - ENGINE_FIRST) : 0;
    else table = table_of(number - FM_ID_STOCK_MENU_FIRST);
    if (!table || (item && item > row_count(table))) return 0;
    *raw = (int)item - 1;
    if (*raw < 0 ? page_id(table) != id || is_tab_table(table) : child_id(table, (unsigned int)*raw) != id)
        return 0;
    return table;
}

int FM_StockMenu_xp4TabInUse(FM_MenuId page)
{
    int raw;
    const struct menu_table *table;
    if (!FM_STOCK_MENU_MOVIE_TAB || playing()) return 1;
    table = named(page, &raw);
    return table && table_at(table->parent) == tab_table(movie_position() ? TABS_MOVIE : TABS_REC);
}

void FM_StockMenu_xp4ReadOwn(const struct menu_table *table, unsigned int raw, struct FM_StockMenuXp4OwnRow *out)
{
    memset(out, 0, sizeof *out);
    if (FM_StockMenu_xp4OwnRow && table->rows[raw].key < MOD_ROW_KEY) FM_StockMenu_xp4OwnRow(table, raw, out);
}

/* A mod's row whose feature is off for now offers its values and allows none of them. The engine answers
 * stock's check for the row itself with "enabled" all the same. */
static int mod_row_off(const struct menu_table *table, unsigned int raw)
{
    const unsigned int property = FM_StockMenu_xp4ModValue(table, raw);
    unsigned int index, values;
    if (!property || !xpp_menu_property_allowed) return 0;
    values = xpp_menu_property_values(property);
    for (index = 0; index < values; ++index)
        if (xpp_menu_property_allowed(property, index)) return 0;
    return 1;
}

static enum FM_MenuStatus row_status(const struct menu_table *table, unsigned int raw)
{
    int state = FM_StockMenu_xp4RowAnswer(table->property, table->rows[raw].key);
    unsigned int at;
    struct FM_StockMenuXp4OwnRow own;
    FM_StockMenu_xp4ReadOwn(table, raw, &own);
    if (own.own)
        return own.hidden ? FM_MenuStatus_HIDDEN : own.disabled ? FM_MenuStatus_DISABLED : FM_MenuStatus_ENABLED;
    for (at = 0; hidden_rows[at].property; ++at)
        if (hidden_rows[at].property == table->property && hidden_rows[at].key == table->rows[raw].key)
            return FM_MenuStatus_HIDDEN;
    /* A tab is hidden on 2 (SET UP answers 3 and is shown), and in the UI
     * mode its tab table does not apply. */
    if (is_tab_table(table))
        return state == ROW_DISABLED || !tab_applies(table, raw) ? FM_MenuStatus_HIDDEN :
            FM_MenuStatus_ENABLED;
    return state == ROW_HIDDEN ? FM_MenuStatus_HIDDEN :
        state == ROW_DISABLED || page_off(table) || movie_off(table, raw) || mod_row_off(table, raw) ? FM_MenuStatus_DISABLED :
        FM_MenuStatus_ENABLED;
}

static uint32_t row_word(const struct menu_table *table, unsigned int raw, unsigned int word)
{
    return table->resources ? table->resources[raw].words[word] : 0;
}

/* The row of its parent that opens `page`. */
static int opening_row(const struct menu_table *parent, const struct menu_table *page)
{
    unsigned int raw, count = row_count(parent);
    for (raw = 0; raw < count; ++raw)
        if (row_child(parent, raw) == page) return (int)raw;
    return -1;
}

int FM_StockMenu_xp4Uncaptioned(FM_MenuId id)
{
    int raw;
    const struct menu_table *table = named(id, &raw);
    unsigned int at, count;
    if (!table || raw >= 0 || is_tab_table(table) || engine_index(table) >= 0 || command_page(table) ||
        !(count = row_count(table)))
        return 0;
    for (at = 0; at < count; ++at) {
        const uint32_t caption = FM_StockMenu_xp4RowCaption(table, at);
        struct FM_StockMenuXp4OwnRow own;
        FM_StockMenu_xp4ReadOwn(table, at, &own);
        if (own.label[0] || (caption && caption < STOCK_ICON_ID) || caption_of(row_child(table, at))) return 0;
    }
    return 1;
}

uint32_t FM_StockMenu_xp4RowCaption(const struct menu_table *table, unsigned int raw)
{
    const uint32_t caption = row_word(table, raw, CAPTION_WORD);
    if (engine_index(table) >= 0) return row_word(table, raw, ENGINE_CAPTION_WORD);
    return caption ? caption : row_word(table, raw, GROUP_CAPTION_WORD);
}

/* The label of the row that opens `child`: the body's caption, else stock's words. */
static void row_label(const struct menu_table *table, unsigned int raw, const struct menu_table *child,
                      struct FM_Text *out)
{
    const char *text = caption_of(child);
    struct FM_StockMenuXp4OwnRow own;
    FM_StockMenu_xp4ReadOwn(table, raw, &own);
    if (own.label[0]) {
        out->resource = 0;
        memcpy(out->utf8, own.label, sizeof out->utf8);
        return;
    }
    if (!child && command_page(table) && FM_StockMenu_xp4CommandText &&
        FM_StockMenu_xp4CommandText(table->property, table->rows[raw].key, out->utf8, sizeof out->utf8)) {
        out->resource = 0;
        return;
    }
    if (!text) {
        FM_StockMenu_xp4Text(out, FM_StockMenu_xp4RowCaption(table, raw));
        return;
    }
    out->resource = 0;
    strcpy(out->utf8, text); /* generate.py bounds a caption */
}

void FM_StockMenu_xp4RowLabel(const struct menu_table *table, unsigned int raw, struct FM_Text *out)
{
    row_label(table, raw, row_child(table, raw), out);
}

static void text_as(struct FM_Text *out, uint32_t resource, enum FM_StockMenuXp4TextRole role)
{
    out->resource = resource;
    out->utf8[0] = 0;
    if (resource && FM_StockMenu_xp4ResourceText)
        (void)FM_StockMenu_xp4ResourceText(resource, role, out->utf8, sizeof out->utf8);
}

void FM_StockMenu_xp4Text(struct FM_Text *out, uint32_t resource)
{
    text_as(out, resource, FM_STOCK_MENU_TEXT_CAPTION);
}

void FM_StockMenu_xp4Title(struct FM_Text *out, uint32_t resource)
{
    text_as(out, resource, FM_STOCK_MENU_TEXT_TITLE);
}

/* What a row of the engine's shows as its value instead of the option's caption: the caption of the
 * item (a recipe's name, a mode), for a row that opens a page through a caption copy and for a value
 * item that names what it holds. */
static void page_value(const struct menu_table *table, unsigned int raw, struct FM_MenuNode *out)
{
    const struct menu_table *child = table->rows[raw].child ? FM_STOCK_MENU_TABLE_AT(table->rows[raw].child) : 0;
    const unsigned int resource = child && xpp_menu_property_caption ? xpp_menu_property_caption(child->property) : 0;
    if (resource) FM_StockMenu_xp4Text(&out->value, resource);
}

static void describe_page(const struct menu_table *page, struct FM_MenuNode *out)
{
    const struct menu_table *parent = table_at(page->parent);
    int raw = parent ? opening_row(parent, page) : -1;
    out->kind = FM_MenuKind_PAGE;
    out->child_count = (int)row_count(page);
    if (parent && is_tab_table(parent)) FM_StockMenu_xp4Title(&out->label, row_word(page, 0, TITLE_WORD));
    else if (raw >= 0) row_label(parent, (unsigned int)raw, page, &out->label);
    /* The page of an option (TIME DIFFERENCE's LOCAL): the option's words. */
    if (raw >= 0 && !out->label.utf8[0]) FM_StockMenu_xp4Title(&out->label, row_word(parent, (unsigned int)raw, VALUE_WORD));
    if (raw >= 0) {
        out->status = row_status(parent, (unsigned int)raw);
        page_value(parent, (unsigned int)raw, out);
    }
}

/* A list whose cursor row is the setting (FACE DETECTION's ON and OFF) has no action to read its value
 * from: its row shows the caption of the row held, as stock's row does. */
static void held_row_value(const struct menu_table *setting, struct FM_MenuNode *out)
{
    int raw;
    if (!setting || !listed_in(row_choice_lists, setting->property)) return;
    raw = row_of_key(setting, setp_effective_get(setting->property));
    if (raw >= 0) FM_StockMenu_xp4Text(&out->value, row_word(setting, (unsigned int)raw, VALUE_WORD));
}

unsigned int FM_StockMenu_xp4ModValue(const struct menu_table *table, unsigned int raw)
{
    const struct menu_table *child;
    if (table->rows[raw].key < MOD_ROW_KEY || !table->rows[raw].child || !xpp_menu_property_values) return 0;
    child = FM_STOCK_MENU_TABLE_AT(table->rows[raw].child);
    return child && child->property && xpp_menu_property_values(child->property) ? child->property : 0;
}

static void describe_row(const struct menu_table *table, unsigned int raw, struct FM_MenuNode *out)
{
    struct FM_StockMenuXp4OwnRow own;
    const struct menu_table *page = row_page(table, raw);
    out->status = row_status(table, raw);
    FM_StockMenu_xp4RowLabel(table, raw, &out->label);
    if (page) {
        out->kind = FM_MenuKind_LINK;
        out->target = page_id(page);
        if (shared_page(table, raw)) page_value(table, raw, out); /* the row's own, not the page's */
    } else if (table->rows[raw].key >= MOD_ROW_KEY && !table_at(table->rows[raw].child) &&
               !FM_StockMenu_xp4ModValue(table, raw) &&
               !(xpp_menu_row_is_action && xpp_menu_row_is_action(table->rows[raw].key)) &&
               !(xpp_menu_property_activates && xpp_menu_property_activates(table->rows[raw].key))) {
        /* A row of the engine's that holds no value and runs nothing: a heading (a caption over the
         * rows below) or a line that says something. Nothing to hand to stock's menu. A row that
         * activates a screen of its own is a command here: the body names the view that draws it. */
        out->kind = FM_MenuKind_INFO;
        out->heading = xpp_menu_property_heading && xpp_menu_property_heading(table->rows[raw].key);
    } else {
        out->kind = table_at(table->rows[raw].child) || FM_StockMenu_xp4ModValue(table, raw) ?
            FM_MenuKind_VALUE : FM_MenuKind_COMMAND;
        out->action = row_id(table, raw);
        FM_StockMenu_xp4ReadOwn(table, raw, &own);
        if (own.command) out->kind = FM_MenuKind_COMMAND;
        else if (own.options) out->kind = FM_MenuKind_VALUE;
        if (own.value[0]) memcpy(out->value.utf8, own.value, sizeof own.value);
        if (FM_StockMenu_xp4ModValue(table, raw)) {
            page_value(table, raw, out);
        } else if (out->kind == FM_MenuKind_VALUE) {
            /* The row draws the held option's badge where stock's row does (FM_StockMenu_xp4HeldBadgeRow). */
            const uint32_t badge = FM_StockMenu_xp4HeldBadgeRow(table, raw);
            if (badge) out->value_icon = (struct FM_Icon){FM_IconKind_ARTWORK, badge};
            else held_row_value(table_at(table->rows[raw].child), out);
        }
    }
}

enum FM_Result FM_MenuBody_getNode(FM_MenuId id, struct FM_MenuNode *out)
{
    const struct menu_table *table;
    int raw;
    *out = (struct FM_MenuNode){.id = id, .action = FM_ACTION_NONE, .target = FM_MENU_NONE};
    if (id == ROOT_ID) {
        out->kind = FM_MenuKind_PAGE;
        out->child_count = (int)(tab_rows(TABS_MOVIE) + tab_rows(TABS_REC) + tab_rows(TABS_PLAY));
        return FM_Result_DONE;
    }
    table = named(id, &raw);
    if (!table) return FM_Result_REJECTED;
    if (raw < 0) describe_page(table, out);
    else describe_row(table, (unsigned int)raw, out);
    if (FM_StockMenu_xp4Views) FM_StockMenu_xp4Views(id, out);
    return FM_Result_DONE;
}

/* Root child `index`: a tab, or the interface's MY MENU where stock lists its own. The movie position's
 * tabs come first: the REC table's it keeps, SET UP and MY MENU, follow them as in stock's menu. */
static FM_MenuId root_child(int index)
{
    static const unsigned char order[TAB_TABLES] = {TABS_MOVIE, TABS_REC, TABS_PLAY};
    unsigned int at, raw = (unsigned int)index;
    FM_MenuId id = FM_MENU_NONE;
    for (at = 0; at < TAB_TABLES && raw >= tab_rows(order[at]); ++at) raw -= tab_rows(order[at]);
    if (at < TAB_TABLES) id = child_id(tab_table(order[at]), raw);
#ifdef FM_MENU_my_menu
    if (id == FM_Menu_placeId(FM_STOCK_MENU_PLACE_MY_MENU)) id = FM_Id_make(FM_MENU_my_menu, 0);
#endif
    return id;
}

FM_MenuId FM_MenuBody_getChildId(FM_MenuId parent, int index)
{
    const struct menu_table *table;
    int raw;
    if (index < 0) return FM_MENU_NONE;
    if (parent == ROOT_ID) return root_child(index);
    table = named(parent, &raw);
    if (!table || raw >= 0 || (unsigned int)index >= row_count(table)) return FM_MENU_NONE;
    return child_id(table, (unsigned int)index);
}

/* The record of a row of the engine's, or null for a stock row. */
static const struct xpp_menu_item *row_record(const struct menu_table *table, unsigned int raw)
{
    const unsigned int key = table->rows[raw].key;
    return key >= MOD_ROW_KEY && xpp_menu_item_of_row_key ? xpp_menu_item_of_row_key(key) : 0;
}

/* The row of `table` the build wrote for declared page `page`, or -1. */
static int declared_row(const struct menu_table *table, FM_MenuId page)
{
    unsigned int raw, count = FM_Projection_rowNode ? row_count(table) : 0;
    for (raw = 0; raw < count; ++raw) {
        const struct xpp_menu_item *record = row_record(table, raw);
        if (record && FM_Projection_rowNode(record) == page) return (int)raw;
    }
    return -1;
}

/* The menu tree lists a page declared for a tab in the place of the row the build wrote for it. */
int FM_ModMenu_bodyRow(FM_MenuId parent, FM_MenuId root)
{
    int held;
    const struct menu_table *table = named(parent, &held);
    return table && held < 0 ? declared_row(table, root) : -1;
}

/* A page below a tab that holds rows a mod writes itself (DEVTOOLS' OVERLAY RENDERING) lists what
 * stock's page does, so that no row is lost. The places of a computed list stay the tree's. */
FM_MenuId FM_ModMenu_bodyPage(FM_MenuId page)
{
    unsigned int slot, at, raw;
    for (slot = 0; slot < TAB_TABLES; ++slot) {
        const struct menu_table *tabs = tab_table(slot);
        for (at = 0; at < tab_rows(slot); ++at) {
            const struct menu_table *tab = row_page(tabs, at), *body;
            const int held = tab ? declared_row(tab, page) : -1;
            int own = 0;
            if (held < 0 || !(body = row_page(tab, (unsigned int)held))) continue;
            for (raw = 0; raw < row_count(body); ++raw) {
                const struct xpp_menu_item *record = row_record(body, raw);
                const int written = record && FM_Projection_rowOwn ? FM_Projection_rowOwn(record) : 0;
                if (written < 0) return FM_MENU_NONE;
                own |= written;
            }
            return own ? page_id(body) : FM_MENU_NONE;
        }
    }
    return FM_MENU_NONE;
}

FM_MenuId FM_MenuBody_getParentId(FM_MenuId id)
{
    const struct menu_table *table, *parent;
    int raw;
    unsigned int climbed;
    if (id == ROOT_ID) return FM_MENU_NONE;
#ifdef FM_MENU_my_menu
    if (id == FM_Id_make(FM_MENU_my_menu, 0)) return ROOT_ID;
#endif
    table = named(id, &raw);
    if (!table) return FM_MENU_NONE;
    if (raw >= 0) return is_tab_table(table) ? ROOT_ID : page_id(table);
    /* A page an option opens (ISO AUTO SETTING's) names the option table as
     * its parent; its parent page is the one that lists the value. A tab's
     * parent is the root. */
    for (parent = table_at(table->parent), climbed = 0; parent && !is_page(parent) && climbed < NEST_LIMIT; ++climbed)
        parent = table_at(parent->parent);
    return parent && is_page(parent) && !is_tab_table(parent) ? page_id(parent) : ROOT_ID;
}

FM_MenuId FM_MenuBody_getRootId(void)
{
    return ROOT_ID;
}

/* Entering a row that shares its page opens that page for the row: its title, rows and values follow
 * the row. Entering one of the engine's pages builds its rows again, as stock's menu does when it opens one:
 * a row's visible(), a title and a catalog's rows may have changed since they were last built. What
 * reads them rereads by revision, so the change is announced. Stock's own nodes are read in place. */
void FM_MenuBody_enter(FM_MenuId node)
{
    const unsigned int number = FM_Id_number(node);
    int raw, changed = 0;
    const struct menu_table *table = named(node, &raw);
    if (table && raw < 0 && FM_StockMenu_xp4Entered) FM_StockMenu_xp4Entered(table);
    if (table && raw >= 0 && shared_page(table, (unsigned int)raw) && xpp_menu_property_page) {
        (void)xpp_menu_property_page(FM_STOCK_MENU_TABLE_AT(table->rows[raw].child)->property);
        changed = 1;
    }
    if (number >= ENGINE_FIRST && number < ENGINE_FIRST + XPP_MENU_PAGES_MAX && xpp_menu_pages_refresh &&
        xpp_menu_pages_refresh() == 0)
        changed = 1;
    if (changed) FM_MenuChanged_emit();
}

void FM_MenuBody_leave(FM_MenuId node)
{
    (void)node;
}

const struct menu_table *FM_StockMenu_xp4Row(FM_MenuId id, unsigned int *raw)
{
    int at;
    const struct menu_table *table = named(id, &at);
    if (!table || at < 0 || row_page(table, (unsigned int)at)) return 0;
    *raw = (unsigned int)at;
    return table;
}

const struct menu_table *FM_StockMenu_xp4Node(FM_MenuId id, int *raw)
{
    return named(id, raw);
}

const struct menu_table *FM_StockMenu_xp4TableOf(unsigned int id) { return table_of(id); }

FM_MenuId FM_StockMenu_xp4NodeOf(unsigned int id, unsigned int key, int row)
{
    const struct menu_table *table = table_of(id);
    int raw;
    if (!table) return FM_MENU_NONE;
    if (!row) return is_page(table) && !is_tab_table(table) ? page_id(table) : FM_MENU_NONE;
    return (raw = row_of_key(table, key)) < 0 ? FM_MENU_NONE : child_id(table, (unsigned int)raw);
}

const struct menu_table *FM_StockMenu_xp4Table(unsigned int address)
{
    return table_at(address);
}

enum FM_MenuStatus FM_StockMenu_xp4RowStatus(const struct menu_table *table, unsigned int raw)
{
    return row_status(table, raw);
}

FM_MenuId FM_StockMenu_xp4OptionPage(const struct menu_table *table, unsigned int raw)
{
    const int key = FM_StockMenu_xp4PagedKey(table->property);
    const struct menu_table *page = key < 0 || key == EVERY_KEY || table->rows[raw].key == (unsigned int)key ?
        row_page(table, raw) : 0;
    return page ? page_id(page) : FM_MENU_NONE;
}

int FM_StockMenu_xp4Recording(void)
{
    return FM_STOCK_MENU_MODE() == FM_STOCK_MENU_MODE_REC;
}

int FM_StockMenu_xp4TabPlace(FM_MenuId id, unsigned int *index)
{
    int slot, raw;
    const struct menu_table *page = named(id, &raw);
    if (!page) return -1;
    if (raw >= 0) { /* a row of a tab table that opens no tab of its own (a link) */
        if (!is_tab_table(page)) return -1;
        *index = (unsigned int)raw;
        return page == tab_table(TABS_PLAY) ? TABS_PLAY : page == tab_table(TABS_MOVIE) ? TABS_MOVIE : TABS_REC;
    }
    for (slot = 0; slot < TAB_TABLES; ++slot) {
        const struct menu_table *tabs = tab_table((unsigned int)slot);
        if (tabs && table_at(page->parent) == tabs && (raw = opening_row(tabs, page)) >= 0) {
            *index = (unsigned int)raw;
            return slot;
        }
    }
    return -1;
}

/* The grouped SHOOTING MENU's sections (fm_stock_menu_facts.h). */
static const struct {
    const char *title;
    uint16_t tab;
    uint8_t remaining;
    uint16_t keys[FM_STOCK_MENU_SECTION_KEYS];
} sections[FM_STOCK_MENU_SECTION_COUNT] = {FM_STOCK_MENU_SECTIONS};

/* Nonzero when a section of tab `tab` names row key `key`. */
static int section_names(unsigned int tab, unsigned int key)
{
    unsigned int section, at;
    for (section = 0; section < FM_STOCK_MENU_SECTION_COUNT; ++section)
        for (at = 0; sections[section].tab == tab && sections[section].keys[at] != FM_STOCK_MENU_SECTION_END; ++at)
            if (sections[section].keys[at] == key) return 1;
    return 0;
}

/* Nonzero when `raw` is a row of lib/menu/xpp's right behind a stock row a section of the tab names:
 * the section lists it there, where its mod asked for it, and not among the remaining rows. */
static int follows_named(const struct menu_table *tab, unsigned int section_tab, unsigned int raw)
{
    if (tab->rows[raw].key < MOD_ROW_KEY) return 0;
    while (raw && tab->rows[raw].key >= MOD_ROW_KEY) --raw;
    return section_names(section_tab, tab->rows[raw].key);
}

int FM_StockMenu_xp4Section(unsigned int index, const char **title, FM_MenuId *page, FM_MenuId *rows,
                            unsigned int capacity)
{
    const struct menu_table *tab;
    unsigned int at, raw, count, listed = 0;
    int found;
    if (index >= FM_STOCK_MENU_SECTION_COUNT) return -1;
    *title = sections[index].title;
    *page = FM_MENU_NONE;
    tab = menu_table_by_key(sections[index].tab);
    if (!tab || table_of(tab->id) != tab || !is_tab_table(table_at(tab->parent))) return 0;
    *page = page_id(tab);
    count = row_count(tab);
    for (at = 0; sections[index].keys[at] != FM_STOCK_MENU_SECTION_END; ++at) {
        if ((found = row_of_key(tab, sections[index].keys[at])) < 0) continue;
        raw = (unsigned int)found;
        do {
            if (listed < capacity) rows[listed] = child_id(tab, raw);
            ++listed;
        } while (++raw < count && tab->rows[raw].key >= MOD_ROW_KEY);
    }
    if (sections[index].remaining) {
        for (raw = 0; raw < count; ++raw) {
            if (section_names(sections[index].tab, tab->rows[raw].key) ||
                follows_named(tab, sections[index].tab, raw)) continue;
            if (listed < capacity) rows[listed] = child_id(tab, raw);
            ++listed;
        }
    }
    return (int)listed;
}

unsigned int FM_StockMenu_xp4ModKey(FM_MenuId id)
{
    const struct menu_table *table, *parent;
    int raw;
    table = named(id, &raw);
    if (!table) return 0;
    if (raw < 0) { /* a page: the row that opens it */
        parent = table_at(table->parent);
        raw = parent ? opening_row(parent, table) : -1;
        table = parent;
    }
    return raw >= 0 && table->rows[raw].key >= MOD_ROW_KEY ? table->rows[raw].key : 0;
}

static int same_name(const char *a, const char *b)
{
    while (*a && *a == *b) ++a, ++b;
    return *a == *b;
}

/* The node of the first row below `table` (a page, in the order stock's menu lists them) whose
 * declaration has `identity`; a row that opens a page that sits there is that page. */
static FM_MenuId find_mod(const struct menu_table *table, const char *identity, unsigned int depth)
{
    unsigned int raw, count = row_count(table);
    for (raw = 0; raw < count; ++raw) {
        const unsigned int key = table->rows[raw].key;
        const struct menu_table *page = row_page(table, raw);
        const char *own = key >= MOD_ROW_KEY ? xpp_menu_row_identity(key) : 0;
        FM_MenuId found;
        if (own && same_name(own, identity)) return child_id(table, raw);
        if (page && depth < NEST_LIMIT && owns_page(table, raw, page) &&
            (found = find_mod(page, identity, depth + 1)) != FM_MENU_NONE)
            return found;
    }
    return FM_MENU_NONE;
}

FM_MenuId FM_StockMenu_xp4ModNode(const char *identity)
{
    unsigned int slot;
    if (!identity || !xpp_menu_row_identity) return FM_MENU_NONE;
    for (slot = 0; slot < TAB_TABLES; ++slot) {
        const struct menu_table *tabs = tab_table(slot);
        unsigned int raw, count = tabs ? row_count(tabs) : 0;
        for (raw = 0; raw < count; ++raw) {
            const struct menu_table *tab = row_page(tabs, raw);
            const FM_MenuId found = tab ? find_mod(tab, identity, 0) : FM_MENU_NONE;
            if (found != FM_MENU_NONE) return found;
        }
    }
    return FM_MENU_NONE;
}

unsigned int FM_StockMenu_xp4OptionProperty(FM_MenuId id)
{
    unsigned int raw;
    const struct menu_table *table = FM_StockMenu_xp4Row(id, &raw);
    const struct menu_table *options = table ? row_child(table, raw) : 0;
    return options ? options->property : 0;
}

int FM_StockMenu_xp4DisplayAdjustment(FM_MenuId id)
{
    return listed_in(display_properties, FM_StockMenu_xp4OptionProperty(id));
}

int FM_StockMenu_xp4QuickSlots(FM_MenuId id)
{
    return listed_in(quick_slot_properties, FM_StockMenu_xp4OptionProperty(id));
}

int FM_StockMenu_xp4BackRestores(FM_MenuId id)
{
    return listed_in(back_restores, FM_StockMenu_xp4OptionProperty(id));
}

const unsigned short *FM_StockMenu_xp4ShiftGrid(FM_MenuId id)
{
    const unsigned int property = FM_StockMenu_xp4OptionProperty(id);
    for (unsigned int at = 0; shift_grids[at].picker; ++at)
        if (shift_grids[at].picker == property) return shift_grids[at].steps;
    return 0;
}

int FM_StockMenu_xp4ToneEditor(FM_MenuId id)
{
    return listed_in(tone_editors, FM_StockMenu_xp4PageProperty(id));
}

int FM_StockMenu_xp4Command(FM_MenuId id)
{
    int raw;
    const struct menu_table *table = named(id, &raw);
    return table && raw >= 0 && !table->rows[raw].child;
}

int FM_StockMenu_xp4RunsAtOnce(FM_MenuId id)
{
    int raw;
    unsigned int at;
    const struct menu_table *table = named(id, &raw);
    for (at = 0; table && raw >= 0 && immediate_commands[at].property; ++at)
        if (immediate_commands[at].property == table->property && immediate_commands[at].key == table->rows[raw].key)
            return 1;
    return 0;
}

unsigned int FM_StockMenu_xp4PageProperty(FM_MenuId id)
{
    int raw;
    const struct menu_table *table = named(id, &raw);
    return table && raw < 0 ? table->property : 0;
}

/* From a node, its tables up to the tab table: each table and the key of
 * the row in it that leads on. A page is reached through the row that
 * opens it in the table it names as its parent. Stock's menu has no way
 * to a row of an engine page: a node in one has none. At the movie position
 * the tree lists SET UP as the REC tab table's page, but stock's menu opens
 * the movie tab table and that table's own SET UP header over the same rows,
 * so the way starts with those (as #4454's does for the STOCK look). */
unsigned int FM_StockMenu_xp4Route(FM_MenuId id, const struct menu_table **tables, unsigned int *keys,
                                   unsigned int capacity)
{
    const struct menu_table *table, *parent;
    unsigned int count = 0, at;
    int raw;
    table = named(id, &raw);
    if (!table || !capacity || engine_index(table) >= 0) return 0;
    if (raw >= 0) {
        tables[count] = table;
        keys[count++] = table->rows[raw].key;
    }
    for (; !is_tab_table(table); table = parent) {
        parent = table_at(table->parent);
        if (!parent || count == capacity || (raw = opening_row(parent, table)) < 0) return 0;
        tables[count] = parent;
        keys[count++] = parent->rows[raw].key;
    }
    /* Outermost first. */
    for (at = 0; at < count / 2; ++at) {
        const struct menu_table *swap_table = tables[at];
        unsigned int swap_key = keys[at];
        tables[at] = tables[count - 1 - at];
        keys[at] = keys[count - 1 - at];
        tables[count - 1 - at] = swap_table;
        keys[count - 1 - at] = swap_key;
    }
    if (count && tables[0] == tab_table(TABS_REC) && movie_position()) {
        const struct menu_table *movie = tab_table(TABS_MOVIE);
        if ((raw = row_of_key(movie, keys[0])) < 0) return 0;
        tables[0] = movie;
        if (count > 1) { /* a header stock's table array does not select: SET UP's id is the REC one's */
            tables[1] = movie->rows[raw].child ? FM_STOCK_MENU_TABLE_AT(movie->rows[raw].child) : 0;
            if (!tables[1] || row_of_key(tables[1], keys[1]) < 0) return 0;
        }
    }
    return count;
}

void FM_StockMenu_boot(void)
{
    FM_MenuBody_publish();
    FM_Action_registerProvider(FM_StockMenu_xp4Actions(), FM_ID_ANCHOR_FIRST, FM_ID_ANCHOR_LAST);
    FM_Action_registerProvider(FM_StockMenu_xp4Actions(), FM_ID_STOCK_MENU_FIRST, FM_ID_STOCK_MENU_LAST);
}
