/* STILL MENU RESET's and SET-UP RESET's walk over the rows mods declare, compiled from menu_entries.c (test_still_rows.py puts the engine's
 * own functions in engine_functions.h): each kind of row in a still tab goes back to the value it had before the card
 * was read, by its own set; the rows of the other tabs and a catalog of deeds stay. SET-UP RESET takes the rows that
 * declare it, themselves or through their page, and no other. */
#include <assert.h>
#include <stddef.h>

enum { XPP_MENU_SETUP_SAVE_DATA = 1, XPP_MENU_SETUP_IMAGE = 2, XPP_MENU_SETUP_ROOT = 3, XPP_MENU_SETUP_MOVIE = 5,
       XPP_MENU_SETUP_AFMF = 7, XPP_MENU_SETUP_SHOOTING = 9, XPP_MENU_ENTRIES = 16 };
#define XPP_MENU_TABLES_LATE(name)

struct xpp_menu_item;
struct x70_settings_file { unsigned int saves; };
struct FM_NativeSettingsTicket;
struct xpp_menu_choices {
    int (*current)(const struct xpp_menu_item *);
    void (*apply)(const struct xpp_menu_item *, unsigned int);
    int (*allowed)(const struct xpp_menu_item *, unsigned int);
};
struct xpp_menu_choice { int value; };
struct xpp_menu_list { unsigned int list; };
struct xpp_menu_item {
    const struct xpp_menu_list *parent;
    const struct xpp_menu_item *parent_item;
    const struct xpp_menu_choices *dynamic_choices;
    const struct xpp_menu_choice *choices;
    volatile int *value;
    void (*changed)(int);
    struct x70_settings_file *file;
    unsigned short set_up_reset;
};
struct xpp_menu_entry {
    unsigned int (*get)(void);
    void (*set)(unsigned int);
    unsigned int setup_list;
    const struct xpp_menu_item *parent_item;
};
struct menu_table { unsigned short property; };
struct menu_row { unsigned int key; const struct menu_table *child; };
struct xpp_menu_stock_list { unsigned int stock_rows; const struct menu_row *stock_row_source; };

static const struct xpp_menu_entry entry_rows[];
static const struct xpp_menu_item *const item_rows[];
static unsigned int entries, xpp_entries;
static int ready, refused;
static int is_item(unsigned int e) { return e >= xpp_entries; }
static const struct xpp_menu_item *item(unsigned int e) { return item_rows[e - xpp_entries]; }
static const struct xpp_menu_entry *entry(unsigned int e) { return &entry_rows[e]; }
static const struct xpp_menu_choice *choice(const struct xpp_menu_item *owned, unsigned int n) { return owned->choices + n; }
static unsigned int count_of(unsigned int e);
static const struct xpp_menu_stock_list *list_of(unsigned int list);
static void FM_NativeSettingsRequestSave(struct x70_settings_file *file, struct FM_NativeSettingsTicket *ticket)
{
    (void)ticket;
    ++file->saves;
}

#pragma GCC diagnostic ignored "-Waddress"      /* the engine's reference to the save request is weak */
#include "engine_functions.h"

static const struct xpp_menu_list image = {XPP_MENU_SETUP_IMAGE}, shooting = {XPP_MENU_SETUP_SHOOTING},
    set_up = {XPP_MENU_SETUP_ROOT}, movie = {XPP_MENU_SETUP_MOVIE};
static const struct xpp_menu_item effects_page = {.parent = &image}, stamp_page = {.parent_item = &effects_page},
    set_up_page = {.parent = &set_up}, zone_page = {.parent = &set_up, .set_up_reset = 1},
    zone_inner_page = {.parent_item = &zone_page};

/* A setting whose first value is no zero, on the tab itself, on a page of a page, and on a SET UP page. */
#define SETTING(name, first) \
    static unsigned int name = first, name##_sets; \
    static unsigned int name##_get(void) { return name; } \
    static void name##_set(unsigned int v) { name = v; ++name##_sets; }
SETTING(ratio, 5) SETTING(stamp, 1) SETTING(tools, 2) SETTING(units, 1)
static const struct xpp_menu_entry entry_rows[] = {
    {ratio_get, ratio_set, XPP_MENU_SETUP_IMAGE, 0},
    {stamp_get, stamp_set, 0, &stamp_page},
    {tools_get, tools_set, 0, &set_up_page},
    {units_get, units_set, 0, &zone_inner_page},
};

/* A value whose choices are not in the order of their numbers. */
static const struct xpp_menu_choice hues[] = {{4}, {0}, {7}};
static volatile int hue = 7, bit_rate = 0, folders = 4, readout = 0, hide = 4;
static struct x70_settings_file hue_file, bit_rate_file, folders_file, readout_file, hide_file;
static unsigned int hue_changes;
static void hue_changed(int value) { assert(value == 7); ++hue_changes; }
static const struct xpp_menu_item hue_row = {.parent = &image, .choices = hues, .value = &hue, .changed = hue_changed,
                                             .file = &hue_file},
    bit_rate_row = {.parent = &movie, .choices = hues, .value = &bit_rate, .file = &bit_rate_file},
    folders_row = {.parent = &set_up, .choices = hues, .value = &folders, .file = &folders_file, .set_up_reset = 1},
    readout_row = {.parent_item = &zone_page, .choices = hues, .value = &readout, .file = &readout_file},
    hide_row = {.parent = &set_up, .choices = hues, .value = &hide, .file = &hide_file};

/* Catalogs: a bracket in SHOOTING SETTING, and recipes, whose current() answers -1 until one is chosen. */
static int bracket, recipe = -1;
static unsigned int applies;
static int bracket_now(const struct xpp_menu_item *owned) { (void)owned; return bracket; }
static int recipe_now(const struct xpp_menu_item *owned) { (void)owned; return recipe; }
static void bracket_apply(const struct xpp_menu_item *owned, unsigned int v) { (void)owned; bracket = (int)v; }
static void recipe_apply(const struct xpp_menu_item *owned, unsigned int v) { (void)owned; recipe = (int)v; ++applies; }
static const struct xpp_menu_choices bracket_choices = {bracket_now, bracket_apply, 0},
    recipe_choices = {recipe_now, recipe_apply, 0}, deed_choices = {0, recipe_apply, 0};
static const struct xpp_menu_item bracket_row = {.parent = &shooting, .dynamic_choices = &bracket_choices},
    recipe_row = {.parent = &image, .dynamic_choices = &recipe_choices},
    deed_row = {.parent = &image, .dynamic_choices = &deed_choices},
    action_row = {.parent = &image}, standalone_row = {0};

static const struct xpp_menu_item *const item_rows[] = {&hue_row, &bit_rate_row, &bracket_row, &recipe_row, &deed_row,
                                                        &action_row, &standalone_row, &folders_row, &readout_row,
                                                        &hide_row};
static unsigned int count_of(unsigned int e)
{
    return is_item(e) && !item(e)->choices && !item(e)->dynamic_choices ? 0 : is_item(e) ? 3 : 10;
}

static const struct menu_table film = {0x446}, metering = {0x3ee}, usb = {0x1b8};
static const struct menu_row image_rows[] = {{0x24, &film}, {0x89, 0}}, shooting_rows[] = {{0x21, &metering}},
    set_up_rows[] = {{7, &usb}};
static const struct xpp_menu_stock_list *list_of(unsigned int list)
{
    static const struct xpp_menu_stock_list image_list = {2, image_rows}, shooting_list = {1, shooting_rows},
        set_up_list = {1, set_up_rows};
    return list == XPP_MENU_SETUP_IMAGE ? &image_list : list == XPP_MENU_SETUP_SHOOTING ? &shooting_list :
           list == XPP_MENU_SETUP_ROOT ? &set_up_list : 0;     /* AF/MF: no list of the engine */
}

int main(void)
{
    xpp_entries = sizeof entry_rows / sizeof entry_rows[0];
    entries = xpp_entries + sizeof item_rows / sizeof item_rows[0];
    xpp_menu_still_rows_reset();        /* nothing noted yet */
    xpp_menu_set_up_rows_reset();
    assert(!ratio_sets && !applies);
    note_defaults();
    ready = 1;

    /* The card, and the photographer. */
    ratio = 1; stamp = 0; tools = 3; hue = 0; bit_rate = 4; bracket = 2; recipe = 1;
    units = 0; folders = 7; readout = 7; hide = 7;
    refused = 1;
    xpp_menu_still_rows_reset();
    assert(ratio == 1);
    refused = 0;
    xpp_menu_still_rows_reset();
    assert(ratio == 5 && stamp == 1 && hue == 7 && bracket == 0);
    assert(ratio_sets == 1 && stamp_sets == 1 && hue_changes == 1 && hue_file.saves == 1);
    assert(tools == 3 && !tools_sets && bit_rate == 4 && !bit_rate_file.saves);
    assert(units == 0 && !units_sets && folders == 7 && readout == 7 && hide == 7);
    assert(recipe == 1 && !applies);

    xpp_menu_still_rows_reset();        /* at the defaults: nothing to save */
    assert(hue_changes == 1 && hue_file.saves == 1);

    ratio = 1; stamp = 0; hue = 0; bracket = 2;
    xpp_menu_set_up_rows_reset();
    assert(units == 1 && units_sets == 1 && folders == 4 && folders_file.saves == 1);
    assert(readout == 0 && readout_file.saves == 1);
    assert(hide == 7 && !hide_file.saves && tools == 3 && !tools_sets);
    assert(ratio == 1 && stamp == 0 && hue == 0 && bracket == 2 && bit_rate == 4 && recipe == 1 && !applies);

    assert(xpp_menu_still_setting(0x446) && xpp_menu_still_setting(0x3ee));
    assert(!xpp_menu_still_setting(0x1b8) && !xpp_menu_still_setting(0x449));
    return 0;
}
