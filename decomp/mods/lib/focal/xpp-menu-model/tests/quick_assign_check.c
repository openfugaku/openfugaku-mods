/* Host check of the Q tile assignment of lib/focal/xpp-menu-model (xt3_quick_model.c): the functions
 * a tile can take are the rows of stock's own EDIT/SAVE QUICK MENU list, a tile's held row and a
 * chosen row go through stock's getter and applier of the list's property for that tile, and the
 * tiles are those of the slot set stock's routine names. The list here ends with a row lib/menu
 * appended for an entry, as on a camera with mods: the functions are stock's own rows, the appended
 * row is not offered and choosing its index stores nothing.
 *
 * The stock side here is shaped as the X-S10's, a body with a slot set per Q tile count: the applier
 * of the list's property stores to the slot set in use at the tile the edited-slot byte names, the
 * getter answers for the tile the tile word names, and a slot stores a function id, the word 0 of
 * the row key's conversion row. The
 * checked apply (Focalized_xppKeyApply, lib/stock-settings/xp4 on the camera) is the camera's in
 * outline: it reads the getter, applies, and stores the earlier key again when the getter does not
 * answer the applied one.
 *
 * Built a second time with FOCAL_XT3_QUICK_FIRST_TILE_ITEM (the X-S10's fact): stock's Q screen gives
 * the first tile the popup of that item whatever the first slot stores. The tile then shows the
 * label and art of the popup row its property holds, lists no choices, and takes no function: its
 * slot byte is never written. */
#include "focal_xt3_menu_model.h"
#include "focal_xt3_quick_model.h"
#include "xpp_menu_lists.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__, #condition); exit(1); } } while (0)

enum {
    LIST_PROPERTY = 0x241,    /* the list's property: the first slot of the 16 tile set (the X-T3's) */
    SMALL_SET = 0x251,        /* the first slot of a 12 tile set */
    ROWS = XPP_STOCK_QUICK_ROWS, /* stock's own rows: the count lib/menu's layout reads from the firmware */
    ENTRY_KEY = 0xfe,         /* the key of a row lib/menu appended for an entry */
    LABEL = 0x900,            /* the message id of the first list row's caption */
    ICON = 0x9b3,             /* the icon id of the first list row's artwork */
    UNTOUCHED = 0x77,
    MODE_PROPERTY = 0x3c4,    /* the property of the fixed first tile's popup */
    MODE_LABEL = 0xa00,       /* the label of the popup's first row group; the second group's follows */
    MODE_ART = 0xff000800,    /* the value art of the popup's first row */
    TONE_PROPERTY = 0x3c5,    /* the property of a slot tile's popup with a mod's half step */
    TONE_ONE = 1,             /* its stock key +1 */
    TONE_HALF = 40,           /* the mod's key +1.5, standing on +1 with that row's art */
    TONE_BADGE = 0xff000900,
    TONE_ART = 0xff000901,
#ifdef FOCAL_XT3_QUICK_FIRST_TILE_ITEM
    FIRST_ASSIGNABLE = 1,
#else
    FIRST_ASSIGNABLE = 0,
#endif
};

volatile unsigned char check_fn_index, check_quick_slot = UNTOUCHED;
volatile unsigned int check_quick_tile = UNTOUCHED;
static unsigned int count_key;             /* the stored Q tile count: 0 is 16 tiles, 1 is 12 */
static unsigned int slots[2][16];          /* each set's stored function ids */
/* The list's row keys and the conversion of a key to the function id a slot stores. No key is its
 * row and no function id is its key. */
static const struct menu_row list_rows[ROWS + 2] = {
    {6, 0}, {7, 0}, {35, 0}, {2, 0}, {40, 0}, {ENTRY_KEY, 0}, {XPP_MENU_ROW_END, 0}};
static const struct menu_resource list_resources[ROWS + 1] = {
    {{LABEL, [4] = ICON}}, {{LABEL + 1, [4] = ICON + 1}}, {{LABEL + 2, [4] = ICON + 2}},
    {{LABEL + 3, [4] = ICON + 3}}, {{LABEL + 4, [4] = ICON + 4}}, {{LABEL + 5}}};
struct menu_table quick_menu_item_table = {.property = LIST_PROPERTY, .rows = list_rows,
                                           .resources = list_resources};

/* The fixed first tile's popup: two modes of one group and a scene of another, keyed out of order. */
static unsigned int mode_key;
#ifdef FOCAL_XT3_QUICK_FIRST_TILE_ITEM
static const struct menu_row mode_rows[4] = {{0, 0}, {3, 0}, {0xd, 0}, {XPP_MENU_ROW_END, 0}};
static const struct menu_resource mode_resources[3] = {
    {{MODE_LABEL, 0, 0, 0, MODE_ART}}, {{MODE_LABEL, 0, 0, 0, MODE_ART + 1}}, {{MODE_LABEL + 1, 0, 0, 0, MODE_ART + 2}}};
static struct menu_table mode_popup = {.property = MODE_PROPERTY, .rows = mode_rows, .resources = mode_resources};
#endif

static unsigned int tone_key;
static int tone_popup_shown;
static const struct menu_row tone_rows[3] = {{TONE_ONE, 0}, {TONE_HALF, 0}, {XPP_MENU_ROW_END, 0}};
static const struct menu_resource tone_resources[2] = {
    {{0, 0, 0, TONE_BADGE, TONE_ART}}, {{0, 0, 0, TONE_BADGE, TONE_ART}}};
static struct menu_table tone_popup = {.property = TONE_PROPERTY, .rows = tone_rows, .resources = tone_resources};

static unsigned int function_of_key(unsigned int key)
{
    switch (key) {
    case 6: return 0x00;
    case 7: return 0x01;
    case 35: return 0x04;
    case 2: return 0x05;
    case 40: return 0x51;
    default: return 0; /* stock's miss answers 0, the id of a real function */
    }
}

static unsigned int key_of_function(unsigned int function)
{
    unsigned int row;
    for (row = 0; row < ROWS; ++row)
        if (function_of_key(list_rows[row].key) == function) return list_rows[row].key;
    return 0;
}

/* The body's slot set: the 16 tiles of the caller's first property, or the 12 of the other set. */
unsigned int Focalized_xt3QuickSlotSet(unsigned int *first_property)
{
    if (count_key) *first_property = SMALL_SET;
    return count_key ? 12 : 16;
}

/* Stock's row state: every row is offered here. */
int menucom_request(unsigned int property, unsigned int item)
{
    (void)property;
    (void)item;
    return 0;
}

static unsigned int *slot_of(unsigned int property)
{
    if (property >= LIST_PROPERTY && property < LIST_PROPERTY + 16) return &slots[0][property - LIST_PROPERTY];
    if (property >= SMALL_SET && property < SMALL_SET + 12) return &slots[1][property - SMALL_SET];
    return 0;
}

unsigned int setp_get(unsigned int property, unsigned int index)
{
    (void)index;
    return slot_of(property) ? *slot_of(property) : 0;
}

unsigned int conv_lookup(unsigned int property, unsigned int value, unsigned int in, unsigned int out)
{
    if (!slot_of(property)) return 0;
    if (in == 0 && out == 1) return function_of_key(value);
    if (in == 1 && out == 0) return key_of_function(value);
    return 0;
}

/* Stock's getter: the list's property answers for the tile word's slot of the set in use; any other
 * slot property answers for itself. */
unsigned int setp_effective_get(unsigned int property)
{
    if (property == MODE_PROPERTY) return mode_key;
    if (property == TONE_PROPERTY) return tone_key;
    if (property == LIST_PROPERTY) return key_of_function(slots[count_key][check_quick_tile & 15u]);
    return slot_of(property) ? key_of_function(*slot_of(property)) : 0;
}

unsigned int Focalized_xppShownKey(unsigned int property) { return setp_effective_get(property); }

static void setp_apply_row(unsigned int property, unsigned int key)
{
    if (property == LIST_PROPERTY) slots[count_key][check_quick_slot & 15u] = function_of_key(key);
    else if (slot_of(property)) *slot_of(property) = function_of_key(key);
}

int Focalized_xppKeyApply(unsigned int property, unsigned int key)
{
    unsigned int previous = setp_effective_get(property);
    setp_apply_row(property, key);
    if (setp_effective_get(property) == key) return 1;
    setp_apply_row(property, previous);
    return 0;
}

int Focalized_xt3ResourceText(unsigned int resource, char *out, unsigned int capacity)
{
    if (resource == MODE_LABEL || resource == MODE_LABEL + 1) {
        snprintf(out, capacity, "%s", resource == MODE_LABEL ? "SHOOTING MODE" : "SCENE POSITION");
        return 1;
    }
    if (resource < LABEL || resource > LABEL + ROWS) return 0;
    snprintf(out, capacity, "FUNCTION %u", resource - LABEL);
    return 1;
}

/* No function has a stock menu row here, and only the half step check gives slot tiles a Q popup:
 * otherwise a tile read from its slot is not found. The fixed first tile's item has its popup. */
struct menu_table *menu_row_child_by_key(unsigned int key, unsigned int row_key, int *row)
{
    (void)key; (void)row;
#ifdef FOCAL_XT3_QUICK_FIRST_TILE_ITEM
    if (row_key == FOCAL_XT3_QUICK_FIRST_TILE_ITEM) return &mode_popup;
#else
    (void)row_key;
#endif
    return tone_popup_shown ? &tone_popup : 0;
}
struct menu_table *menu_table_by_key(unsigned int key) { (void)key; return 0; }
void Focalized_xppChoicesBind(struct Focalized_XppChoices *choices, struct Focalized_XppChoice *rows,
                              unsigned int capacity)
{
    memset(choices, 0, sizeof *choices);
    choices->choice = rows;
    choices->capacity = capacity;
}
int Focalized_xppRowState(unsigned int property, unsigned int item) { return menucom_request(property, item); }
void Focalized_xppRowStatesBrief(unsigned int held) { (void)held; }
void Focalized_xppRowStatesBriefEnd(void) {}
void Focalized_xppRowMasksBegin(void) {}
void Focalized_xppRowMasksEnd(void) {}
void Focalized_xppRowStatesForget(void) {}
unsigned int Focalized_xppListedKey(unsigned int table, unsigned int property) { (void)table; (void)property; return ~0u; }
unsigned int Focalized_xt3MenuTabCount(void) { return 0; }
unsigned int Focalized_xt3MenuRowCount(unsigned int tab) { (void)tab; return 0; }
unsigned int Focalized_xt3MenuRowProperty(unsigned int tab, unsigned int row) { (void)tab; (void)row; return 0; }
int Focalized_xt3MenuRow(unsigned int tab, unsigned int row, struct Focal_Row *out)
{
    (void)tab; (void)row; (void)out;
    return 0;
}
int Focalized_xt3MenuChoices(unsigned int tab, const unsigned char *path, unsigned int depth,
                             unsigned int row, struct Focalized_XppChoices *out)
{
    (void)tab; (void)path; (void)depth; (void)row; (void)out;
    return 0;
}
int Focalized_xt3HiddenChoices(unsigned int property, struct Focalized_XppChoices *out)
{
    (void)property; (void)out;
    return 0;
}
unsigned int Focalized_xppStockKey(unsigned int property, unsigned int key)
{
    if (property == TONE_PROPERTY && key == TONE_HALF) return TONE_ONE;
    return key;
}
volatile unsigned char custom_setting_held, custom_setting_held_at_open;
void custom_setting_base(unsigned int operation, unsigned int property) { (void)operation; (void)property; }
int Focalized_xt3MenuChoiceText(const struct Focalized_XppChoice *choice, char *out, unsigned int capacity)
{
    (void)choice; (void)out; (void)capacity;
    return 0;
}

static void names_untouched(void)
{
    CHECK(check_quick_slot == UNTOUCHED && check_quick_tile == UNTOUCHED);
}

#ifdef FOCAL_XT3_QUICK_FIRST_TILE_ITEM
/* The fixed tile: stock's popup for it whatever the slot stores, the held row's label and art, no
 * choices, and no function taken (no slot of either set changes). */
static void check_fixed(unsigned int slot)
{
    static struct Focalized_Xt3QuickTile tile;
    unsigned int before[2][16], row;
    static const struct { unsigned int key; const char *title; unsigned int art; } held[] = {
        {0, "SHOOTING MODE", MODE_ART}, {3, "SHOOTING MODE", MODE_ART + 1}, {0xd, "SCENE POSITION", MODE_ART + 2}};
    for (row = 0; row < sizeof held / sizeof held[0]; ++row) {
        mode_key = held[row].key;
        CHECK(Focalized_xt3QuickTile(slot, &tile));
        CHECK(tile.fixed && tile.property == MODE_PROPERTY && !tile.enumerated && !tile.choices.count);
        CHECK(!strcmp(tile.title, held[row].title));
        CHECK(tile.value_icon == held[row].art && !tile.badge_icon);
    }
    /* a held key the popup does not list: the first row's label and no art */
    mode_key = 0x55;
    CHECK(Focalized_xt3QuickTile(slot, &tile) && tile.fixed && !tile.value_icon);
    CHECK(!strcmp(tile.title, "SHOOTING MODE"));
    memcpy(before, slots, sizeof before);
    CHECK(!Focalized_xt3QuickAssignable(slot));
    for (row = 0; row < ROWS; ++row) CHECK(!Focalized_xt3QuickAssignApply(slot, row));
    CHECK(!memcmp(before, slots, sizeof before));
    CHECK(Focalized_xt3QuickAssignCurrent(slot) == ROWS);
    names_untouched();
}
#endif

static void check_set(unsigned int set, unsigned int tiles)
{
    unsigned int before[2][16], slot, row, other, changed;
    char title[FOCAL_TEXT_BYTES];
    count_key = set;
    CHECK(Focalized_xt3QuickTileCount() == tiles);
    CHECK(Focalized_xt3QuickAssignCount() == ROWS);
    for (row = 0; row < ROWS; ++row) {
        char caption[32];
        unsigned int icon = 1;
        snprintf(caption, sizeof caption, "FUNCTION %u", row);
        CHECK(Focalized_xt3QuickAssignOption(row, title, sizeof title, &icon));
        CHECK(!strcmp(title, caption) && icon == ICON + row);
    }
    CHECK(!Focalized_xt3QuickAssignOption(ROWS, title, sizeof title, 0));
#ifdef FOCAL_XT3_QUICK_FIRST_TILE_ITEM
    check_fixed(0);
#endif
    for (slot = FIRST_ASSIGNABLE; slot < tiles; ++slot)
        for (row = 0; row < ROWS; ++row) {
            memcpy(before, slots, sizeof before);
            CHECK(Focalized_xt3QuickAssignable(slot));
            CHECK(Focalized_xt3QuickAssignApply(slot, row));
            names_untouched();
            /* the tile of the set in use holds the row's function, and no other slot changed */
            CHECK(slots[set][slot] == function_of_key(list_rows[row].key));
            for (changed = other = 0; other < 32; ++other)
                changed += slots[other / 16][other % 16] != before[other / 16][other % 16];
            CHECK(changed <= 1);
            CHECK(Focalized_xt3QuickAssignCurrent(slot) == row);
            names_untouched();
        }
    /* a tile the set does not have takes nothing and holds nothing */
    memcpy(before, slots, sizeof before);
    CHECK(!Focalized_xt3QuickAssignable(tiles));
    CHECK(!Focalized_xt3QuickAssignApply(tiles, 1));
    CHECK(!memcmp(before, slots, sizeof before));
    CHECK(Focalized_xt3QuickAssignCurrent(tiles) == ROWS);
    /* the appended row: stock's applier would store its miss, function 0 */
    CHECK(!Focalized_xt3QuickAssignApply(FIRST_ASSIGNABLE, ROWS));
    CHECK(!Focalized_xt3QuickAssignApply(FIRST_ASSIGNABLE, ROWS + 1));
    CHECK(!memcmp(before, slots, sizeof before));
    names_untouched();
}

/* A half step's row carries the art of the stock step it stands on: neither the value list nor the
 * tile shows it, so the list's caption and the tile's value are drawn. Both keep the badge. */
static void check_half_step(void)
{
    static struct Focalized_Xt3QuickTile tile;
    const unsigned int slot = 1;
    tone_popup_shown = 1;
    count_key = 0;
    tone_key = TONE_ONE;
    CHECK(Focalized_xt3QuickTile(slot, &tile) && tile.enumerated && tile.choices.count == 2);
    CHECK(!tile.mod_value && tile.badge_icon == TONE_BADGE && tile.value_icon == TONE_ART);
    CHECK(tile.choice_icon[0][0] == TONE_BADGE && tile.choice_icon[0][1] == TONE_ART);
    CHECK(tile.choice_icon[1][0] == TONE_BADGE && !tile.choice_icon[1][1]);
    tone_key = TONE_HALF;
    CHECK(Focalized_xt3QuickTile(slot, &tile) && tile.choices.current == 1);
    CHECK(tile.mod_value && tile.badge_icon == TONE_BADGE && !tile.value_icon);
    CHECK(tile.choice_icon[1][0] == TONE_BADGE && !tile.choice_icon[1][1]);
    tone_popup_shown = 0;
}

int main(void)
{
    unsigned int slot;
    /* every tile starts on the list's last function, so a stored 0 is a change */
    for (slot = 0; slot < 32; ++slot) slots[slot / 16][slot % 16] = 0x51;
    check_set(0, 16);
    check_set(1, 12);
    /* each set kept what its own tiles were given */
    CHECK(slots[0][15] == 0x51 && slots[1][11] == 0x51);
    check_half_step();
    puts("xpp-menu-model quick assign check: ok");
    return 0;
}
