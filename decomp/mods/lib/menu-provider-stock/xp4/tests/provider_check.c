/* The X-T3 stock menu and action providers over a small set of
 * stock-shaped tables: the tabs of both tab tables under the root by UI mode, which
 * tables are pages, a page that sits where it names its parent and is a
 * link elsewhere, values, commands, row states, a mod row, anchors, refused
 * ids and the conformance walk; then the rows' actions through the action
 * registry: options, grouped options, the current option, allowed options,
 * commands, toggles, the page an option opens, the rows with no action
 * (EDIT/SAVE QUICK MENU's slots among them), the function buttons' shared
 * property, apply's calls to stock, recorded by the stand-ins below, a
 * range listed from its lowest step, the previews of a range and a live
 * picker, and MY MENU's names for pages and rows. */
#include "conformance.h"
#include "fm_menu_body.h"
#include "fm_menu.h"
#include "fm_menu_events.h"
#include "fm_mod_menu.h"
#include "fm_stock_menu_facts.h"
#include "fm_stock_menu_xp4.h"
#include "fm_stock_names.h"
#include "fm_stock_settings_xp4.h"
#include "xpp_menu_lists.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#define END XPP_MENU_ROW_END
#define CAPTION(n) {{0x100u + (n), 0x200u + (n)}}

/* Table ids, and the address that names each: its id plus one. */
enum { REC_TABS = 0, PLAY_TABS = 1, MOVIE_TABS = 2, MOVIE = 3, IQ = 10, SETUP = 11, PLAYBACK = 12, PLAY_SETUP = 13, MY_MENU = 14,
       POWER = 20, OPTIONS = 21, SLOTS = 22, SLOT = 23, PLAIN = 24, ISO_AUTO = 25, FILMS = 26, ACROS = 27,
       LIVE = 28, FN = 29, BUTTON = 30, ISO_PAGE = 31, Q_SLOTS = 32, Q_FUNCTIONS = 33, SCALE = 34, AXES = 35,
       STEPS = 36, FN_LIST = 37, FN_VALUE = 38, CHOICE = 39, COMMANDS = 40, TABLES = 41 };
#define AT(id) ((id) + 1u)
enum { MOD_KEY = 0x7f10, HIDDEN_KEY = 0x33, DIMMED_KEY = 0x34, TAB_DIMMED_KEY = 0xef };

/* I.Q., SET UP, and MY MENU, which stock dims while it holds no items. */
static const struct menu_row rec_tab_rows[] = {{0xea, AT(IQ)}, {0xf0, AT(SETUP)}, {TAB_DIMMED_KEY, AT(MY_MENU)},
                                               {END, 0}};
/* The movie position's: a tab of its own, then SET UP, whose table here shares SET UP's id and is not the
 * one that id selects, and MY MENU. */
enum { MOVIE_SETUP_AT = 0x7500 };
static const struct menu_row movie_tab_rows[] = {{0xec, AT(MOVIE)}, {0xf0, MOVIE_SETUP_AT}, {TAB_DIMMED_KEY, 0},
                                                 {END, 0}};
static const struct menu_table movie_setup;
static const struct menu_row play_tab_rows[] = {{0xf1, AT(PLAYBACK)}, {0xf0, AT(PLAY_SETUP)}, {END, 0}};
/* I.Q.: POWER (a page), a value, a command, POWER again, a left-out row, a mod row,
 * a table of slot pages, a page-kind table of plain values, ISO AUTO's picker, and a
 * value with a group of options (FILM SIMULATION's ACROS). */
static struct menu_row iq_rows[] = {{1, AT(POWER)}, {2, AT(OPTIONS)}, {3, 0}, {4, AT(POWER)},
                                          {HIDDEN_KEY, 0}, {MOD_KEY, 0}, {5, AT(SLOTS)}, {6, AT(PLAIN)},
                                          {7, AT(ISO_AUTO)}, {8, AT(FILMS)}, {END, 0}};
/* SET UP: POWER, which sits in I.Q., a dimmed command, a list stock draws itself, Fn, and
 * EDIT/SAVE QUICK MENU. */
static const struct menu_row setup_rows[] = {{1, AT(POWER)}, {DIMMED_KEY, 0}, {9, AT(LIVE)}, {10, AT(FN)},
                                             {11, AT(Q_SLOTS)}, {12, AT(SCALE)}, {13, AT(AXES)}, {14, AT(STEPS)},
                                             {END, 0}};
/* A scale stock lists from its highest step: +2 to -2 (keys 0 to 4). */
static const struct menu_row scale_rows[] = {{0, 0}, {1, 0}, {2, 0}, {3, 0}, {4, 0}, {END, 0}};
static const struct menu_resource scale_records[5] = {{{0, 0, 0x602}}, {{0, 0, 0x601}}, {{0, 0, 0x600}},
                                                      {{0, 0, 0x6ff}}, {{0, 0, 0x6fe}}};
/* SET UP's records; the last keeps its caption in word 2, as a page below a tab does. */
static const struct menu_resource setup_records[8] = {CAPTION(0), CAPTION(1), CAPTION(2), CAPTION(3), CAPTION(4),
                                                      CAPTION(5), {{0x106, 0, 0x406}}, CAPTION(7)};
/* A scale whose steps have only a description and stock's rows draw word 1 (AF-C CUSTOM SETTING's
 * TRACKING SENSITIVITY): +4 to 0 (keys 0 to 4). */
static const struct menu_resource steps_records[5] = {{{0, 0x604, 0, 0x410}}, {{0, 0x603, 0, 0x410}},
                                                      {{0, 0x602, 0, 0x410}}, {{0, 0x601, 0, 0x410}},
                                                      {{0, 0x600, 0, 0x410}}};
/* Two axes listed one after the other (COLOR ADJUSTMENT's): numbers, but no scale. */
static const struct menu_row axes_rows[] = {{0, 0}, {1, 0}, {2, 0}, {3, 0}, {END, 0}};
static const struct menu_resource axes_records[4] = {{{0, 0, 0x601}}, {{0, 0, 0x6ff}}, {{0, 0, 0x601}},
                                                     {{0, 0, 0x6ff}}};
/* ISO AUTO's option opens the page of its settings, which names the option table its parent. */
static const struct menu_row iso_rows[] = {{1, AT(ISO_PAGE)}, {END, 0}};
/* EDIT/SAVE QUICK MENU: a slot without a caption, opening the functions it can hold. */
static const struct menu_row q_slot_rows[] = {{0, AT(Q_FUNCTIONS)}, {END, 0}};
/* FUNCTION (Fn) SETTING: buttons 2 and 3, and a dimmed button 4, sharing one property. */
static const struct menu_row fn_rows[] = {{2, AT(BUTTON)}, {3, AT(BUTTON)}, {4, AT(BUTTON)}, {END, 0}};
static const struct menu_row one_row[] = {{1, 0}, {END, 0}};
/* FUNCTION (Fn) SETTING: keys 1 and 2, buttons 0 and 1 by the list's conversion table, share one
 * property. A list whose cursor row is the setting (FACE DETECTION: ON opens a setting, OFF none) and one
 * of commands (FORMAT), both stock's to run though the first is of a page kind. */
static const struct menu_row my_menu_rows[] = {{1, 0}, {20, AT(FN_LIST)}, {21, AT(CHOICE)}, {22, AT(COMMANDS)}, {END, 0}};
static const struct menu_row fn_list_rows[] = {{1, AT(FN_VALUE)}, {2, AT(FN_VALUE)}, {END, 0}};
static const struct menu_row choice_rows[] = {{0, AT(OPTIONS)}, {1, 0}, {END, 0}};
static const struct menu_row options_rows[] = {{0, 0}, {1, 0}, {END, 0}};
/* POWER and a slot hold one setting each: a row that opens a table of its own. */
static const struct menu_row setting_rows[] = {{1, AT(OPTIONS)}, {END, 0}};
static const struct menu_row slots_rows[] = {{1, AT(SLOT)}, {END, 0}};
static const struct menu_row films_rows[] = {{0, 0}, {16, AT(ACROS)}, {5, 0}, {END, 0}};
static const struct menu_resource records[11] = {CAPTION(0), CAPTION(1), CAPTION(2), CAPTION(3), CAPTION(4),
                                                 CAPTION(5), CAPTION(6), CAPTION(7), CAPTION(8), CAPTION(9),
                                                 CAPTION(10)};
/* Option records: {title, row value, caption, description, artwork}. The second option has
 * only a description. */
static const struct menu_resource option_records[2] = {{{0, 0x210, 0x300, 0x400, 0x500}},
                                                       {{0, 0x211, 0, 0x401, 0}}};
/* A slot's page: its row has no caption, as a screen stock draws itself (DATE/TIME, MOVIE MODE). */
static const struct menu_resource uncaptioned_records[1] = {{{0, 0, 0}}};
/* FILMS: two options and a group without a caption, whose rows are options of their own. The last
 * option's caption is a stock icon id, as F-Log/HLG RECORDING's are. The last option and the group's
 * second row draw a badge on the value's row (word 1), as stock's film rows do. */
static const struct menu_resource film_records[3] = {{{0, 0, 0x320}}, {{0, 0xff000311, 0, 0, 0xff000411}},
                                                     {{0, 0xff000321, 0xff000322}}};
/* EDIT/SAVE QUICK MENU's slot: no caption. */
static const struct menu_resource q_slot_records[1] = {{{0}}};
static const struct menu_resource acros_records[2] = {{{0, 0, 0x310}}, {{0, 0xff000312, 0x311}}};

static const struct menu_table movie_setup = {.parent = AT(MOVIE_TABS), .rows = setup_rows,
                                              .resources = setup_records, .id = SETUP};
static struct menu_table tables[TABLES] = {
    [REC_TABS] = {.rows = rec_tab_rows, .resources = records, .id = REC_TABS, .property = 9},
    [PLAY_TABS] = {.rows = play_tab_rows, .resources = records, .id = PLAY_TABS, .property = 9},
    [MOVIE_TABS] = {.rows = movie_tab_rows, .resources = records, .id = MOVIE_TABS, .property = 9},
    [MOVIE] = {.parent = AT(MOVIE_TABS), .rows = one_row, .resources = records, .id = MOVIE},
    [IQ] = {.parent = AT(REC_TABS), .rows = iq_rows, .resources = records, .id = IQ, .property = 0x28e},
    [SETUP] = {.parent = AT(REC_TABS), .rows = setup_rows, .resources = setup_records, .id = SETUP},
    [PLAYBACK] = {.parent = AT(PLAY_TABS), .rows = one_row, .resources = records, .id = PLAYBACK},
    [PLAY_SETUP] = {.parent = AT(PLAY_TABS), .rows = one_row, .resources = records, .id = PLAY_SETUP},
    [MY_MENU] = {.parent = AT(REC_TABS), .rows = my_menu_rows, .resources = records, .id = MY_MENU},
    [POWER] = {.kind = 4, .parent = AT(IQ), .rows = setting_rows, .resources = records, .id = POWER},
    [OPTIONS] = {.kind = 0, .parent = AT(IQ), .rows = options_rows, .resources = option_records, .id = OPTIONS,
                 .property = 0x2d5},
    [SLOTS] = {.parent = AT(IQ), .rows = slots_rows, .resources = records, .id = SLOTS},
    [SLOT] = {.kind = 4, .parent = AT(SLOTS), .rows = setting_rows, .resources = uncaptioned_records, .id = SLOT},
    [PLAIN] = {.kind = 4, .parent = AT(IQ), .rows = options_rows, .resources = option_records, .id = PLAIN,
               .property = 0xb1},
    [ISO_AUTO] = {.parent = AT(IQ), .rows = iso_rows, .resources = option_records, .id = ISO_AUTO,
                  .property = 0x38e},
    [ISO_PAGE] = {.kind = 4, .parent = AT(ISO_AUTO), .rows = setting_rows, .resources = records, .id = ISO_PAGE},
    [Q_SLOTS] = {.kind = 1, .parent = AT(SETUP), .rows = q_slot_rows, .resources = q_slot_records,
                 .id = Q_SLOTS, .property = 0x240},
    [Q_FUNCTIONS] = {.parent = AT(Q_SLOTS), .rows = options_rows, .resources = acros_records,
                     .id = Q_FUNCTIONS, .property = 0x241},
    [FILMS] = {.kind = 2, .parent = AT(IQ), .rows = films_rows, .resources = film_records, .id = FILMS,
               .property = 0x2fc},
    [ACROS] = {.parent = AT(FILMS), .rows = options_rows, .resources = acros_records, .id = ACROS,
               .property = 0x2fd},
    [LIVE] = {.parent = AT(SETUP), .rows = options_rows, .resources = records, .id = LIVE, .property = 0x26e},
    [FN] = {.kind = 4, .parent = AT(SETUP), .rows = fn_rows, .resources = records, .id = FN, .property = 0x259},
    [BUTTON] = {.kind = 2, .parent = AT(FN), .rows = options_rows, .resources = option_records, .id = BUTTON,
                .property = 0x25a},
    [SCALE] = {.kind = 7, .parent = AT(SETUP), .rows = scale_rows, .resources = scale_records, .id = SCALE,
               .property = 0x47},
    [STEPS] = {.kind = 4, .parent = AT(SETUP), .rows = scale_rows, .resources = steps_records, .id = STEPS,
               .property = 0x4c5},
    [AXES] = {.kind = 7, .parent = AT(SETUP), .rows = axes_rows, .resources = axes_records, .id = AXES,
              .property = 0x50},
    [FN_LIST] = {.kind = 4, .parent = AT(MY_MENU), .rows = fn_list_rows, .resources = records, .id = FN_LIST,
                 .property = 0x1b},
    [FN_VALUE] = {.parent = AT(FN_LIST), .rows = options_rows, .resources = option_records, .id = FN_VALUE,
                  .property = 0x2dc},
    [CHOICE] = {.kind = 4, .parent = AT(MY_MENU), .rows = choice_rows, .resources = acros_records, .id = CHOICE,
                .property = 0x3d2},
    [COMMANDS] = {.parent = AT(MY_MENU), .rows = options_rows, .resources = acros_records, .id = COMMANDS,
                  .property = 0x102},
};

unsigned int check_mode = FM_STOCK_MENU_MODE_REC, check_movie_tab;
volatile unsigned char input_record_mode = 0x21;

/* lib/menu/xpp's option table of a mod's value row: an engine table, not in stock's table array,
 * whose property is its entry's (0x7f01). The entry lists OFF, ON and a third value that is never
 * allowed; `catalog_turns` makes it a catalog that turns pages. */
enum { ENGINE_AT = 0x7000, ENTRY_PROPERTY = 0x7f01 };
static const struct menu_row no_rows[] = {{END, 0}};
static const struct menu_table engine_table = {.rows = no_rows, .id = 0x7f03, .property = ENTRY_PROPERTY};
static int entry_off; /* the entry allows none of its values */
static unsigned int entry_values = 2, entry_held, entry_chosen = ~0u, catalog_turns, entry_names;
static unsigned int alias_opener, chosen_for; /* the row the shared page was opened for */
unsigned int xpp_menu_property_values(unsigned int property)
{
    return property == ENTRY_PROPERTY ? entry_values : 0;
}
const char *xpp_menu_property_label(unsigned int property, unsigned int index)
{
    static const char *const labels[] = {"OFF", "ON", "AUTO"};
    return property == ENTRY_PROPERTY && index < entry_values ? labels[index] : 0;
}
int xpp_menu_property_allowed(unsigned int property, unsigned int index)
{
    return property == ENTRY_PROPERTY && index < 2 && !entry_off;
}
int xpp_menu_property_choose(unsigned int property, unsigned int index)
{
    if (property != ENTRY_PROPERTY || index >= entry_values) return 0;
    entry_chosen = entry_held = index;
    chosen_for = alias_opener;
    return 1;
}
int xpp_menu_property_keeps_open(unsigned int property, unsigned int index)
{
    return property == ENTRY_PROPERTY && catalog_turns && index == 0;
}

/* lib/menu/xpp's built pages (xpp_menu_property.h): page 0 under I.Q. holds a value, a command, a
 * heading, a nested page (1) and a page that shows its value (2, reached through a caption copy). A
 * page is built while it lists a row. Their ids are the engine's (PAGE_PROPERTY + n); their records
 * keep a stock caption in word 1 and the label in word 2, as the engine's pages do. */
enum { PAGE_AT = 0x7100, CAPTION_AT = 0x7200, NO_VALUES_AT = 0x7300, PAGE_PROPERTY = 0x7600, ENGINE_PAGES = 3,
       NO_VALUES_PROPERTY = 0x7f05, STOCK_CAPTION = 0x999, ENGINE_LABEL = 0x7a0 };
#define PAGE_ADDRESS(n) (PAGE_AT + (n))
enum { PAGE_VALUE_KEY = 0x7f20, PAGE_COMMAND_KEY = 0x7f21, PAGE_HEADING_KEY = 0x7f22, PAGE_NESTED_KEY = 0x7f23,
       PAGE_CAPTION_KEY = 0x7f24, NESTED_VALUE_KEY = 0x7f30, CAPTION_VALUE_KEY = 0x7f31 };
static const struct menu_table no_values_table = {.rows = no_rows, .id = 0x7f07, .property = NO_VALUES_PROPERTY};
static struct menu_row page0_rows[] = {{PAGE_VALUE_KEY, ENGINE_AT}, {PAGE_COMMAND_KEY, NO_VALUES_AT},
                                             {PAGE_HEADING_KEY, NO_VALUES_AT}, {PAGE_NESTED_KEY, PAGE_ADDRESS(1)},
                                             {PAGE_CAPTION_KEY, CAPTION_AT}, {END, 0}};
static const struct menu_row page1_rows[] = {{NESTED_VALUE_KEY, ENGINE_AT}, {END, 0}};
static const struct menu_row page2_rows[] = {{CAPTION_VALUE_KEY, ENGINE_AT}, {END, 0}};
#define ENGINE_RECORD(n) {{0x700 + (n), STOCK_CAPTION, ENGINE_LABEL + (n)}}
static const struct menu_resource page0_records[5] = {ENGINE_RECORD(0), ENGINE_RECORD(1), ENGINE_RECORD(2),
                                                      ENGINE_RECORD(3), ENGINE_RECORD(4)};
static const struct menu_resource page1_records[1] = {ENGINE_RECORD(5)};
static const struct menu_resource page2_records[1] = {ENGINE_RECORD(6)};
static const struct menu_table engine_pages[ENGINE_PAGES] = {
    {.parent = AT(IQ), .rows = page0_rows, .resources = page0_records, .id = PAGE_PROPERTY, .kind = 4,
     .property = 6},
    {.parent = PAGE_ADDRESS(0), .rows = page1_rows, .resources = page1_records, .id = PAGE_PROPERTY + 1,
     .kind = 4, .property = 6},
    {.parent = PAGE_ADDRESS(0), .rows = page2_rows, .resources = page2_records, .id = PAGE_PROPERTY + 2,
     .kind = 4, .property = 6},
};
/* The caption copy of page 2 in page 0's row: one caption row, the page's id, and the page's
 * property (PAGE_PROPERTY + 2) as its own, which xpp_menu_property_page names the page by. */
static const struct menu_table caption_copy = {.parent = PAGE_ADDRESS(0), .rows = no_rows, .id = PAGE_PROPERTY + 2,
                                               .property = PAGE_PROPERTY + 2};
static int page_built[ENGINE_PAGES] = {1, 1, 1};
int xpp_menu_property_page_index(const struct menu_table *table)
{
    int index;
    for (index = 0; index < ENGINE_PAGES; ++index)
        if (table == &engine_pages[index]) return page_built[index] ? index : -1;
    return -1;
}
const struct menu_table *xpp_menu_property_page_at(unsigned int index)
{
    return index < ENGINE_PAGES && page_built[index] ? &engine_pages[index] : 0;
}
/* Two rows that share page 1 (.open_page): each has a caption table of its own, and the page takes the
 * row it was last opened for as its context. */
enum { ALIAS_AT = 0x7400, ALIAS_PROPERTY = 0x7f40, ALIAS_CAPTION = 0x8100 };
static const struct menu_table alias_tables[2] = {
    {.parent = PAGE_ADDRESS(0), .rows = no_rows, .id = ALIAS_PROPERTY, .property = ALIAS_PROPERTY},
    {.parent = PAGE_ADDRESS(0), .rows = no_rows, .id = ALIAS_PROPERTY + 1, .property = ALIAS_PROPERTY + 1},
};
static int is_alias_property(unsigned int property)
{
    return property == ALIAS_PROPERTY || property == ALIAS_PROPERTY + 1;
}
const struct menu_table *xpp_menu_property_shared_page(unsigned int property)
{
    return is_alias_property(property) ? &engine_pages[1] : 0;
}
const struct menu_table *xpp_menu_property_page(unsigned int property)
{
    if (is_alias_property(property)) {
        alias_opener = property;
        return &engine_pages[1];
    }
    return property == PAGE_PROPERTY + 2 && page_built[2] ? &engine_pages[2] : 0;
}
/* Page 2's row shows its value: the caption of the page item. */
enum { PAGE_CAPTION = 0x8002, ENTRY_CAPTION = 0x8f01 };
unsigned int xpp_menu_property_caption(unsigned int property)
{
    if (is_alias_property(property)) return ALIAS_CAPTION + (property - ALIAS_PROPERTY);
    return property == PAGE_PROPERTY + 2 ? PAGE_CAPTION : property == ENTRY_PROPERTY && entry_names ? ENTRY_CAPTION : 0;
}
int xpp_menu_property_heading(unsigned int key)
{
    return key == PAGE_HEADING_KEY;
}
/* A row with an .activate that is no action row (it lists values too): MOD_KEY while `activating`. */
static int activating;
int xpp_menu_property_activates(unsigned int key)
{
    return activating && key == MOD_KEY;
}
/* lib/menu/xpp's page rebuild: counted; it answers 0 when it rebuilt and -1 while stock's menu is open;
 * `reorder` has it swap page 0's first two rows, as a visible() that changed would move them. */
static int refresh_result, reorder;
static unsigned int refreshes;
static struct menu_row page0_rows[];
int xpp_menu_pages_refresh(void)
{
    if (refresh_result) return refresh_result;
    ++refreshes;
    if (reorder) {
        const struct menu_row held = page0_rows[0];
        page0_rows[0] = page0_rows[1];
        page0_rows[1] = held;
    }
    return 0;
}
/* The declarations' names: what MY MENU pins as "mod:<identity>". */
const char *xpp_menu_row_identity(unsigned int key)
{
    switch (key) {
    case MOD_KEY: return "iq_mod";
    case PAGE_VALUE_KEY: return "page_value";
    case PAGE_COMMAND_KEY: return "page_command";
    case PAGE_HEADING_KEY: return "page_heading";
    case PAGE_NESTED_KEY: return "nested_page";
    case PAGE_CAPTION_KEY: return "caption_page";
    case NESTED_VALUE_KEY: return "nested_value";
    case CAPTION_VALUE_KEY: return "caption_value";
    default: return 0;
    }
}

/* The records behind mods' rows: MOD_KEY's stands for `declared` while that is set, and a row of the
 * first page is one the build wrote (0), one its mod wrote (1) or a computed list's (-1). */
struct xpp_menu_item { unsigned int key; };
static FM_MenuId declared;
static int first_row_own;
const struct xpp_menu_item *xpp_menu_item_of_row_key(unsigned int key)
{
    static struct xpp_menu_item records[2];
    records[key == MOD_KEY].key = key;
    return &records[key == MOD_KEY];
}
FM_MenuId FM_Projection_rowNode(const struct xpp_menu_item *item)
{
    return item->key == MOD_KEY ? declared : FM_MENU_NONE;
}
int FM_Projection_rowOwn(const struct xpp_menu_item *item)
{
    return item->key == PAGE_VALUE_KEY ? first_row_own : 0;
}

const struct menu_table *check_table_at(unsigned int address)
{
    if (address == ENGINE_AT) return &engine_table;
    if (address == CAPTION_AT) return &caption_copy;
    if (address >= ALIAS_AT && address < ALIAS_AT + 2) return &alias_tables[address - ALIAS_AT];
    if (address == NO_VALUES_AT) return &no_values_table;
    if (address >= PAGE_AT && address < PAGE_AT + ENGINE_PAGES) return &engine_pages[address - PAGE_AT];
    if (address == MOVIE_SETUP_AT) return &movie_setup;
    return address && address <= TABLES ? &tables[address - 1] : 0;
}

const struct menu_table *check_table_of_id(unsigned int id)
{
    return id < TABLES ? &tables[id] : 0;
}

struct menu_table *menu_table_by_key(unsigned int key)
{
    return key == 0x49 ? &tables[IQ] : key == 0x4e ? &tables[SETUP] : key == 0x50 ? &tables[PLAYBACK] :
        key == 0x5e ? &tables[MOVIE] : 0;
}

/* lib/actions' change event: the revision advances, then the readers are told. */
static unsigned int emitted;
void FM_MenuChanged_emit(void)
{
    ++emitted;
    FM_Menu_advanceRevision();
}

/* What lib/menu's hook answers for the mod row: 0 enabled, 2 dimmed (an item that is not visible, a
 * mod's gray rule), 3 left out. */
static int mod_state;
static unsigned int hidden_opt_property, hidden_opt_item;
static int hidden_opt_active, hidden_opt_answer = 3;
/* While `linked`, as stock links settings and buttons: FILMS' option 5 is dimmed while IMAGE SIZE holds
 * its option 1, and a button's option 1 while button 3's row is open. `asked` counts the questions. */
static int linked;
static unsigned int asked, size_held;
extern volatile unsigned char menu_function_button;

int menucom_request(unsigned int property, unsigned int item)
{
    ++asked;
    if (hidden_opt_active && property == hidden_opt_property && item == hidden_opt_item) return hidden_opt_answer;
    if (linked && property == 0x2fc && item == 5) return size_held == 1 ? 2 : 0;
    if (linked && property == 0x25a && item == 1) return menu_function_button == 3 ? 2 : 0;
    if (item == MOD_KEY) return mod_state;
    if (property == 0x2d5) return item == 0 ? 2 : 0; /* the value's first option is not offered */
    if (property == 0x2fd) return item == 0 ? 2 : 0; /* nor ACROS's first */
    if (property == 0x259) return item == 4 ? 2 : 0;  /* button 4 is dimmed */
    return item == HIDDEN_KEY ? 3 : item == DIMMED_KEY || item == TAB_DIMMED_KEY ? 2 :
        item == 0xf0 ? 3 : 0; /* SET UP's tab answers 3 on the camera and is shown */
}

/* What stock holds for each property; the buttons' by the row stock's menu has open. */
static unsigned int size_held = 1;
static unsigned int scale_held = 1, film = 16, acros = 1, shutter = 7, buttons[10] = {0, 0, 0, 1};
volatile unsigned char menu_open, menu_function_button;
/* The Fn buttons' functions, by the button stock's byte names; its Fn list maps row key k to k - 1. */
volatile unsigned char check_fn_index = 6;
static unsigned int fn_held[8] = {0, 1}, choice_held = 1;
unsigned int conv_lookup(unsigned int property, unsigned int value, unsigned int in, unsigned int out)
{
    return property == 0x1b && !in && out == 1 ? value - 1u : 0x7ffffffeu;
}
/* The row stock's own list shows: ISO AUTO's stored code (`iso_held`) is row 1 while it is 7. */
static unsigned int iso_held = 1;
unsigned int menu_shown_value(unsigned int mode, unsigned int query, unsigned int table, unsigned int property)
{
    (void)table;
    return mode == 1 && query == 1 && property == 0x38e && iso_held == 7 ? 1u : 0x7ffffffeu;
}
/* The body's own work after an apply. */
static unsigned int applied_property;
void FM_StockMenu_xp4Applied(unsigned int property) { applied_property = property; }
/* REC mode, as the captured boot the menu tables come from. */
volatile unsigned char ui_mode = 3;
unsigned int dispatch_current_task(void) { return 1; }
unsigned int setp_effective_get(unsigned int property)
{
    return property == 0x2d5 ? size_held : property == 0x2fc ? film : property == 0x2fd ? acros :
        property == 0xb1 ? shutter : property == 0x38e ? iso_held : property == 0x2dc ? fn_held[check_fn_index % 8] :
        property == 0x3d2 ? choice_held : property == 0x47 ? scale_held : property == 0x25a ? buttons[menu_function_button % 10] :
        property == ENTRY_PROPERTY ? entry_held : 0;
}

/* The apply calls, in order. */
static char calls[512];
static unsigned int passing = 1u << 2; /* the dependency levels that pass */
static int blocked, mod_takes;
static void note(const char *format, ...)
{
    size_t used = strlen(calls);
    va_list args;
    va_start(args, format);
    vsnprintf(calls + used, sizeof calls - used, format, args);
    va_end(args);
}
int setp_check_dependencies(unsigned int level, unsigned int property, unsigned int row)
{
    note("dep%u %x %u;", level, property, row);
    return (passing >> level) & 1u;
}
void menu_setparam(unsigned int property, unsigned int row, unsigned int flags)
{
    note("setparam %x %u %x open%u;", property, row, flags, menu_open);
}
void setp_apply_row(unsigned int property, unsigned int value)
{
    note("apply %x %u;", property, value);
    if (property == 0x2d5) size_held = value;
    if (property == 0x2fc) film = value;
    if (property == 0x2fd) acros = value;
    if (property == 0xb1) shutter = value;
    if (property == 0x47) scale_held = value;
    if (property == 0x25a) buttons[menu_function_button % 10] = value;
    if (property == 0x2dc) fn_held[check_fn_index % 8] = value;
    if (property == 0x38e) iso_held = value == 1 ? 7 : value; /* AUTO1 is stored as another code */
}
/* lib/menu-stock-choices' like key, while `liking`: IMAGE SIZE's key 1 stands on key 5. */
static int liking;
void xpp_menu_stock_like(unsigned int property, unsigned int *key)
{
    if (liking && property == 0x2d5 && *key == 1) *key = 5;
}

/* lib/menu-stock-choices' held extra key: the key a mod's choice holds for IMAGE SIZE (0 for none), while
 * stock's getter answers the key underneath. `track_extra` has the apply hook store the key it takes. */
static unsigned int extra_held;
static int track_extra;
int xpp_menu_stock_extra(unsigned int property, unsigned int *key)
{
    if (property != 0x2d5 || !extra_held) return 0;
    *key = extra_held;
    return 1;
}

/* lib/menu/xpp's action rows, while `mod_command`: the mod row is one, and running it counts. */
static int mod_command, mod_runs;
int xpp_menu_row_is_action(unsigned int key)
{
    return mod_command && (key == MOD_KEY || key == PAGE_COMMAND_KEY);
}
int xpp_menu_run_action_row(unsigned int key)
{
    if (!xpp_menu_row_is_action(key)) return 0;
    ++mod_runs;
    return 1;
}

/* stock-settings' bound settings, while `bound`: IMAGE SIZE (0x2d5) applies through them. */
static int bound;
static struct FM_StockSettings *const body = (struct FM_StockSettings *)&bound;
bool FM_StockSettingsXp4ApplyRef(unsigned int property, struct FM_SettingRef *ref)
{
    if (!bound || property != 0x2d5) return false;
    memset(ref, 0, sizeof *ref);
    return true;
}
struct FM_StockSettings *FM_StockSettingsBody(void) { return body; }
enum FM_SettingReadResult FM_StockSettingsRead(const struct FM_StockSettings *settings, struct FM_SettingRef ref,
                                               enum FM_SettingReadContext mode, struct FM_SettingRead *out)
{
    (void)settings, (void)ref, (void)mode;
    memset(out, 0, sizeof *out);
    out->revision = 3;
    return FM_SETTING_READ_OK;
}
struct FM_SettingRequest FM_StockSettingsApply(struct FM_StockSettings *settings, struct FM_SettingRef ref,
                                               struct FM_SettingSelection selection)
{
    (void)settings, (void)ref;
    note("settings %u r%u;", (unsigned int)selection.key, (unsigned int)selection.revision);
    size_held = selection.key;
    return (struct FM_SettingRequest){FM_SETTING_ACCEPTED, FM_SETTING_REASON_NONE, 9};
}
bool FM_StockSettingsOutcome(const struct FM_StockSettings *settings, FM_SettingToken token,
                             struct FM_SettingOutcome *out)
{
    (void)settings;
    memset(out, 0, sizeof *out);
    out->completion = token == 9 ? FM_SETTING_COMMITTED : FM_SETTING_FAILED;
    return true;
}

int xpp_menu_stock_apply(unsigned int *args)
{
    note("hook %x %u;", args[0], args[1]);
    if (track_extra && mod_takes && args[0] == 0x2d5) extra_held = args[1];
    return mod_takes;
}
void ui_exe_record(unsigned int command, unsigned int a, unsigned int b, unsigned int c, unsigned int d)
{
    note("record %u %u %u %u %u;", command, a, b, c, d);
}
void ui_setp_publish_after_apply(void)
{
    note("publish;");
}
int rec_setparam_blocked(void)
{
    note("blocked?;");
    return blocked;
}
int rec_setparam(void)
{
    note("rec;");
    return 0;
}

/* The body's text reader: "T" and the resource id in hex, a tab's title "H" and the id; 0x600 to
 * 0x6ff read as the numbers -128 to 127 the low byte holds, as stock's string pointers to a scale's
 * steps (" 0", "+2"). */
int FM_StockMenu_xp4ResourceText(uint32_t resource, enum FM_StockMenuXp4TextRole role, char *out,
                                 unsigned int capacity)
{
    if (resource >= 0x600 && resource <= 0x6ff) snprintf(out, capacity, "%+d", (int)(signed char)(resource & 0xff));
    else snprintf(out, capacity, "%c%x", role == FM_STOCK_MENU_TEXT_TITLE ? 'H' : 'T', (unsigned int)resource);
    if (resource == 0x600) snprintf(out, capacity, " 0");
    return 1;
}

/* The body names FILMS' first option itself, as the X-T3 names a custom setting's slot. */
int FM_StockMenu_xp4OptionText(unsigned int property, unsigned int key, char *out, unsigned int capacity)
{
    if (property != 0x2fc || key != 0) return 0;
    snprintf(out, capacity, "NAMED");
    return 1;
}

/* The pass that reads the menu, 0 for none, as the toolkit numbers its own. */
static uint32_t reading_pass;
uint32_t FM_StockMenu_xp4ReadingPass(void) { return reading_pass; }

void FM_StockMenu_boot(void);

static int failures;
#define CHECK(condition) \
    do { if (!(condition)) { printf("%s:%d: %s\n", __FILE__, __LINE__, #condition); ++failures; } } while (0)

static struct FM_MenuNode node(FM_MenuId id)
{
    struct FM_MenuNode out;
    CHECK(FM_MenuBody_getNode(id, &out) == FM_Result_DONE);
    return out;
}
static FM_MenuId child(FM_MenuId parent, int index)
{
    return FM_MenuBody_getChildId(parent, index);
}
static FM_MenuId page(unsigned int id)
{
    return FM_Id_make((uint16_t)(FM_ID_STOCK_MENU_FIRST + id), 0);
}
static FM_MenuId row(unsigned int id, unsigned int raw)
{
    return FM_Id_make((uint16_t)(FM_ID_STOCK_MENU_FIRST + id), (uint16_t)(raw + 1));
}
static int refused(FM_MenuId id)
{
    struct FM_MenuNode out;
    return FM_MenuBody_getNode(id, &out) == FM_Result_REJECTED;
}
static struct FM_Action action(FM_ActionId id)
{
    struct FM_Action out;
    memset(&out, 0x5a, sizeof out);
    CHECK(FM_Action_get(id, &out) == FM_Result_DONE);
    return out;
}
static struct FM_ActionOption option(FM_ActionId id, int index)
{
    struct FM_ActionOption out;
    memset(&out, 0x5a, sizeof out);
    CHECK(FM_Action_getOption(id, index, &out) == FM_Result_DONE);
    return out;
}
/* Option `index` can be chosen: 1, 0, or -1 without one. */
static int can_choose(FM_ActionId id, int index)
{
    struct FM_ActionOption out;
    return FM_Action_getOption(id, index, &out) == FM_Result_DONE ? out.allowed : -1;
}
static int no_action(FM_ActionId id)
{
    struct FM_Action out;
    return FM_Action_get(id, &out) == FM_Result_REJECTED;
}

int main(void)
{
    const FM_MenuId setup = FM_Menu_placeId(FM_STOCK_MENU_PLACE_SETUP);
    const FM_MenuId power = FM_Menu_placeId(FM_STOCK_MENU_PLACE_POWER_MANAGEMENT);
    const FM_MenuId slots = FM_Menu_placeId(FM_STOCK_MENU_PLACE_EDIT_CUSTOM_SETTING);
    const FM_MenuId size = FM_Menu_placeId(FM_STOCK_MENU_PLACE_IMAGE_SIZE);
    const FM_MenuId shutter = FM_Menu_placeId(FM_STOCK_MENU_PLACE_SHUTTER_TYPE);
    const FM_MenuId color = FM_Menu_placeId(FM_STOCK_MENU_PLACE_COLOR);
    struct FM_MenuNode out;
    FM_MenuId root;
    CHECK(FM_Menu_getRootId() == FM_MENU_NONE);
    FM_StockMenu_boot();
    root = FM_Menu_getRootId();
    CHECK(root != FM_MENU_NONE && root == FM_MenuBody_getRootId());

    /* The root lists the tabs of both tab tables, the REC one's first; the tabs off the
     * current mode are hidden, and the tab tables are not nodes. */
    CHECK(node(root).child_count == 5);
    CHECK(child(root, 0) == page(IQ) && child(root, 1) == setup && child(root, 2) == page(MY_MENU));
    CHECK(child(root, 3) == page(PLAYBACK) && child(root, 4) == page(PLAY_SETUP) && child(root, 5) == FM_MENU_NONE);
    CHECK(node(page(IQ)).status == FM_MenuStatus_ENABLED && node(page(PLAYBACK)).status == FM_MenuStatus_HIDDEN);
    CHECK(node(page(PLAY_SETUP)).status == FM_MenuStatus_HIDDEN);
    check_mode = FM_STOCK_MENU_MODE_SETUP_PLAY;
    CHECK(node(page(IQ)).status == FM_MenuStatus_HIDDEN && node(setup).status == FM_MenuStatus_HIDDEN);
    CHECK(node(page(PLAYBACK)).status == FM_MenuStatus_ENABLED);
    check_mode = FM_STOCK_MENU_MODE_REC;
    CHECK(refused(page(REC_TABS)) && refused(page(PLAY_TABS)) && refused(row(REC_TABS, 0)));
    {
        /* The grouped sections: the named rows in their order, then the rest of the tab in stock's
         * (the left-out row and the mod row among them); no more than the capacity is written. */
        const char *title = 0;
        FM_MenuId section_page = FM_MENU_NONE, listed[8] = {0};
        CHECK(FM_StockMenu_xp4Section(0, &title, &section_page, listed, 8) == 2);
        CHECK(!strcmp(title, "FIRST") && section_page == page(IQ));
        CHECK(listed[0] == row(IQ, 2) && listed[1] == size);
        CHECK(FM_StockMenu_xp4Section(1, &title, &section_page, listed, 8) == 8 && !strcmp(title, "REST"));
        CHECK(listed[0] == power && listed[1] == row(IQ, 3) && listed[2] == row(IQ, 4) && listed[3] == row(IQ, 5));
        CHECK(listed[4] == slots && listed[5] == shutter && listed[6] == row(IQ, 8) && listed[7] == row(IQ, 9));
        listed[3] = FM_MENU_NONE;
        CHECK(FM_StockMenu_xp4Section(1, &title, &section_page, listed, 3) == 8 && listed[3] == FM_MENU_NONE);
        CHECK(FM_StockMenu_xp4Section(2, &title, &section_page, listed, 8) == 0);
        CHECK(!strcmp(title, "GONE") && section_page == FM_MENU_NONE);
        CHECK(FM_StockMenu_xp4Section(3, &title, &section_page, listed, 8) == -1);
        /* A mod's row right behind a named row is listed there, and not once more among the rest. */
        iq_rows[3].key = MOD_KEY;
        CHECK(FM_StockMenu_xp4Section(0, &title, &section_page, listed, 8) == 3);
        CHECK(listed[0] == row(IQ, 2) && listed[1] == row(IQ, 3) && listed[2] == size);
        CHECK(FM_StockMenu_xp4Section(1, &title, &section_page, listed, 8) == 7);
        CHECK(listed[0] == power && listed[1] == row(IQ, 4) && listed[2] == row(IQ, 5));
        iq_rows[3].key = 4;
    }
    {
        unsigned int index = 9;
        CHECK(FM_StockMenu_xp4TabPlace(setup, &index) == 0 && index == 1);
        CHECK(FM_StockMenu_xp4TabPlace(page(PLAY_SETUP), &index) == 1 && index == 1);
        CHECK(FM_StockMenu_xp4TabPlace(power, &index) == -1 && FM_StockMenu_xp4TabPlace(root, &index) == -1);
    }

    /* Tabs are pages titled by word 0 of their rows' records; a tab answering 3 stays shown,
     * one answering 2 is hidden. SET UP is an anchor's page. Their parent is the root. */
    out = node(page(IQ));
    CHECK(out.kind == FM_MenuKind_PAGE && out.child_count == 10 && out.label.resource == 0x100);
    /* The body's text beside the id, read as a tab's title; any other label is a caption. */
    CHECK(!strcmp(out.label.utf8, "H100"));
    CHECK(!strcmp(node(power).label.utf8, "T200") && !strcmp(node(size).label.utf8, "T201"));
    CHECK(node(setup).kind == FM_MenuKind_PAGE && node(setup).status == FM_MenuStatus_ENABLED);
    CHECK(node(page(MY_MENU)).status == FM_MenuStatus_HIDDEN);
    CHECK(FM_MenuBody_getParentId(page(IQ)) == root && FM_MenuBody_getParentId(setup) == root);
    CHECK(FM_MenuBody_getParentId(page(PLAYBACK)) == root);

    /* I.Q.'s rows. POWER, a page-kind table with a setting, is a page, and an anchor's. */
    CHECK(child(page(IQ), 0) == power);
    out = node(power);
    CHECK(out.kind == FM_MenuKind_PAGE && out.child_count == 1 && out.label.resource == 0x200);
    CHECK(FM_MenuBody_getParentId(power) == page(IQ));
    out = node(child(page(IQ), 1));
    CHECK(out.id == size && out.kind == FM_MenuKind_VALUE && out.action == size && out.label.resource == 0x201);
    CHECK(FM_MenuBody_getParentId(size) == page(IQ));
    out = node(child(page(IQ), 2));
    CHECK(out.kind == FM_MenuKind_COMMAND && out.action == row(IQ, 2));
    out = node(child(page(IQ), 3));
    CHECK(out.id == row(IQ, 3) && out.kind == FM_MenuKind_LINK && out.target == power);
    CHECK(node(child(page(IQ), 4)).status == FM_MenuStatus_HIDDEN);
    CHECK(node(child(page(IQ), 5)).status == FM_MenuStatus_ENABLED);
    CHECK(child(page(IQ), 10) == FM_MENU_NONE && child(page(IQ), -1) == FM_MENU_NONE);
    CHECK(FM_MenuBody_getParentId(row(IQ, 2)) == page(IQ));

    /* A table whose rows open pages of settings is a page; a page-kind table of plain values
     * and ISO AUTO's picker are values. */
    CHECK(child(page(IQ), 6) == slots && node(slots).kind == FM_MenuKind_PAGE);
    CHECK(child(slots, 0) == page(SLOT) && node(page(SLOT)).kind == FM_MenuKind_PAGE);
    /* A page whose rows have no caption is one stock draws itself; one with captions, or a tab, is not. */
    CHECK(FM_StockMenu_xp4Uncaptioned(page(SLOT)) && !FM_StockMenu_xp4Uncaptioned(power));
    CHECK(!FM_StockMenu_xp4Uncaptioned(page(IQ)) && !FM_StockMenu_xp4Uncaptioned(child(page(SLOT), 0)));
    CHECK(FM_MenuBody_getParentId(page(SLOT)) == slots);
    CHECK(child(page(IQ), 7) == shutter && node(shutter).kind == FM_MenuKind_VALUE);
    CHECK(node(child(page(IQ), 8)).kind == FM_MenuKind_VALUE);

    /* A row anchor below a page. */
    CHECK(child(power, 0) == color && node(color).kind == FM_MenuKind_VALUE && node(color).action == color);
    CHECK(FM_MenuBody_getParentId(color) == power);

    /* SET UP: POWER sits in I.Q., so here it is a link; a dimmed row. */
    out = node(child(setup, 0));
    CHECK(out.kind == FM_MenuKind_LINK && out.target == power);
    CHECK(node(child(setup, 1)).status == FM_MenuStatus_DISABLED);

    /* Ids no row or table answers to: the table ids of anchored nodes, anchors whose keys lead
     * nowhere or to the other sort of node, and unmapped ones. */
    CHECK(refused(page(SETUP)) && refused(page(POWER)) && refused(page(SLOTS)));
    {   /* A row the build wrote for a declared page is found on its tab alone, and a mod's own row never. */
        const FM_MenuId tree = FM_Id_make(FM_ID_MOD_FIRST, 0);
        CHECK(FM_ModMenu_bodyRow(page(IQ), tree) == -1);
        declared = tree;
        CHECK(FM_ModMenu_bodyRow(page(IQ), tree) == 5);
        CHECK(FM_ModMenu_bodyRow(page(IQ), FM_Id_make(FM_ID_MOD_FIRST + 1, 0)) == -1);
        CHECK(FM_ModMenu_bodyRow(page(SETUP), tree) == -1 && FM_ModMenu_bodyRow(row(IQ, 5), tree) == -1);
        declared = FM_MENU_NONE;
    }
    CHECK(refused(row(IQ, 1)) && refused(row(IQ, 7)) && refused(row(POWER, 0)));
    CHECK(refused(FM_Menu_placeId(FM_STOCK_MENU_PLACE_SAVE_DATA)));     /* its row opens a value */
    CHECK(refused(FM_Menu_placeId(FM_STOCK_MENU_PLACE_HIGHLIGHT_TONE))); /* its row opens a page */
    CHECK(refused(FM_Menu_placeId(FM_STOCK_MENU_PLACE_SELF_TIMER)));     /* no row has its key */
    CHECK(refused(FM_Menu_placeId(FM_STOCK_MENU_PLACE_ISO)));            /* not mapped */
    CHECK(refused(FM_Id_make((uint16_t)FM_ID_ANCHOR_FIRST, 1)));
    CHECK(refused(page(TABLES + 5)) && refused(row(IQ, 10)));
    CHECK(refused(row(IQ, 0))); /* that row is POWER's page */

    /* The way stock's menu reaches a node, outermost first; the property a row's options hold. */
    {
        const struct menu_table *way[4];
        unsigned int keys[4];
        CHECK(FM_StockMenu_xp4Route(color, way, keys, 4) == 3);
        CHECK(way[0] == &tables[REC_TABS] && keys[0] == 0xea && way[1] == &tables[IQ] && keys[1] == 1);
        CHECK(way[2] == &tables[POWER] && keys[2] == 1);
        CHECK(FM_StockMenu_xp4Route(child(setup, 1), way, keys, 4) == 2);
        CHECK(way[0] == &tables[REC_TABS] && keys[0] == 0xf0 && way[1] == &tables[SETUP] && keys[1] == DIMMED_KEY);
        CHECK(FM_StockMenu_xp4Route(page(ISO_PAGE), way, keys, 4) == 3 && way[2] == &tables[ISO_AUTO] && keys[2] == 1);
        CHECK(FM_StockMenu_xp4Route(color, way, keys, 2) == 0 && FM_StockMenu_xp4Route(root, way, keys, 4) == 0);
        CHECK(FM_StockMenu_xp4OptionProperty(child(setup, 4)) == 0x240 && FM_StockMenu_xp4OptionProperty(size) == 0x2d5);
        CHECK(FM_StockMenu_xp4OptionProperty(row(IQ, 2)) == 0 && FM_StockMenu_xp4OptionProperty(power) == 0);
    }
    CHECK(FM_MenuBody_getParentId(root) == FM_MENU_NONE);

    CHECK(FM_Menu_checkRegistered() == FM_MenuConformance_OK);
    check_mode = FM_STOCK_MENU_MODE_PLAY;
    CHECK(FM_Menu_checkRegistered() == FM_MenuConformance_OK);
    check_mode = FM_STOCK_MENU_MODE_REC;

    /* Actions, through the registry: boot registered the provider for both numbers. */
    {
        const FM_ActionId films = row(IQ, 9), grouped = FM_STOCK_ACTION_NESTED_KEY(16, 1);
        struct FM_Action got;
        struct FM_ActionOption opt;

        got = action(size);
        CHECK(got.kind == FM_ActionKind_CHOICE && got.enabled && !got.busy && got.count == 2);
        CHECK(got.current == 1 && got.label.resource == 0x201);
        opt = option(size, 0);
        CHECK(opt.key == 0 && opt.caption.resource == 0x300 && opt.description.resource == 0x400);
        CHECK(!strcmp(opt.caption.utf8, "T300") && !strcmp(action(size).label.utf8, "T201"));
        CHECK(opt.artwork.kind == FM_IconKind_ARTWORK && opt.artwork.value == 0x500 && !opt.allowed);
        CHECK(!opt.opens && !opt.name);
        opt = option(size, 1); /* a value with only a description is named by its row word */
        CHECK(opt.key == 1 && opt.caption.resource == 0x211 && !strcmp(opt.caption.utf8, "T211"));
        CHECK(opt.description.resource == 0x401 && opt.artwork.kind == FM_IconKind_NONE && opt.allowed);
        CHECK(FM_Action_getOption(size, 2, &opt) == FM_Result_REJECTED);
        CHECK(option(size, -1).key == 1 && FM_Action_getOption(size, -3, &opt) == FM_Result_REJECTED);

        /* Options returning 3 (hidden) are left out; options returning 2 (disabled) stay counted
         * and not allowed. */
        hidden_opt_active = 1;
        hidden_opt_property = 0x2d5;
        hidden_opt_item = 1;
        FM_Menu_advanceRevision();
        got = action(size);
        CHECK(got.count == 1 && got.current == FM_ACTION_NONE);
        opt = option(size, 0);
        CHECK(opt.key == 0 && !opt.allowed);
        CHECK(FM_Action_getOption(size, 1, &opt) == FM_Result_REJECTED);
        CHECK(FM_Action_optionIndex(size, 1) == -1);
        CHECK(FM_Action_apply(size, 1) == FM_Result_REJECTED &&
              FM_StockMenu_xp4ApplyRecord.stage == FM_STOCK_APPLY_NOT_OFFERED);
        hidden_opt_property = 0x2fd;
        hidden_opt_item = 1;
        FM_Menu_advanceRevision();
        CHECK(action(films).count == 3);
        CHECK(option(films, 0).key == 0 && option(films, 1).key == FM_STOCK_ACTION_NESTED_KEY(16, 0) &&
              !option(films, 1).allowed && option(films, 2).key == 5);
        CHECK(FM_Action_getOption(films, 3, &opt) == FM_Result_REJECTED);
        CHECK(FM_Action_apply(films, grouped) == FM_Result_REJECTED &&
              FM_StockMenu_xp4ApplyRecord.stage == FM_STOCK_APPLY_NOT_OFFERED);
        hidden_opt_property = 0x2fc;
        hidden_opt_item = 16;
        FM_Menu_advanceRevision();
        CHECK(action(films).count == 2);
        CHECK(option(films, 0).key == 0 && option(films, 1).key == 5);
        CHECK(FM_Action_getOption(films, 2, &opt) == FM_Result_REJECTED);
        hidden_opt_active = 0;
        FM_Menu_advanceRevision();

        /* A group without a caption stands for its rows. */
        got = action(films);
        CHECK(got.kind == FM_ActionKind_CHOICE && got.count == 4 && got.current == grouped);
        CHECK(option(films, 0).key == 0 && option(films, 0).caption.resource == 0x320);
        CHECK(!strcmp(option(films, 0).caption.utf8, "NAMED")); /* named by the body */
        CHECK(!strcmp(option(films, 1).caption.utf8, "T310"));  /* its record's caption */
        opt = option(films, 1);
        CHECK(opt.key == FM_STOCK_ACTION_NESTED_KEY(16, 0) && opt.caption.resource == 0x310 && !opt.allowed);
        opt = option(films, 2);
        CHECK(opt.key == grouped && opt.caption.resource == 0x311 && opt.allowed);
        /* An icon caption draws the option: its artwork, with no caption. */
        opt = option(films, 3);
        CHECK(opt.key == 5 && !opt.caption.resource && !opt.caption.utf8[0]);
        CHECK(opt.artwork.kind == FM_IconKind_ARTWORK && opt.artwork.value == 0xff000322);
        film = 5;
        CHECK(action(films).current == 5);
        /* The row draws the held option's badge (word 1), grouped or not; a text word 1 is no badge. */
        CHECK(node(films).value_icon.kind == FM_IconKind_ARTWORK && node(films).value_icon.value == 0xff000321);
        film = 16, acros = 7;
        CHECK(action(films).current == FM_ACTION_NONE); /* stock holds no row of the group */
        CHECK(node(films).value_icon.kind == FM_IconKind_NONE);
        acros = 1;
        CHECK(node(films).value_icon.kind == FM_IconKind_ARTWORK && node(films).value_icon.value == 0xff000312);
        /* A group's row without a badge of its own draws its group's badge and icon. */
        acros = 0;
        CHECK(node(films).value_icon.kind == FM_IconKind_ARTWORK && node(films).value_icon.value == 0xff000311);
        CHECK(option(films, 1).artwork.kind == FM_IconKind_ARTWORK && option(films, 1).artwork.value == 0xff000411);
        acros = 1;
        CHECK(node(size).value_icon.kind == FM_IconKind_NONE);
        CHECK(FM_StockMenu_xp4HeldBadge(films) == 0xff000312 &&
              FM_StockMenu_xp4HeldBadgeRow(&tables[IQ], 9) == 0xff000312);
        CHECK(FM_StockMenu_xp4HeldBadge(size) == 0 && FM_StockMenu_xp4HeldBadgeRow(&tables[IQ], 1) == 0);
        CHECK(FM_StockMenu_xp4HasAction(size) && FM_StockMenu_xp4HasAction(films) &&
              !FM_StockMenu_xp4HasAction(child(setup, 2)) && !FM_StockMenu_xp4HasAction(child(setup, 4)));
        film = 1; /* as X-T3 5.11's FILM SIMULATION, the setting reads the chosen row's flat key */
        CHECK(action(films).current == grouped);
        film = 16;
        CHECK(FM_Action_optionIndex(films, grouped) == 2);
        /* Reading on from the last option read, or out of order, finds the same options. */
        for (int pass = 0; pass < 2; ++pass)
            for (int at = 0; at < 4; ++at) {
                const int index = pass ? 3 - at : at;
                const uint32_t keys[4] = {0, FM_STOCK_ACTION_NESTED_KEY(16, 0), grouped, 5};
                CHECK(option(films, index).key == keys[index]);
            }
        CHECK(FM_Action_getOption(films, 4, &opt) == FM_Result_REJECTED && option(films, 3).key == 5);

        /* A held value no option has; ISO AUTO's picker lists its own rows. */
        CHECK(action(shutter).current == FM_ACTION_NONE && action(shutter).count == 2);
        got = action(row(IQ, 8));
        CHECK(got.count == 1 && got.current == 1 && option(row(IQ, 8), 0).key == 1);

        /* Its option opens the page of its settings, whose parent page lists ISO AUTO; an
         * option that opens no page opens nothing. */
        CHECK(option(row(IQ, 8), 0).opens == page(ISO_PAGE) && !option(shutter, 0).opens);
        out = node(page(ISO_PAGE));
        CHECK(out.kind == FM_MenuKind_PAGE && out.child_count == 1 && out.label.resource == 0x210);
        CHECK(FM_MenuBody_getParentId(page(ISO_PAGE)) == page(IQ));

        /* Toggles: two options of a captured ON/OFF property; one option is not a toggle. */
        CHECK(action(shutter).kind == FM_ActionKind_TOGGLE && action(size).kind == FM_ActionKind_CHOICE);
        CHECK(action(row(IQ, 8)).kind == FM_ActionKind_CHOICE);

        /* Commands: no options; a left-out one is not enabled. */
        got = action(row(IQ, 2));
        CHECK(got.kind == FM_ActionKind_COMMAND && got.count == 0 && got.current == FM_ACTION_NONE && got.enabled);
        CHECK(FM_Action_getOption(row(IQ, 2), 0, &opt) == FM_Result_REJECTED);
        CHECK(!action(row(IQ, 4)).enabled && !FM_Action_isEnabled(row(IQ, 4)) && FM_Action_isEnabled(size));
        CHECK(!action(child(setup, 1)).enabled); /* dimmed */

        /* No action: a mod row, a list stock draws, pages, links, and unknown ids. */
        CHECK(no_action(row(IQ, 5)) && no_action(child(setup, 2)));
        /* EDIT/SAVE QUICK MENU: a value whose slots each hold a function of their own. */
        CHECK(node(child(setup, 4)).kind == FM_MenuKind_VALUE && no_action(child(setup, 4)));
        CHECK(no_action(power) && no_action(page(IQ)) && no_action(row(IQ, 3)) && no_action(child(setup, 0)));
        CHECK(no_action(row(IQ, 1)) && no_action(FM_Menu_placeId(FM_STOCK_MENU_PLACE_ISO)) && no_action(page(TABLES + 5)));
        /* A mod's command row (lib/menu/xpp's action row) runs its .activate when applied; a stock command
         * does not. */
        mod_command = 1;
        CHECK(FM_StockMenu_xp4ModCommand(row(IQ, 5)) && !FM_StockMenu_xp4ModCommand(row(IQ, 2)));
        CHECK(node(row(IQ, 5)).kind == FM_MenuKind_COMMAND && action(row(IQ, 5)).kind == FM_ActionKind_COMMAND);
        CHECK(action(row(IQ, 5)).enabled && FM_Action_isEnabled(row(IQ, 5)));
        CHECK(FM_Action_apply(row(IQ, 5), 1) == FM_Result_REJECTED && mod_runs == 0);
        CHECK(FM_Action_apply(row(IQ, 5), FM_ACTION_NONE) == FM_Result_DONE && mod_runs == 1);
        CHECK(FM_Action_apply(row(IQ, 2), FM_ACTION_NONE) == FM_Result_REJECTED && mod_runs == 1);
        mod_command = 0;
        CHECK(!FM_StockMenu_xp4ModCommand(row(IQ, 5)) && no_action(row(IQ, 5)));
        /* A mod row that is no action row, holds no values and opens nothing is an info row; one that
         * activates a screen of its own is a command, for the body to give the view that draws it. */
        CHECK(node(row(IQ, 5)).kind == FM_MenuKind_INFO && !node(row(IQ, 5)).heading);
        activating = 1;
        CHECK(node(row(IQ, 5)).kind == FM_MenuKind_COMMAND && !FM_StockMenu_xp4ModCommand(row(IQ, 5)));
        activating = 0;

        /* A mod's value row (its child is lib/menu/xpp's option table of an entry): OFF and ON are a
         * toggle whose current option is the entry's value; choosing goes through the declaration,
         * and an option it does not allow is refused. A third value makes it a choice; a catalog
         * that turns pages has no action. */
        iq_rows[5].child = ENGINE_AT;
        CHECK(node(row(IQ, 5)).kind == FM_MenuKind_VALUE && !FM_StockMenu_xp4ModCommand(row(IQ, 5)));
        entry_held = 1;
        {
            const struct FM_Action held = action(row(IQ, 5));
            CHECK(held.kind == FM_ActionKind_TOGGLE && held.count == 2 && held.current == 1 && held.enabled);
        }
        CHECK(!strcmp(option(row(IQ, 5), 0).caption.utf8, "OFF") && option(row(IQ, 5), 1).key == 1 &&
              option(row(IQ, 5), 1).allowed && FM_Action_isEnabled(row(IQ, 5)));
        {
            /* An apply announces itself, so the rows show the value it chose; a refused one does not. */
            const unsigned int before = emitted;
            const FM_MenuRevision revision = FM_Menu_revision();
            CHECK(FM_Action_apply(row(IQ, 5), 0) == FM_Result_DONE && entry_chosen == 0 &&
                  action(row(IQ, 5)).current == 0);
            CHECK(emitted == before + 1 && FM_Menu_revision() != revision);
            CHECK(FM_Action_apply(row(IQ, 5), 2) == FM_Result_REJECTED && FM_Action_apply(row(IQ, 5),
                  FM_ACTION_NONE) == FM_Result_REJECTED && entry_chosen == 0 && emitted == before + 1);
        }
        entry_values = 3;
        CHECK(action(row(IQ, 5)).kind == FM_ActionKind_CHOICE && action(row(IQ, 5)).count == 3);
        CHECK(!strcmp(option(row(IQ, 5), 2).caption.utf8, "AUTO") && !option(row(IQ, 5), 2).allowed);
        CHECK(FM_Action_apply(row(IQ, 5), 2) == FM_Result_REJECTED && entry_chosen == 0);
        /* A catalog that turns pages is an action too: its page-turning option says so, and applying it is a
         * choice like any other (the declaration turns the page); the other options are ordinary. */
        catalog_turns = 1;
        CHECK(!no_action(row(IQ, 5)) && action(row(IQ, 5)).kind == FM_ActionKind_CHOICE);
        CHECK(option(row(IQ, 5), 0).keeps_open && !option(row(IQ, 5), 1).keeps_open && !option(row(IQ, 5), 2).keeps_open);
        entry_chosen = ~0u;
        CHECK(FM_Action_apply(row(IQ, 5), 0) == FM_Result_DONE && entry_chosen == 0);
        catalog_turns = 0;
        CHECK(!option(row(IQ, 5), 0).keeps_open);
        entry_values = 2;

        /* A mod that is off for now allows none of its values: its row is dimmed and takes no choice. */
        entry_off = 1;
        FM_Menu_advanceRevision();
        CHECK(node(row(IQ, 5)).status == FM_MenuStatus_DISABLED && !action(row(IQ, 5)).enabled &&
              !FM_Action_isEnabled(row(IQ, 5)) && !option(row(IQ, 5), 1).allowed);
        CHECK(FM_Action_apply(row(IQ, 5), 1) == FM_Result_REJECTED && entry_chosen == 0);
        entry_off = 0;
        FM_Menu_advanceRevision();
        CHECK(node(row(IQ, 5)).status == FM_MenuStatus_ENABLED && FM_Action_isEnabled(row(IQ, 5)));

        /* A value item that names what it holds shows that as the row's value. */
        CHECK(!node(row(IQ, 5)).value.resource);
        entry_names = 1;
        CHECK(node(row(IQ, 5)).value.resource == ENTRY_CAPTION && !strcmp(node(row(IQ, 5)).value.utf8, "T8f01"));
        entry_names = 0;

        /* The mod row's state is the engine's answer, as a stock row's is: dimmed, the row, its action
         * and its apply are off, and the options stay as the declaration lists them; left out, it is
         * hidden. */
        entry_chosen = ~0u;
        mod_state = 2;
        CHECK(node(row(IQ, 5)).status == FM_MenuStatus_DISABLED && !action(row(IQ, 5)).enabled &&
              !FM_Action_isEnabled(row(IQ, 5)) && option(row(IQ, 5), 1).allowed);
        CHECK(FM_Action_apply(row(IQ, 5), 1) == FM_Result_REJECTED && entry_chosen == ~0u);
        mod_state = 3;
        CHECK(node(row(IQ, 5)).status == FM_MenuStatus_HIDDEN);
        mod_state = 0;
        CHECK(node(row(IQ, 5)).status == FM_MenuStatus_ENABLED && FM_Action_apply(row(IQ, 5), 1) == FM_Result_DONE &&
              entry_chosen == 1);
        iq_rows[5].child = 0;

        /* A mod's command row follows the same answer. */
        mod_command = 1;
        mod_state = 2;
        CHECK(node(row(IQ, 5)).status == FM_MenuStatus_DISABLED && !action(row(IQ, 5)).enabled &&
              FM_Action_apply(row(IQ, 5), FM_ACTION_NONE) == FM_Result_REJECTED);
        mod_state = 0;
        mod_command = 0;

        /* The function buttons share one property: each row reads its own button, and the
         * byte stock's menu has open is left as it was. */
        menu_function_button = 7;
        CHECK(action(row(FN, 0)).current == 0 && action(row(FN, 1)).current == 1);
        CHECK(option(row(FN, 1), 1).allowed && menu_function_button == 7);
    }

    /* A body whose STILL/MOVIE lever changes the tabs: at MOVIE the root shows the movie table's tab first,
     * then SET UP and MY MENU of the REC table; the still tabs are hidden, and back at STILL only the movie
     * tab is. A body without such a table lists no movie tab at all. */
    {
        const FM_MenuId root = FM_MenuBody_getRootId();
        const int still = node(root).child_count;
        const struct menu_table *way[4];
        unsigned int place, keys[4];
        CHECK(FM_StockMenu_xp4TabInUse(page(IQ)));
        check_movie_tab = 0x5e;
        CHECK(node(root).child_count == still + 3 && child(root, 0) == page(MOVIE) && child(root, 3) == page(IQ));
        CHECK(node(page(MOVIE)).status == FM_MenuStatus_HIDDEN && node(page(IQ)).status == FM_MenuStatus_ENABLED &&
              node(setup).status == FM_MenuStatus_ENABLED);
        CHECK(!FM_StockMenu_xp4TabInUse(page(MOVIE)) && FM_StockMenu_xp4TabInUse(page(IQ)));
        input_record_mode = 0x2d;
        CHECK(node(page(MOVIE)).status == FM_MenuStatus_ENABLED && node(page(IQ)).status == FM_MenuStatus_HIDDEN &&
              node(setup).status == FM_MenuStatus_ENABLED && node(child(root, 1)).status == FM_MenuStatus_HIDDEN);
        CHECK(FM_StockMenu_xp4TabInUse(page(MOVIE)) && !FM_StockMenu_xp4TabInUse(page(IQ)));
        CHECK(FM_StockMenu_xp4TabPlace(page(MOVIE), &place) == 2 && place == 0 &&
              FM_MenuBody_getParentId(page(MOVIE)) == root);
        /* Stock's menu opens the movie table and its own SET UP header there. */
        CHECK(FM_StockMenu_xp4Route(child(setup, 1), way, keys, 4) == 2);
        CHECK(way[0] == &tables[MOVIE_TABS] && keys[0] == 0xf0 && way[1] == &movie_setup && keys[1] == DIMMED_KEY);
        CHECK(FM_StockMenu_xp4Route(setup, way, keys, 4) == 1 && way[0] == &tables[MOVIE_TABS] && keys[0] == 0xf0);
        CHECK(FM_StockMenu_xp4Route(child(page(MOVIE), 0), way, keys, 4) == 2);
        CHECK(way[0] == &tables[MOVIE_TABS] && keys[0] == 0xec && way[1] == &tables[MOVIE]);
        check_mode = FM_STOCK_MENU_MODE_PLAY;
        CHECK(node(page(MOVIE)).status == FM_MenuStatus_HIDDEN && node(page(IQ)).status == FM_MenuStatus_HIDDEN &&
              node(page(PLAYBACK)).status == FM_MenuStatus_ENABLED);
        check_mode = FM_STOCK_MENU_MODE_REC, input_record_mode = 0x21, check_movie_tab = 0;
        CHECK(node(root).child_count == still);
    }

    /* The engine's pages (xpp_menu_property.h) are pages like stock's: page 0 is I.Q.'s row 5, its row
     * 3 opens page 1 and its row 4 page 2 through a caption copy. Each has a number of its own, below
     * the root's, and its rows are the number and their place. */
    {
        const unsigned int first = FM_ID_STOCK_MENU_LAST - 1 - 4;
        const FM_MenuId home = FM_Id_make((uint16_t)first, 0), nested = FM_Id_make((uint16_t)(first + 1), 0);
        const FM_MenuId captioned = FM_Id_make((uint16_t)(first + 2), 0);
        const FM_MenuId value = FM_Id_make((uint16_t)first, 1), command = FM_Id_make((uint16_t)first, 2);
        const FM_MenuId nested_value = FM_Id_make((uint16_t)(first + 1), 1);
        const struct menu_table *way[4];
        unsigned int keys[4];

        iq_rows[5].child = PAGE_ADDRESS(0);
        CHECK(child(page(IQ), 5) == home && node(home).id == home);
        out = node(home);
        CHECK(out.kind == FM_MenuKind_PAGE && out.child_count == 5 && out.status == FM_MenuStatus_ENABLED);
        CHECK(out.label.resource == 0x205); /* the caption of the row that opens it: word 1 of I.Q.'s record */
        CHECK(FM_MenuBody_getParentId(home) == page(IQ));
        CHECK(child(home, 0) == value && child(home, 1) == command && child(home, 3) == nested &&
              child(home, 4) == captioned && child(home, 5) == FM_MENU_NONE);

        /* A row of the page reads word 2 of its record (word 1 holds a stock caption); a page it opens
         * is named by the row that opens it, also through a caption copy. */
        mod_command = 1;
        out = node(value);
        CHECK(out.kind == FM_MenuKind_VALUE && out.action == value && out.label.resource == ENGINE_LABEL);
        CHECK(node(command).kind == FM_MenuKind_COMMAND && node(command).label.resource == ENGINE_LABEL + 1);
        CHECK(node(nested).kind == FM_MenuKind_PAGE && node(nested).child_count == 1 &&
              node(nested).label.resource == ENGINE_LABEL + 3);
        CHECK(node(captioned).kind == FM_MenuKind_PAGE && node(captioned).label.resource == ENGINE_LABEL + 4);
        CHECK(FM_MenuBody_getParentId(value) == home && FM_MenuBody_getParentId(command) == home);
        CHECK(FM_MenuBody_getParentId(nested) == home && FM_MenuBody_getParentId(captioned) == home);
        CHECK(child(nested, 0) == nested_value && FM_MenuBody_getParentId(nested_value) == nested);
        CHECK(node(nested_value).kind == FM_MenuKind_VALUE && node(nested_value).label.resource == ENGINE_LABEL + 5);

        /* A row that holds no value, runs nothing and opens nothing is an info row, never a hand-off
         * to stock's menu; a heading says so. A row that shows its page's value carries that caption. */
        out = node(FM_Id_make((uint16_t)first, 3));
        CHECK(out.kind == FM_MenuKind_INFO && out.heading && out.action == FM_ACTION_NONE &&
              out.label.resource == ENGINE_LABEL + 2);
        CHECK(node(captioned).value.resource == PAGE_CAPTION && !strcmp(node(captioned).value.utf8, "T8002"));
        CHECK(!node(nested).value.resource && !node(value).heading);
        CHECK(no_action(FM_Id_make((uint16_t)first, 3)));

        {   /* A declared page lists what stock's page does where a mod wrote a row there itself, and never
             * the places of a computed list. */
            const FM_MenuId tree = FM_Id_make(FM_ID_MOD_FIRST, 0);
            CHECK(FM_ModMenu_bodyPage(tree) == FM_MENU_NONE);
            declared = tree;
            CHECK(FM_ModMenu_bodyRow(page(IQ), tree) == 5 && FM_ModMenu_bodyPage(tree) == FM_MENU_NONE);
            first_row_own = 1;
            CHECK(FM_ModMenu_bodyPage(tree) == home && FM_ModMenu_bodyPage(tree + 1) == FM_MENU_NONE);
            first_row_own = -1;
            CHECK(FM_ModMenu_bodyPage(tree) == FM_MENU_NONE);
            first_row_own = 0;
            declared = FM_MENU_NONE;
        }

        /* A value of the page lists its declaration's values and chooses through it; a command runs. */
        entry_chosen = ~0u;
        CHECK(action(value).kind == FM_ActionKind_TOGGLE && action(value).count == 2);
        CHECK(FM_Action_apply(value, 1) == FM_Result_DONE && entry_chosen == 1);
        CHECK(FM_Action_apply(nested_value, 0) == FM_Result_DONE && entry_chosen == 0);
        CHECK(FM_StockMenu_xp4ModCommand(command) && action(command).kind == FM_ActionKind_COMMAND);
        CHECK(FM_Action_apply(command, FM_ACTION_NONE) == FM_Result_DONE);
        mod_command = 0;

        /* Stock's menu cannot reach a row of one: no route, so no hand-off. Stock's own nodes still do. */
        CHECK(!FM_StockMenu_xp4Route(home, way, keys, 4) && !FM_StockMenu_xp4Route(value, way, keys, 4));
        CHECK(!FM_StockMenu_xp4Route(nested, way, keys, 4) && !FM_StockMenu_xp4Route(nested_value, way, keys, 4));
        CHECK(!FM_StockMenu_xp4Route(captioned, way, keys, 4));
        CHECK(FM_StockMenu_xp4Route(row(IQ, 2), way, keys, 4) == 2);

        /* Numbers no built page answers to: past the last page, past a page's rows, a page that lists no row
         * now (and the number it had stays refused), and the number just below the root's. */
        CHECK(refused(FM_Id_make((uint16_t)(first + 3), 0)) && refused(FM_Id_make((uint16_t)first, 6)));
        CHECK(refused(FM_Id_make((uint16_t)(FM_ID_STOCK_MENU_LAST - 1), 0)));
        page_built[1] = 0;
        CHECK(refused(nested) && refused(nested_value) && node(home).kind == FM_MenuKind_PAGE);
        page_built[1] = 1;
        {
            unsigned int raw = 9;
            CHECK(!refused(nested) && FM_StockMenu_xp4Row(nested_value, &raw) == &engine_pages[1] && raw == 0);
            CHECK(!FM_StockMenu_xp4Row(nested, &raw) && !FM_StockMenu_xp4Row(home, &raw));
        }

        /* Entering one of the engine's pages builds its rows again and announces it; a stock page, and a
         * rebuild stock's open menu refuses, announce nothing. A mod's own apply builds them again before it
         * announces; a refused apply, a stock apply and a preview do not. */
        {
            const unsigned int before = emitted, built = refreshes;
            const FM_MenuRevision revision = FM_Menu_revision();
            FM_MenuBody_enter(page(IQ));
            CHECK(refreshes == built && emitted == before && FM_Menu_revision() == revision);
            refresh_result = -1;
            FM_MenuBody_enter(home);
            CHECK(refreshes == built && emitted == before);
            refresh_result = 0;
            FM_MenuBody_enter(home);
            CHECK(refreshes == built + 1 && emitted == before + 1 && FM_Menu_revision() != revision);
            FM_MenuBody_leave(home);
            CHECK(refreshes == built + 1 && emitted == before + 1);
            FM_MenuBody_enter(nested_value); /* a row of the page: the page's number */
            CHECK(refreshes == built + 2 && emitted == before + 2);
            /* The rows moved: row ids are positions, so a reader rereads them by the new revision and
             * finds the new order; the declarations' names follow their rows. */
            reorder = 1;
            FM_MenuBody_enter(captioned);
            reorder = 0;
            CHECK(refreshes == built + 3 && emitted == before + 3);
            CHECK(!strcmp(FM_Menu_stockReference(child(home, 0)), "mod:page_command") &&
                  !strcmp(FM_Menu_stockReference(child(home, 1)), "mod:page_value"));
            reorder = 1;
            FM_MenuBody_enter(home);
            reorder = 0;
            CHECK(!strcmp(FM_Menu_stockReference(child(home, 0)), "mod:page_value") &&
                  !strcmp(FM_Menu_stockReference(child(home, 1)), "mod:page_command"));
        }
        {
            const unsigned int before = emitted, built = refreshes;
            CHECK(FM_Action_apply(value, 1) == FM_Result_DONE && refreshes == built + 1 && emitted == before + 1);
            CHECK(FM_Action_apply(value, 2) == FM_Result_REJECTED && refreshes == built + 1 && emitted == before + 1);
            mod_command = 1;
            CHECK(FM_Action_apply(command, FM_ACTION_NONE) == FM_Result_DONE && refreshes == built + 2 &&
                  emitted == before + 2);
            mod_command = 0;
            refresh_result = -1; /* stock's menu is open: no rebuild, the change is still announced */
            CHECK(FM_Action_apply(value, 0) == FM_Result_DONE && refreshes == built + 2 && emitted == before + 3);
            refresh_result = 0;
        }

        /* Rows that share a page are links with ids of their own, each showing its own value. Reading
         * them and the page opens nothing; following one opens the page for it. */
        {
            const FM_MenuId first_alias = child(home, 1), second_alias = child(home, 2);
            struct menu_row held[2] = {page0_rows[1], page0_rows[2]};
            unsigned int before;
            page0_rows[1].child = ALIAS_AT;
            page0_rows[2].child = ALIAS_AT + 1;
            alias_opener = 0;
            CHECK(child(home, 1) == first_alias && child(home, 2) == second_alias && first_alias != second_alias);
            CHECK(node(first_alias).kind == FM_MenuKind_LINK && node(first_alias).target == nested);
            CHECK(node(second_alias).kind == FM_MenuKind_LINK && node(second_alias).target == nested);
            CHECK(FM_MenuBody_getParentId(second_alias) == home && node(nested).kind == FM_MenuKind_PAGE);
            CHECK(FM_Menu_readRowNow(second_alias, &out) == FM_MenuRead_OK && out.id == nested &&
                  out.label.resource == ENGINE_LABEL + 2 && out.value.resource == ALIAS_CAPTION + 1);
            CHECK(!alias_opener);
            before = emitted;
            FM_MenuBody_enter(second_alias);
            CHECK(alias_opener == ALIAS_PROPERTY + 1 && emitted == before + 1);
            FM_MenuBody_enter(nested);
            CHECK(node(child(nested, 0)).kind == FM_MenuKind_VALUE && alias_opener == ALIAS_PROPERTY + 1);
            CHECK(FM_Action_apply(nested_value, 1) == FM_Result_DONE && chosen_for == ALIAS_PROPERTY + 1);
            FM_MenuBody_enter(first_alias);
            CHECK(alias_opener == ALIAS_PROPERTY);
            CHECK(FM_Menu_stockNamed(FM_Menu_stockReference(second_alias)) == second_alias);
            page0_rows[1] = held[0];
            page0_rows[2] = held[1];
        }

        /* MY MENU's names: a page or row of the engine is "mod:<identity>", a page named by the row that
         * opens it, and resolves to the node the tree lists, also after the page's rows change places.
         * A stock name never names one; a stock row keeps its own. */
        CHECK(!strcmp(FM_Menu_stockReference(value), "mod:page_value") && FM_Menu_stockPinnable(value));
        CHECK(!strcmp(FM_Menu_stockReference(command), "mod:page_command"));
        CHECK(!strcmp(FM_Menu_stockReference(home), "mod:iq_mod") && !strcmp(FM_Menu_stockReference(nested), "mod:nested_page"));
        CHECK(!strcmp(FM_Menu_stockReference(captioned), "mod:caption_page"));
        CHECK(!strcmp(FM_Menu_stockReference(nested_value), "mod:nested_value"));
        CHECK(FM_Menu_stockNamed("mod:page_value") == value && FM_Menu_stockNamed("mod:iq_mod") == home);
        CHECK(FM_Menu_stockNamed("mod:nested_page") == nested && FM_Menu_stockNamed("mod:caption_value") == FM_Id_make((uint16_t)(first + 2), 1));
        CHECK(FM_Menu_stockNamed("mod:nested_value") == nested_value);
        CHECK(FM_Menu_stockNamed("mod:") == FM_MENU_NONE && FM_Menu_stockNamed("mod:nope") == FM_MENU_NONE);
        CHECK(FM_Menu_stockNamed("mod:iq_mod2") == FM_MENU_NONE);
        CHECK(FM_Menu_stockNamed("stock:t10k32528") == FM_MENU_NONE); /* the old name of the row that opens page 0 */
        CHECK(FM_Menu_stockPinnable(FM_Id_make((uint16_t)first, 3)) &&
              !strcmp(FM_Menu_stockReference(FM_Id_make((uint16_t)first, 3)), "mod:page_heading"));
        CHECK(FM_Menu_stockNamed("mod:page_heading") == FM_Id_make((uint16_t)first, 3));
        {
            const struct menu_row first_row = page0_rows[0];
            page0_rows[0] = page0_rows[1];
            page0_rows[1] = first_row;
            CHECK(FM_Menu_stockNamed("mod:page_value") == FM_Id_make((uint16_t)first, 2));
            CHECK(!strcmp(FM_Menu_stockReference(FM_Id_make((uint16_t)first, 2)), "mod:page_value"));
            CHECK(FM_Menu_stockNamed("mod:page_command") == FM_Id_make((uint16_t)first, 1));
            page0_rows[1] = page0_rows[0];
            page0_rows[0] = first_row;
        }

        CHECK(FM_Menu_checkRegistered() == FM_MenuConformance_OK);
        iq_rows[5].child = 0;
    }

    /* Preview: a plain value has none, so only ending one is accepted. */
    CHECK(FM_Action_preview(size, FM_ACTION_NONE) == FM_Result_DONE);
    CHECK(FM_Action_preview(size, 1) == FM_Result_REJECTED);
    CHECK(!FM_StockMenu_xp4Live(size) && FM_StockMenu_xp4Live(row(IQ, 9)) && !FM_StockMenu_xp4Live(row(IQ, 2)));

    /* A scale of steps named by their row words (AF-C CUSTOM SETTING's) is a range of those numbers, not of
     * its keys: +4 is key 0. */
    {
        const FM_ActionId steps = child(setup, 7);
        CHECK(action(steps).kind == FM_ActionKind_RANGE && action(steps).count == 5);
        CHECK(option(steps, 0).key == 4 && !strcmp(option(steps, 0).caption.utf8, " 0"));
        CHECK(option(steps, 4).key == 0 && !strcmp(option(steps, 4).caption.utf8, "+4"));
    }
    /* A scale is a range listed from its lowest step, whatever order stock lists it in. */
    {
        const FM_ActionId scale = child(setup, 5);
        struct FM_Action got = action(scale);
        CHECK(got.kind == FM_ActionKind_RANGE && got.count == 5 && got.current == 1);
        CHECK(option(scale, 0).key == 4 && !strcmp(option(scale, 0).caption.utf8, "-2"));
        CHECK(option(scale, 1).key == 3 && option(scale, 2).key == 2 && !strcmp(option(scale, 2).caption.utf8, " 0"));
        CHECK(option(scale, 4).key == 0 && !strcmp(option(scale, 4).caption.utf8, "+2"));
        CHECK(FM_Action_optionIndex(scale, 1) == 3);
        /* A value with a caption that is not a number is no range, nor are two axes in a row. */
        CHECK(action(size).kind == FM_ActionKind_CHOICE);
        CHECK(action(child(setup, 6)).kind == FM_ActionKind_CHOICE && option(child(setup, 6), 0).key == 0);
        /* A caption in word 2 where word 1 is empty. */
        CHECK(node(child(setup, 6)).label.resource == 0x406 && action(child(setup, 6)).label.resource == 0x406);
        CHECK(FM_Action_preview(child(setup, 6), 0) == FM_Result_REJECTED);

        /* A range previews a step by applying it; ending the preview puts the held one back. */
        calls[0] = 0;
        {
            const unsigned int before = emitted;
            CHECK(FM_Action_preview(scale, 4) == FM_Result_DONE && scale_held == 4);
            CHECK(FM_Action_preview(scale, 3) == FM_Result_DONE && scale_held == 3 && emitted == before);
            /* Putting the held step back is a change the rows show. */
            CHECK(FM_Action_preview(scale, FM_ACTION_NONE) == FM_Result_DONE && scale_held == 1 &&
                  emitted == before + 1);
        }
        /* An apply keeps its step: a later end has nothing to put back. */
        CHECK(FM_Action_preview(scale, 0) == FM_Result_DONE && FM_Action_apply(scale, 0) == FM_Result_DONE);
        CHECK(FM_Action_preview(scale, FM_ACTION_NONE) == FM_Result_DONE && scale_held == 0);
        scale_held = 1;
    }

    /* Apply, recorded call by call. */
    {
        const FM_ActionId films = row(IQ, 9);
        calls[0] = 0;
        {
            /* A stock value's apply announces itself; a refused one, and a preview, do not. */
            const unsigned int before = emitted;
            const FM_MenuRevision revision = FM_Menu_revision();
            CHECK(FM_Action_apply(size, 1) == FM_Result_DONE);
            CHECK(emitted == before + 1 && FM_Menu_revision() != revision);
        }
        CHECK(!strcmp(calls, "dep3 2d5 1;setparam 2d5 1 f000 open1;hook 2d5 1;apply 2d5 1;"
                             "record 0 0 0 0 0;publish;"));
        CHECK(menu_open == 0);

        /* A grouped option: the group's own row first. Level 3 also publishes it. */
        film = 5, passing = 1u << 3, calls[0] = 0;
        CHECK(FM_Action_apply(films, FM_STOCK_ACTION_NESTED_KEY(16, 1)) == FM_Result_DONE);
        CHECK(!strcmp(calls, "dep3 2fd 1;dep3 2fc 16;blocked?;setparam 2fc 16 f000 open1;apply 2fc 16;setparam 2fd 1 f000 open1;"
                             "hook 2fd 1;apply 2fd 1;record 0 0 0 0 0;publish;rec;"));
        CHECK(film == 16 && acros == 1 && action(films).current == FM_STOCK_ACTION_NESTED_KEY(16, 1));
        blocked = 1, calls[0] = 0;
        CHECK(FM_Action_apply(films, 5) == FM_Result_REJECTED && film == 16 && acros == 1);
        CHECK(!strcmp(calls, "dep3 2fc 5;blocked?;"));
        blocked = 0, passing = 1u << 1, calls[0] = 0;

        /* A key a mod takes is not stored. */
        CHECK(FM_Action_apply(shutter, 0) == FM_Result_DONE);
        CHECK(!strcmp(calls, "dep3 b1 0;setparam b1 0 f000 open1;hook b1 0;apply b1 0;"
                             "record 0 0 0 0 0;publish;"));
        mod_takes = 1, size_held = 0, calls[0] = 0;
        CHECK(FM_Action_apply(size, 1) == FM_Result_DONE && size_held == 0);
        CHECK(!strcmp(calls, "dep3 2d5 1;setparam 2d5 1 f000 open1;hook 2d5 1;"
                             "record 0 0 0 0 0;publish;"));
        mod_takes = 0, size_held = 1;

        /* A mod's extra key stands on its like key in stock's checks and setparam, and is
         * applied and read back as itself; a native key of a bound setting goes through
         * stock-settings' apply. The record names how far each got. */
        liking = 1, calls[0] = 0;
        CHECK(FM_Action_apply(size, 1) == FM_Result_DONE);
        CHECK(!strcmp(calls, "dep3 2d5 5;setparam 2d5 5 f000 open1;hook 2d5 1;apply 2d5 1;"
                             "record 0 0 0 0 0;publish;"));
        CHECK(FM_StockMenu_xp4ApplyRecord.stage == FM_STOCK_APPLY_DONE && FM_StockMenu_xp4ApplyRecord.key == 1);
        /* The option a value holds is the extra key its mod's choice holds, though stock answers the
         * key underneath; a key no option lists leaves stock's answer. An extra key applied is read
         * back as itself, and the apply announces it. */
        size_held = 0, extra_held = 1;
        CHECK(action(size).current == 1);
        extra_held = 9;
        CHECK(action(size).current == 0);
        extra_held = 0, size_held = 1;
        CHECK(action(size).current == 1);
        size_held = 0, track_extra = 1, mod_takes = 1;
        {
            const unsigned int before = emitted;
            CHECK(action(size).current == 0);
            CHECK(FM_Action_apply(size, 1) == FM_Result_DONE && extra_held == 1 && emitted == before + 1);
            CHECK(action(size).current == 1 && size_held == 0);
            extra_held = 0;
            CHECK(action(size).current == 0);
        }
        track_extra = mod_takes = 0, size_held = 1, calls[0] = 0;
        liking = 0, bound = 1, size_held = 0, calls[0] = 0;
        CHECK(FM_Action_apply(size, 1) == FM_Result_DONE && size_held == 1);
        CHECK(!strcmp(calls, "settings 1 r3;"));
        bound = 0;
        CHECK(FM_Action_apply(size, 0) == FM_Result_REJECTED);
        CHECK(FM_StockMenu_xp4ApplyRecord.stage == FM_STOCK_APPLY_NOT_OFFERED);

        /* A button is applied with its row open, and the byte stays there. */
        menu_function_button = 7, calls[0] = 0;
        CHECK(FM_Action_apply(row(FN, 0), 1) == FM_Result_DONE);
        CHECK(buttons[2] == 1 && buttons[3] == 1 && menu_function_button == 2);

        /* The Fn buttons share one property as well: each row reads and applies its own button, whatever
         * button was pressed last, and stock's byte is as it was after either. */
        CHECK(FM_StockMenu_xp4HasAction(row(FN_LIST, 0)));
        CHECK(action(row(FN_LIST, 0)).current == 0 && action(row(FN_LIST, 1)).current == 1 && check_fn_index == 6);
        CHECK(FM_Action_apply(row(FN_LIST, 0), 1) == FM_Result_DONE && fn_held[0] == 1 && fn_held[1] == 1 &&
              !fn_held[6] && check_fn_index == 6 && applied_property == 0x2dc);

        /* ISO AUTO: a profile stock stores as another code reads back through stock's own list, in the
         * value and in the apply. */
        CHECK(FM_Action_apply(row(IQ, 8), 1) == FM_Result_DONE && iso_held == 7 && action(row(IQ, 8)).current == 1);
        iso_held = 1;

        /* A list only stock's menu runs is a value without an action, not a page; the one whose cursor row
         * is the setting shows the row held. */
        CHECK(node(row(MY_MENU, 2)).kind == FM_MenuKind_VALUE && !FM_StockMenu_xp4HasAction(row(MY_MENU, 2)) &&
              node(row(MY_MENU, 2)).value.resource == 0x311);
        choice_held = 0;
        CHECK(node(row(MY_MENU, 2)).value.resource == 0x310);
        CHECK(node(row(MY_MENU, 3)).kind == FM_MenuKind_VALUE && !FM_StockMenu_xp4HasAction(row(MY_MENU, 3)) &&
              !node(row(MY_MENU, 3)).value.resource && FM_Action_apply(row(MY_MENU, 3), 1) == FM_Result_REJECTED);
        CHECK(FM_StockMenu_xp4DisplayAdjustment(child(setup, 5)) && !FM_StockMenu_xp4DisplayAdjustment(size));
        CHECK(FM_StockMenu_xp4ShiftGrid(films)[0] == 0x45c && FM_StockMenu_xp4ShiftGrid(films)[1] == 0x47a &&
              !FM_StockMenu_xp4ShiftGrid(size));
        CHECK(FM_StockMenu_xp4QuickSlots(child(setup, 4)) &&
              FM_StockMenu_xp4BackRestores(row(FN, 0)) && !FM_StockMenu_xp4BackRestores(films));

        /* Refused, with no setparam: an option not offered, a key no option has, no key, a
         * dimmed row, a command, a row with no action, another UI mode. */
        calls[0] = 0, menu_function_button = 7;
        CHECK(FM_Action_apply(size, 0) == FM_Result_REJECTED);
        CHECK(FM_Action_apply(films, FM_STOCK_ACTION_NESTED_KEY(16, 0)) == FM_Result_REJECTED);
        CHECK(FM_Action_apply(size, 5) == FM_Result_REJECTED);
        CHECK(FM_Action_apply(size, FM_ACTION_NONE) == FM_Result_REJECTED);
        CHECK(FM_Action_apply(films, 16) == FM_Result_REJECTED); /* the group's own key */
        CHECK(FM_Action_apply(row(FN, 2), 1) == FM_Result_REJECTED && menu_function_button == 7);
        CHECK(FM_Action_apply(row(IQ, 2), FM_ACTION_NONE) == FM_Result_REJECTED);
        CHECK(FM_Action_apply(child(setup, 2), 0) == FM_Result_REJECTED);
        CHECK(FM_Action_apply(power, 0) == FM_Result_REJECTED);
        CHECK(FM_Action_apply(child(setup, 4), FM_STOCK_ACTION_NESTED_KEY(0, 1)) == FM_Result_REJECTED);
        CHECK(!calls[0]);
        check_mode = FM_STOCK_MENU_MODE_SETUP_REC;
        CHECK(FM_Action_apply(size, 1) == FM_Result_REJECTED && !calls[0]);
        check_mode = FM_STOCK_MENU_MODE_REC;

        /* A row no dependency level names is stored, as stock's executer stores it. */
        passing = 0;
        CHECK(FM_Action_apply(row(FN, 1), 0) == FM_Result_DONE && buttons[3] == 0);
        CHECK(!strncmp(calls, "dep3 25a 0;setparam 25a 0 ", 26));
        passing = 1u << 2;

        /* A live picker previews by applying, a grouped option too, and the end puts the held
         * option back; a preview of another value ends this one first. */
        film = 5, acros = 1, passing = 1u << 3;
        CHECK(FM_Action_preview(films, FM_STOCK_ACTION_NESTED_KEY(16, 1)) == FM_Result_DONE);
        CHECK(film == 16 && acros == 1);
        CHECK(FM_Action_preview(films, 0) == FM_Result_DONE && film == 0);
        CHECK(FM_Action_preview(films, FM_ACTION_NONE) == FM_Result_DONE && film == 5);
        CHECK(FM_Action_preview(films, 0) == FM_Result_DONE && film == 0);
        CHECK(FM_Action_preview(child(setup, 5), 4) == FM_Result_DONE && film == 5 && scale_held == 4);
        CHECK(FM_Action_preview(films, FM_ACTION_NONE) == FM_Result_DONE && scale_held == 4);
        CHECK(FM_Action_preview(child(setup, 5), FM_ACTION_NONE) == FM_Result_DONE && scale_held == 1);
        passing = 1u << 2;
    }

    /* What stock answers for an option is asked once a pass, whoever reads it and however often. Nothing of
     * it outlives the pass, the revision, an apply or the button's row that is open. */
    {
        const FM_MenuId films = row(IQ, 9);
        unsigned int before;
        FM_MenuRevision revision;
        hidden_opt_property = 0x2d5, hidden_opt_item = 1, hidden_opt_answer = 2, size_held = 0;
        CHECK(can_choose(size, 1) == 1);
        hidden_opt_active = 1;
        CHECK(can_choose(size, 1) == 0); /* outside a pass every read asks */
        hidden_opt_active = 0;
        CHECK(can_choose(size, 1) == 1);

        reading_pass = 1;
        CHECK(can_choose(size, 1) == 1 && can_choose(films, 3) == 1);
        before = asked;
        CHECK(can_choose(size, 1) == 1 && can_choose(size, 0) == 0 && can_choose(films, 0) == 1 &&
              can_choose(films, 1) == 0 && can_choose(films, 2) == 1 && can_choose(films, 3) == 1);
        CHECK(asked == before);
        hidden_opt_active = 1;
        CHECK(can_choose(size, 1) == 1); /* this pass has its answer */
        reading_pass = 2;
        CHECK(can_choose(size, 1) == 0 && asked > before);
        hidden_opt_active = 0;
        CHECK(can_choose(size, 1) == 0);
        FM_Menu_advanceRevision();
        CHECK(can_choose(size, 1) == 1);

        /* An option stock hides leaves the next pass's count, though no revision told of it. */
        revision = FM_Menu_revision();
        CHECK(action(size).count == 2);
        hidden_opt_active = 1, hidden_opt_answer = 3;
        reading_pass = 3;
        CHECK(action(size).count == 1 && can_choose(size, 1) == -1 && FM_Menu_revision() == revision);
        hidden_opt_active = 0;
        reading_pass = 4;
        CHECK(action(size).count == 2 && can_choose(size, 1) == 1 && FM_Menu_revision() == revision);

        /* A setting applied in the pass dims another's option at once, and so does a refused apply that
         * had asked. */
        linked = 1;
        reading_pass = 5;
        CHECK(can_choose(films, 3) == 1);
        CHECK(FM_Action_apply(size, 1) == FM_Result_DONE && size_held == 1 && can_choose(films, 3) == 0);
        size_held = 0;
        CHECK(can_choose(films, 3) == 0 && FM_Action_apply(films, 16) == FM_Result_REJECTED &&
              can_choose(films, 3) == 1);

        /* The same option under another button's open row is another question. */
        menu_function_button = 7;
        CHECK(can_choose(row(FN, 0), 1) == 1 && can_choose(row(FN, 1), 1) == 0 && can_choose(row(FN, 0), 1) == 1);
        CHECK(menu_function_button == 7);
        linked = 0;

        /* A row's state is asked once in a pass, and again in the next and after an apply. */
        hidden_opt_property = 0x2d5, hidden_opt_item = 1, hidden_opt_answer = 2, hidden_opt_active = 0;
        reading_pass = 6;
        CHECK(FM_StockMenu_xp4RowAnswer(0x2d5, 1) == 0);
        before = asked;
        hidden_opt_active = 1;
        CHECK(FM_StockMenu_xp4RowAnswer(0x2d5, 1) == 0 && asked == before);
        reading_pass = 7;
        CHECK(FM_StockMenu_xp4RowAnswer(0x2d5, 1) == 2 && asked == before + 1);
        hidden_opt_active = 0;
        FM_Menu_advanceRevision();
        CHECK(FM_StockMenu_xp4RowAnswer(0x2d5, 1) == 0);
        reading_pass = 0;
        before = asked;
        CHECK(FM_StockMenu_xp4RowAnswer(0x2d5, 1) == 0 && FM_StockMenu_xp4RowAnswer(0x2d5, 1) == 0 && asked == before + 2);

        /* A page that opens takes the answers of earlier passes and owes them; the check asks stock, and tells of
         * the tree only when one is another. After an apply every question is asked, until the menu opens again. */
        FM_StockMenu_xp4AnswersOpening();
        reading_pass = 8;
        CHECK(FM_StockMenu_xp4RowAnswer(0x2d5, 1) == 0 && !FM_StockMenu_xp4AnswersOwed());
        reading_pass = 9;
        before = asked;
        FM_StockMenu_xp4AnswersKept(1);
        CHECK(FM_StockMenu_xp4RowAnswer(0x2d5, 1) == 0 && asked == before && FM_StockMenu_xp4AnswersOwed());
        FM_StockMenu_xp4AnswersKept(0);
        reading_pass = 0;
        revision = FM_Menu_revision();
        CHECK(!FM_StockMenu_xp4AnswersCheck() && asked == before + 1 && !FM_StockMenu_xp4AnswersOwed() &&
              FM_Menu_revision() == revision);
        hidden_opt_active = 1;
        reading_pass = 10;
        FM_StockMenu_xp4AnswersKept(1);
        CHECK(FM_StockMenu_xp4RowAnswer(0x2d5, 1) == 0);
        FM_StockMenu_xp4AnswersKept(0);
        CHECK(FM_StockMenu_xp4RowAnswer(0x2d5, 1) == 2); /* a drawn row asks at once */
        reading_pass = 0;
        CHECK(FM_StockMenu_xp4AnswersOwed() && FM_StockMenu_xp4AnswersCheck() && FM_Menu_revision() != revision);
        CHECK(!FM_StockMenu_xp4AnswersOwed());
        hidden_opt_active = 0;
        CHECK(FM_Action_apply(size, 1) == FM_Result_DONE);
        reading_pass = 11;
        FM_StockMenu_xp4AnswersKept(1);
        CHECK(FM_StockMenu_xp4RowAnswer(0x2d5, 1) == 0 && !FM_StockMenu_xp4AnswersOwed());
        FM_StockMenu_xp4AnswersKept(0);
        reading_pass = 0;
        size_held = 1;
    }

    /* MY MENU's names: a page by its table id, a row by its table id and key, both ways; a page a
     * row opens is named as the page. Tabs and stock's MY MENU are not named. */
    {
        const FM_MenuId scale = child(setup, 5);
        CHECK(!strcmp(FM_Menu_stockReference(scale), "stock:t11k12"));
        CHECK(FM_Menu_stockNamed("stock:t11k12") == scale && FM_Menu_stockPinnable(scale));
        CHECK(!strcmp(FM_Menu_stockReference(size), "stock:t10k2") && FM_Menu_stockNamed("stock:t10k2") == size);
        CHECK(!strcmp(FM_Menu_stockReference(power), "stock:t20") && FM_Menu_stockNamed("stock:t20") == power);
        CHECK(FM_Menu_stockNamed("stock:t10k1") == power); /* the row that opens POWER */
        CHECK(FM_Menu_stockNamed("stock:t11k1") == row(SETUP, 0) && node(row(SETUP, 0)).target == power);
        CHECK(!strcmp(FM_Menu_stockReference(page(SLOT)), "stock:t23"));
        CHECK(!FM_Menu_stockReference(page(IQ)) && !FM_Menu_stockReference(setup) && !FM_Menu_stockPinnable(setup));
        CHECK(FM_Menu_stockNamed("stock:t10") == FM_MENU_NONE && FM_Menu_stockNamed("stock:t0") == FM_MENU_NONE);
        CHECK(FM_Menu_stockNamed("stock:t10k99") == FM_MENU_NONE && FM_Menu_stockNamed("stock:t10k") == FM_MENU_NONE);
        CHECK(FM_Menu_stockNamed("stock:t10k2x") == FM_MENU_NONE && FM_Menu_stockNamed("stock:t1234567890") == FM_MENU_NONE);
        CHECK(FM_Menu_stockNamed("stock:image_size") == FM_MENU_NONE && FM_Menu_stockNamed(0) == FM_MENU_NONE);
        CHECK(!FM_Menu_stockReference(root) && !FM_Menu_stockReference(FM_MENU_NONE));
    }

    printf("%s\n", failures ? "FAILED" : "provider_check: all checks passed");
    return failures != 0;
}
