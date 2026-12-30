/* Host check of the value lists of lib/focal/xpp-menu-model (choices.c with model.c): a long Fn
 * value list opens its picker, and each Fn button row shows, lists, holds and applies the setting
 * of the button stock's conversion names for the row; and a stock list a mod filters is laid out for
 * the value held now before the picker reads it (SPORTS FINDER MODE moves IMAGE SIZE to the 1.25x
 * size, whose row the X-T3 filter keeps only while it is held). A scale's positions (values with a
 * description and no caption) are labeled with the model's scale word, not with their keys. A mod's
 * list none of whose values is in use has no current choice.
 *
 * The tables are host structs; a row's child word is an index into `tables` here, which
 * Focalized_xppRowChild (model.c's is renamed away for this check) turns back into a table, since
 * a host pointer does not fit the stock 32-bit child word.
 * A setting whose row a mod hides (TONE CURVE, HIGHLIGHT TONE) is in no tab: its choices and captions
 * are its own table's. */
#include "focal_xpp_menu_model.h"
#include "xpp_menu_lists.h"
#include "xpp_menu_property.h"

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ROW_END XPP_MENU_ROW_END
#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__, #condition); exit(1); } } while (0)

enum {
    TAB_KEY = 0x40,
    FN_PROPERTY = 0x2dc,  /* the X-T3's UI_SETP_FUNC_SET */
    GROUP_PROPERTY = 9,
    FN_LIST_PROPERTY = 0x1b, /* the X-T3 Fn list table's property: its conversion table */
    BUTTONS = 4,          /* the rows Fn1 to Fn4, keys 1 to 4 */
    STORES = 6,           /* stock's buttons 0 to 5 */
    NO_BUTTON = 0x11,     /* what the conversion answers for a row that is no button */
    /* The X-S10 card's run-time Fn list: 71 stock functions and 43 FujiMod ones; the longest a body
     * can list, the X-S10's 71 and lib/menu's 64 declarations */
    VALUES = 114, MAX_VALUES = 135,
    VALUE_WORD = 2,
    /* A scale shaped as the X-S10's TRACKING SENSITIVITY: keys 0 to 4 whose row values read "+4" to
     * "0", each record with the description and no caption. */
    SCALE_PROPERTY = 0x4ce, SCALE_POSITIONS = 5, SCALE_WORD = 1, DESCRIPTION_WORD = 3,
    SCALE_TEXT = 500, SCALE_DESCRIPTION = 600,
    /* A filtered stock list (lib/menu-stock-choices' xpp_menu_stock_filter) */
    IMAGE_SIZE = 0x2d5, PLAIN = 0x2d6, HIDDEN = 0x31e, KEY_L = 1, KEY_M = 5, KEY_S = 9, KEY_SPORTS = 12,
    SIZE_TABLE = 3, PLAIN_TABLE = 4,
    MOD_PROPERTY = 0x7f01, /* a mod's list, its values the declaration's own */
};

volatile unsigned char ui_mode = 3, input_record_mode, check_fn_index, menu_open, menu_function_button;

static struct menu_row tab_rows[4], fn_rows[BUTTONS + 1], value_rows[MAX_VALUES + 1];
static struct menu_row scale_rows[SCALE_POSITIONS + 1];
static struct menu_resource value_resources[MAX_VALUES], scale_resources[SCALE_POSITIONS];
static unsigned int values, scale_held, mod_values;
static int mod_current;
static struct menu_table tables[5];
static struct menu_row size_rows[8], plain_rows[3];
static unsigned int held[0x400];  /* the settings the check does not model, by property */
static unsigned int relayouts, relayout_property;
/* Stock's conversion of an Fn list row key to the button ui_info_fn_index names, shaped as the
 * X-T3's table 0x1b: the first rows are one below their key, then a key that is no button shifts
 * the rest. No row's button is its key. */
static const unsigned char button_of_key[BUTTONS + 1] = {NO_BUTTON, 0, 1, 2, 5};
static unsigned int assigned[STORES];  /* each button's stored function, by stock's button */
static unsigned int bound_during_list; /* the button byte while the list was read */
static const struct menu_table *converted_list; /* the list the conversion was asked for */

const struct menu_table *Focalized_xppRowChild(const struct menu_table *table, unsigned int raw)
{
    unsigned int child = table->rows[raw].child;
    return child ? &tables[child - 1u] : 0;
}

struct menu_table *menu_table_by_key(unsigned int key)
{
    return key == TAB_KEY ? &tables[0] : 0;
}

/* Stock's getter of the shared property answers the button the byte names. */
unsigned int setp_effective_get(unsigned int property)
{
    if (property == SCALE_PROPERTY) return scale_held;
    if (property != FN_PROPERTY) return property < 0x400 ? held[property] : 0; /* a mod's list holds no setting */
    return check_fn_index < STORES ? assigned[check_fn_index] : 0;
}

unsigned int menu_value_resource(unsigned int key, unsigned int property, unsigned int value,
                                 unsigned int field)
{
    (void)key;
    if (property == FN_PROPERTY && field == VALUE_WORD && value < values) {
        bound_during_list = check_fn_index;
        return value_resources[value].words[VALUE_WORD];
    }
    return property == IMAGE_SIZE || property == PLAIN ? 0x1000u + value : 0;
}

unsigned int menu_row_resource(unsigned int key, unsigned int row, unsigned int field)
{
    (void)key; (void)row; (void)field;
    return 0;
}

/* A (property, key) the camera's state makes stock refuse; 0 means none. */
static unsigned int menucom_disabled_property, menucom_disabled_key, menucom_disabled_other = ~0u;
static unsigned int dependency_blocked_property, dependency_blocked_key;
int menucom_request(unsigned int property, unsigned int item)
{
    return property == menucom_disabled_property &&
        (item == menucom_disabled_key || item == menucom_disabled_other) ? 2 : 1;
}
/* A property the table lists with only some keys; 0 means none, and a listed property allows exactly
 * the keys set in avail_allowed_keys (bit 0 = key 0, bit 1 = key 1). */
static unsigned int avail_listed_property, avail_allowed_keys;
int avail_is_allowed(unsigned int mode, unsigned int property, unsigned int value)
{
    (void)mode;
    if (property == avail_listed_property) return (avail_allowed_keys >> value) & 1;
    return 1;
}
int setp_check_dependencies(unsigned int level, unsigned int property, unsigned int row)
{
    return level == 1u && !(property == dependency_blocked_property && row == dependency_blocked_key);
}
void menu_setparam(unsigned int property, unsigned int row, unsigned int flags)
{
    (void)property; (void)row; (void)flags;
}
void setp_apply_row(unsigned int property, unsigned int value)
{
    if (property != FN_PROPERTY) held[property] = value;
    else if (check_fn_index < STORES) assigned[check_fn_index] = value;
}

/* The X-T3 IMAGE SIZE filter's layout: L, M and S, and the 1.25x size while it is held. */
static void lay_out_sizes(void)
{
    unsigned int n = 0;
    if (held[IMAGE_SIZE] == KEY_SPORTS) size_rows[n++] = (struct menu_row){KEY_SPORTS, 0};
    size_rows[n++] = (struct menu_row){KEY_L, 0};
    size_rows[n++] = (struct menu_row){KEY_M, 0};
    size_rows[n++] = (struct menu_row){KEY_S, 0};
    size_rows[n] = (struct menu_row){ROW_END, 0};
}

int xpp_menu_stock_relayout(unsigned int setting)
{
    ++relayouts;
    relayout_property = setting;
    if (setting != IMAGE_SIZE) return -1;   /* no filter on the setting */
    lay_out_sizes();
    return 0;
}
void ui_setp_publish_after_apply(void) {}
void ui_exe_record(unsigned int command, unsigned int a, unsigned int b, unsigned int c, unsigned int d)
{
    (void)command; (void)a; (void)b; (void)c; (void)d;
}
/* The optional providers the library asks for, defined so the check links on every host. */
int rec_setparam(void) { return 0; }
int rec_setparam_blocked(void) { return 1; }
void input_sync_from_settings(void) {}
void xpp_menu_stock_like(unsigned int property, unsigned int *key) { (void)property; (void)key; }
int xpp_menu_stock_apply(unsigned int *args) { (void)args; return 0; }
int xpp_menu_stock_extra(unsigned int setting, unsigned int *key) { (void)setting; (void)key; return 0; }
/* lib/menu-stock-choices' checkpoint for a page outside stock's menu, and what an apply sees of it. */
static unsigned int kept_calls;
void xpp_menu_stock_kept(void) { ++kept_calls; }

unsigned int xpp_menu_property_values(unsigned int property) { return property == MOD_PROPERTY ? mod_values : 0; }
const char *xpp_menu_property_label(unsigned int property, unsigned int index)
{
    return property == MOD_PROPERTY && index < mod_values ? "RECIPE" : 0;
}
int xpp_menu_property_allowed(unsigned int property, unsigned int index)
{
    return property == MOD_PROPERTY && index < mod_values;
}
int xpp_menu_property_current(unsigned int property) { return property == MOD_PROPERTY ? mod_current : -1; }
int xpp_menu_property_choose(unsigned int property, unsigned int index) { (void)property; (void)index; return 0; }
const struct menu_table *xpp_menu_property_page(unsigned int property) { (void)property; return 0; }
unsigned int xpp_menu_property_caption(unsigned int property) { (void)property; return 0; }
static const struct menu_resource hidden_resources[] = {{{0, 2}}, {{0, 3}}};
static const struct menu_table hidden_table = {.property = HIDDEN, .rows = plain_rows,
                                               .resources = hidden_resources};
const struct menu_table *xpp_menu_hidden_setting(unsigned int property)
{
    return property == HIDDEN ? &hidden_table : 0;
}
int xpp_menu_property_keeps_open(unsigned int property, unsigned int index)
{
    (void)property; (void)index;
    return 0;
}
void Focal_textSet(struct Focal_Text *out, const char *text)
{
    snprintf(out->utf8, sizeof out->utf8, "%s", text ? text : "");
}

static int text(unsigned int resource, char *out, unsigned int capacity)
{
    if (!resource) return 0;
    snprintf(out, capacity, "FUNCTION %u", resource - 1u);
    return 1;
}

static unsigned int fn_button(const struct menu_table *list, unsigned int key)
{
    converted_list = list;
    return key <= BUTTONS ? button_of_key[key] : NO_BUTTON;
}

static const struct Focalized_XppMenuModel model = {
    .first_tab_key = TAB_KEY, .tabs = 1, .max_rows = 64, .group_property = GROUP_PROPERTY,
    .value_word = VALUE_WORD, .unheld_picker = 1, .fn_slot_property = FN_PROPERTY, .fn_button = fn_button,
    .text = text,
};

static void build(unsigned int count)
{
    unsigned int index;
    values = count;
    /* The tab lists FUNCTION (Fn) SETTING, a group of button rows that all open the shared list. */
    tab_rows[0] = (struct menu_row){1, 2};
    tab_rows[1] = (struct menu_row){2, 4}; /* the scale */
    tab_rows[2] = (struct menu_row){3, 5}; /* the mod's list */
    tab_rows[3] = (struct menu_row){ROW_END, 0};
    tables[4] = (struct menu_table){.property = MOD_PROPERTY};
    for (index = 0; index < SCALE_POSITIONS; ++index) {
        scale_rows[index] = (struct menu_row){index, 0};
        scale_resources[index].words[SCALE_WORD] = SCALE_TEXT + SCALE_POSITIONS - 1u - index;
        scale_resources[index].words[DESCRIPTION_WORD] = SCALE_DESCRIPTION;
    }
    scale_rows[SCALE_POSITIONS] = (struct menu_row){ROW_END, 0};
    tables[3] = (struct menu_table){.property = SCALE_PROPERTY, .rows = scale_rows, .resources = scale_resources};
    for (index = 0; index < BUTTONS; ++index) fn_rows[index] = (struct menu_row){index + 1u, 3};
    fn_rows[BUTTONS] = (struct menu_row){ROW_END, 0};
    for (index = 0; index < count; ++index) {
        value_rows[index] = (struct menu_row){index, 0};
        value_resources[index].words[VALUE_WORD] = index + 1u;
    }
    value_rows[count] = (struct menu_row){ROW_END, 0};
    tables[0] = (struct menu_table){.property = GROUP_PROPERTY, .rows = tab_rows};
    tables[1] = (struct menu_table){.property = FN_LIST_PROPERTY, .rows = fn_rows};
    tables[2] = (struct menu_table){.property = FN_PROPERTY, .rows = value_rows, .resources = value_resources};
    for (index = 0; index < STORES; ++index) assigned[index] = 10u * index + 3u;
}

static void check_list(unsigned int count)
{
    static struct Focalized_XppChoice storage[FOCALIZED_XPP_MAX_CHOICES];
    struct Focalized_XppChoices choices;
    const unsigned char path[1] = {0};
    unsigned int key;
    build(count);
    check_fn_index = 0; /* power-on: no button pressed yet */
    for (key = 1; key <= BUTTONS; ++key) {
        unsigned int button = button_of_key[key];
        Focalized_xppChoicesBind(&choices, storage, FOCALIZED_XPP_MAX_CHOICES);
        bound_during_list = UINT_MAX;
        converted_list = 0;
        /* The picker of the row opens on every value, held on the function of the button stock's
         * conversion names for the row (never the button its key would name). */
        CHECK(Focalized_xppMenuChoices(&model, 0, path, 1, key - 1u, &choices) == 1);
        CHECK(converted_list == &tables[1]);
        CHECK(choices.count == count && choices.allowed_count == count);
        CHECK(choices.slot == key && choices.slot_button == button && bound_during_list == button);
        CHECK(button != key && choices.current == assigned[button]);
        CHECK(Focalized_xppChoicesHeld(&choices) == assigned[button]);
        CHECK(check_fn_index == 0);
    }
    /* The button pressed last while shooting (stock's button 2) names no other row's value. */
    check_fn_index = 2;
    Focalized_xppChoicesBind(&choices, storage, FOCALIZED_XPP_MAX_CHOICES);
    CHECK(Focalized_xppMenuChoices(&model, 0, path, 1, 0, &choices) == 1);
    CHECK(choices.current == assigned[0] && check_fn_index == 2);
    /* A value chosen on the second row (key 2, stock's button 1) goes to that button alone, whatever
     * button was pressed last: not to button 2, which its key would name. */
    Focalized_xppChoicesBind(&choices, storage, FOCALIZED_XPP_MAX_CHOICES);
    CHECK(Focalized_xppMenuChoices(&model, 0, path, 1, 1, &choices) == 1);
    CHECK(Focalized_xppMenuApplyChoice(&choices, 7) == 1);
    CHECK(assigned[1] == 7);
    CHECK(assigned[0] == 3 && assigned[2] == 23 && assigned[3] == 33 && assigned[4] == 43 && assigned[5] == 53);
    CHECK(Focalized_xppChoicesHeld(&choices) == 7);
    /* The last row (key 4) is stock's button 5, past the shift. */
    Focalized_xppChoicesBind(&choices, storage, FOCALIZED_XPP_MAX_CHOICES);
    CHECK(Focalized_xppMenuChoices(&model, 0, path, 1, 3, &choices) == 1);
    CHECK(Focalized_xppMenuApplyChoice(&choices, 9) == 1);
    CHECK(assigned[5] == 9 && assigned[4] == 43 && assigned[3] == 33);
    /* A list longer than the storage opens no picker. */
    Focalized_xppChoicesBind(&choices, storage, count - 1u);
    CHECK(Focalized_xppMenuChoices(&model, 0, path, 1, 0, &choices) == 0);
}

/* The value each row of the Fn list shows is the function of stock's button for the row, whatever
 * button was pressed last, and reading it leaves the byte as it was. */
static void check_rows(void)
{
    unsigned int key;
    build(VALUES);
    check_fn_index = 2;
    for (key = 1; key <= BUTTONS; ++key) {
        converted_list = 0;
        CHECK(Focalized_xppSlotShownKey(&model, &tables[1], FN_PROPERTY, key) == assigned[button_of_key[key]]);
        CHECK(converted_list == &tables[1] && check_fn_index == 2);
    }
    /* Any other property reads as it is, with no button named. */
    converted_list = 0;
    CHECK(Focalized_xppSlotShownKey(&model, &tables[1], GROUP_PROPERTY, 1) == 0 && !converted_list);
}

/* A model that names no conversion leaves the Fn rows unbound: the byte is never written. */
static void check_unbound(void)
{
    static struct Focalized_XppChoice storage[FOCALIZED_XPP_MAX_CHOICES];
    struct Focalized_XppMenuModel unbound = model;
    struct Focalized_XppChoices choices;
    const unsigned char path[1] = {0};
    unbound.fn_button = 0;
    build(VALUES);
    check_fn_index = 2;
    bound_during_list = UINT_MAX;
    Focalized_xppChoicesBind(&choices, storage, FOCALIZED_XPP_MAX_CHOICES);
    CHECK(Focalized_xppMenuChoices(&unbound, 0, path, 1, 0, &choices) == 1);
    CHECK(!choices.slot_byte && !choices.slot && bound_during_list == 2 && check_fn_index == 2);
}

/* The page names the moments it keeps what it applied; listing and applying a choice are none: a live
 * picker applies on every focus move, and a save there would write the card for each. */
static void check_kept(void)
{
    static struct Focalized_XppChoice storage[FOCALIZED_XPP_MAX_CHOICES];
    struct Focalized_XppChoices choices;
    const unsigned char path[1] = {0};
    build(VALUES);
    kept_calls = 0;
    Focalized_xppChoicesBind(&choices, storage, FOCALIZED_XPP_MAX_CHOICES);
    CHECK(Focalized_xppMenuChoices(&model, 0, path, 1, 0, &choices) == 1);
    (void)Focalized_xppMenuApplyChoice(&choices, 1);
    (void)Focalized_xppKeyApply(FN_PROPERTY, 1);
    CHECK(kept_calls == 0);
    Focalized_xppMenuKept();
    CHECK(kept_calls == 1);
}

/* A scale's positions list in the table's order, each labeled with the scale word of its own record
 * (the number stock's row draws), whatever its key; the list holds the key stock holds. A model
 * that names no scale word lists none of them, and a record with a caption is no scale position. */
static void check_scale(void)
{
    static struct Focalized_XppChoice storage[FOCALIZED_XPP_MAX_CHOICES];
    struct Focalized_XppMenuModel scale = model, plain = model;
    struct Focalized_XppChoices choices;
    const unsigned char path[1] = {0};
    char label[FOCAL_TEXT_BYTES], wanted[FOCAL_TEXT_BYTES];
    unsigned int key;
    build(VALUES);
    scale.description_word = plain.description_word = DESCRIPTION_WORD;
    scale.scale_word = SCALE_WORD;
    scale_held = 1;
    Focalized_xppChoicesBind(&choices, storage, FOCALIZED_XPP_MAX_CHOICES);
    CHECK(Focalized_xppMenuChoices(&scale, 0, path, 0, 1, &choices) == 1);
    CHECK(choices.count == SCALE_POSITIONS && choices.current == scale_held);
    for (key = 0; key < SCALE_POSITIONS; ++key) {
        const struct Focalized_XppChoice *choice = &choices.choice[key];
        CHECK(choice->key == key && choice->numbered && choice->description == SCALE_DESCRIPTION);
        CHECK(choice->resource == SCALE_TEXT + SCALE_POSITIONS - 1u - key);
        CHECK(Focalized_xppMenuChoiceText(&scale, choice, label, sizeof label) == 1);
        CHECK(text(choice->resource, wanted, sizeof wanted) && strcmp(label, wanted) == 0);
    }
    Focalized_xppChoicesBind(&choices, storage, FOCALIZED_XPP_MAX_CHOICES);
    CHECK(Focalized_xppMenuChoices(&plain, 0, path, 0, 1, &choices) == 0);
    scale_resources[2].words[VALUE_WORD] = 7;
    Focalized_xppChoicesBind(&choices, storage, FOCALIZED_XPP_MAX_CHOICES);
    CHECK(Focalized_xppMenuChoices(&scale, 0, path, 0, 1, &choices) == 1);
    CHECK(!choices.choice[2].numbered && choices.choice[2].resource == 7 && choices.choice[1].numbered);
    scale_resources[2].words[VALUE_WORD] = 0;
}

/* The picker lays a filtered stock list out for the value held now before it reads the rows, so a
 * value another setting moved is listed and held, and an unfiltered list is read as it stands. */
static void check_filtered_list(void)
{
    static struct Focalized_XppChoice storage[FOCALIZED_XPP_MAX_CHOICES];
    struct Focalized_XppChoices choices;
    const struct Focalized_XppMenuModel size_model = {
        .first_tab_key = TAB_KEY, .tabs = 1, .max_rows = 8, .value_word = 1, .use_menucom = 1,
        .text = text,
    };
    memset(held, 0, sizeof held);
    tab_rows[0] = (struct menu_row){1, SIZE_TABLE + 1};
    tab_rows[1] = (struct menu_row){2, PLAIN_TABLE + 1};
    tab_rows[2] = (struct menu_row){ROW_END, 0};
    plain_rows[0] = (struct menu_row){0, 0};
    plain_rows[1] = (struct menu_row){1, 0};
    plain_rows[2] = (struct menu_row){ROW_END, 0};
    tables[0] = (struct menu_table){.property = GROUP_PROPERTY, .rows = tab_rows};
    tables[SIZE_TABLE] = (struct menu_table){.property = IMAGE_SIZE, .rows = size_rows};
    tables[PLAIN_TABLE] = (struct menu_table){.property = PLAIN, .rows = plain_rows};

    /* Laid out while L was held; SPORTS FINDER MODE ON then moved the size to the 1.25x size. */
    held[IMAGE_SIZE] = KEY_L;
    lay_out_sizes();
    held[IMAGE_SIZE] = KEY_SPORTS;
    relayouts = 0;
    Focalized_xppChoicesBind(&choices, storage, FOCALIZED_XPP_MAX_CHOICES);
    CHECK(Focalized_xppMenuChoices(&size_model, 0, 0, 0, 0, &choices));
    CHECK(relayouts == 1 && relayout_property == IMAGE_SIZE);
    CHECK(choices.property == IMAGE_SIZE);
    CHECK(choices.count == 4);
    CHECK(choices.current < choices.count && choices.choice[choices.current].key == KEY_SPORTS);

    /* SPORTS FINDER MODE OFF: back to L, and the list to L, M and S. */
    held[IMAGE_SIZE] = KEY_L;
    Focalized_xppChoicesBind(&choices, storage, FOCALIZED_XPP_MAX_CHOICES);
    CHECK(Focalized_xppMenuChoices(&size_model, 0, 0, 0, 0, &choices));
    CHECK(choices.count == 3);
    CHECK(choices.current == 0 && choices.choice[0].key == KEY_L);
    CHECK(choices.choice[1].key == KEY_M && choices.choice[2].key == KEY_S);

    /* A list no filter lays out is read as it stands. */
    held[PLAIN] = 1;
    relayouts = 0;
    Focalized_xppChoicesBind(&choices, storage, FOCALIZED_XPP_MAX_CHOICES);
    CHECK(Focalized_xppMenuChoices(&size_model, 0, 0, 0, 1, &choices));
    CHECK(relayouts == 1 && relayout_property == PLAIN);
    CHECK(choices.count == 2 && choices.current == 1);
}

/* A setting whose stock row a mod hides lists its own table's values and captions. */
static void check_a_hidden_rows_setting_keeps_its_choices(void)
{
    static struct Focalized_XppChoice storage[FOCALIZED_XPP_MAX_CHOICES];
    struct Focalized_XppChoices choices;
    char caption[16];
    const struct Focalized_XppMenuModel hidden_model = {
        .first_tab_key = TAB_KEY, .tabs = 1, .max_rows = 8, .value_word = 1, .use_menucom = 1,
        .text = text,
    };
    memset(held, 0, sizeof held);
    plain_rows[0] = (struct menu_row){0, 0};
    plain_rows[1] = (struct menu_row){1, 0};
    plain_rows[2] = (struct menu_row){ROW_END, 0};
    held[HIDDEN] = 1;
    Focalized_xppChoicesBind(&choices, storage, FOCALIZED_XPP_MAX_CHOICES);
    CHECK(Focalized_xppHiddenChoices(&hidden_model, HIDDEN, &choices));
    CHECK(choices.property == HIDDEN && choices.count == 2 && choices.current == 1);
    CHECK(Focalized_xppMenuChoiceText(&hidden_model, &choices.choice[0], caption, sizeof caption) &&
          !strcmp(caption, "FUNCTION 1"));
    CHECK(!Focalized_xppHiddenChoices(&hidden_model, PLAIN, &choices) && !choices.count);
}

/* The PLAIN setting's two values, listed as a picker reads them (row 1 of the one-tab model). */
static struct Focalized_XppChoice refusal_storage[FOCALIZED_XPP_MAX_CHOICES];
static struct Focalized_XppChoices choices;
static int open_picker(unsigned int row)
{
    const struct Focalized_XppMenuModel size_model = {
        .first_tab_key = TAB_KEY, .tabs = 1, .max_rows = 8, .value_word = 1, .use_menucom = 1,
        .text = text,
    };
    tab_rows[0] = (struct menu_row){1, SIZE_TABLE + 1};
    tab_rows[1] = (struct menu_row){2, PLAIN_TABLE + 1};
    tab_rows[2] = (struct menu_row){ROW_END, 0};
    plain_rows[0] = (struct menu_row){0, 0};
    plain_rows[1] = (struct menu_row){1, 0};
    plain_rows[2] = (struct menu_row){ROW_END, 0};
    tables[0] = (struct menu_table){.property = GROUP_PROPERTY, .rows = tab_rows};
    tables[SIZE_TABLE] = (struct menu_table){.property = IMAGE_SIZE, .rows = size_rows};
    tables[PLAIN_TABLE] = (struct menu_table){.property = PLAIN, .rows = plain_rows};
    Focalized_xppChoicesBind(&choices, refusal_storage, FOCALIZED_XPP_MAX_CHOICES);
    return Focalized_xppMenuChoices(&size_model, 0, 0, 0, row, &choices);
}

static void check_a_dependency_failure_does_not_grey_a_choice(void)
{
    /* All dependency levels zero (stock's APERTURE UNIT FOR CINEMA LENS, T NUMBER): the choice is
     * still published allowed; the non-XP4 apply refuses it as it did before the greying work. */
    held[PLAIN] = 0;
    dependency_blocked_property = PLAIN, dependency_blocked_key = 1;
    CHECK(open_picker(1));
    CHECK(choices.count == 2 && choices.allowed_count == 2);
    CHECK(choices.choice[0].allowed && choices.choice[1].allowed);
    CHECK(!Focalized_xppChoiceRefused(PLAIN, 1) && !Focalized_xppChoiceRefused(PLAIN, 0));
    CHECK(!Focalized_xppMenuApplyChoice(&choices, 1) && held[PLAIN] == 0);
    CHECK(Focalized_xppMenuApplyChoice(&choices, 0) && held[PLAIN] == 0);
    dependency_blocked_property = 0;
}

static void check_a_menucom_disabled_choice_is_published_disabled(void)
{
    held[PLAIN] = 0;
    menucom_disabled_property = PLAIN, menucom_disabled_key = 1;
    CHECK(open_picker(1));
    CHECK(choices.allowed_count == 1 && choices.choice[0].allowed && !choices.choice[1].allowed);
    CHECK(Focalized_xppChoiceRefused(PLAIN, 1) && !Focalized_xppChoiceRefused(PLAIN, 0));
    CHECK(!Focalized_xppMenuApplyChoice(&choices, 1) && held[PLAIN] == 0);
    menucom_disabled_property = 0;
}

static void check_a_check_box_is_disabled_only_when_menucom_disables_both_values(void)
{
    CHECK(!Focalized_xppToggleRefused(PLAIN));
    menucom_disabled_property = PLAIN, menucom_disabled_key = 1;
    CHECK(!Focalized_xppToggleRefused(PLAIN));
    menucom_disabled_other = 0;
    CHECK(Focalized_xppToggleRefused(PLAIN));
    menucom_disabled_other = ~0u;
    menucom_disabled_property = 0;
}

static void check_an_availability_table_locks_a_check_box_it_lists_with_one_value(void)
{
    avail_listed_property = PLAIN, avail_allowed_keys = 2; /* only checked */
    CHECK(Focalized_xppToggleRefused(PLAIN));
    avail_allowed_keys = 3;
    CHECK(!Focalized_xppToggleRefused(PLAIN));
    avail_allowed_keys = 0; /* absent from the table: both keys read 0 */
    CHECK(!Focalized_xppToggleRefused(PLAIN));
    avail_listed_property = PLAIN, avail_allowed_keys = 3;
    menucom_disabled_property = PLAIN, menucom_disabled_key = 1, menucom_disabled_other = 0;
    CHECK(Focalized_xppToggleRefused(PLAIN));
    menucom_disabled_other = ~0u;
    menucom_disabled_property = 0;
    avail_listed_property = 0;
}

static void check_an_allowed_choice_is_unchanged(void)
{
    held[PLAIN] = 0;
    CHECK(open_picker(1));
    CHECK(choices.allowed_count == 2 && choices.choice[0].allowed && choices.choice[1].allowed);
    CHECK(!Focalized_xppChoiceRefused(PLAIN, 0) && !Focalized_xppChoiceRefused(PLAIN, 1));
    CHECK(Focalized_xppMenuApplyChoice(&choices, 1) && held[PLAIN] == 1);
}

/* RECIPES before a recipe is applied: stock's getter answers value 0 for the row, but no value is in use, so none is the
 * current choice and MENU/OK on the first one applies it, also when it is the only one. */
static void check_nothing_in_use(void)
{
    static struct Focalized_XppChoice storage[FOCALIZED_XPP_MAX_CHOICES];
    struct Focalized_XppChoices choices;
    const unsigned char path[1] = {0};
    build(VALUES);
    CHECK(setp_effective_get(MOD_PROPERTY) == 0);
    for (mod_values = 1; mod_values <= 3; mod_values += 2) {
        for (mod_current = -1; mod_current <= (int)mod_values; ++mod_current) {
            const int in_use = mod_current >= 0 && mod_current < (int)mod_values;
            Focalized_xppChoicesBind(&choices, storage, FOCALIZED_XPP_MAX_CHOICES);
            CHECK(Focalized_xppMenuChoices(&model, 0, path, 0, 2, &choices) == 1);
            CHECK(choices.mod && choices.count == mod_values);
            CHECK(choices.current == (in_use ? (unsigned int)mod_current : choices.count));
        }
    }
}

int main(void)
{
    check_list(VALUES);
    check_list(MAX_VALUES);
    check_rows();
    check_unbound();
    check_kept();
    check_scale();
    check_nothing_in_use();
    check_filtered_list();
    check_a_hidden_rows_setting_keeps_its_choices();
    check_a_dependency_failure_does_not_grey_a_choice();
    check_a_menucom_disabled_choice_is_published_disabled();
    check_a_check_box_is_disabled_only_when_menucom_disables_both_values();
    check_an_availability_table_locks_a_check_box_it_lists_with_one_value();
    check_an_allowed_choice_is_unchanged();
    puts("xpp-menu-model choices: ok");
    return 0;
}
