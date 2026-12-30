/* Host check of a group of fields, GRAIN EFFECT's ROUGHNESS and SIZE, in the X-Processor 4 menu model (model.c,
 * xt3_menu_model.c): the rows of such a table have no caption, and the name stock writes at each field is in another
 * word of the row's record. Each table here has the words of a stock one (read from the X-S10 3.11's, the same on
 * the X-T4 2.12 and the X-E4 2.01; the X-T3 5.11 has the AF-C one). The list row of a field shows its name and the
 * value it holds, and the row of GRAIN EFFECT itself what stock's row shows: a badge for the two values, or OFF.
 * test_film_group.py builds the check once per body with its target facts. */
#include "focal_xpp_menu_model.h"
#include "focal_xt3_menu_model.h"
#include "focal_xt3_stock_ids.h"
#include "xpp_menu_lists.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ROW_END 0x7ffffffeu
#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__, #condition); exit(1); } } while (0)

enum {
    GROUPS = 4, FIELDS = 3, TITLE = 0x407, ROUGHNESS = 0xb74, SIZE = 0xb75,
    TRACKING = 0x6a2, SPEED = 0x6a8, ZONE = 0x6ac, EXPLAINED = 0x6b0,
    STRONG = 0x356, WEAK = 0x357, OFF = 0x358, GROUP = 0x1460, FIELD = 0x1470,
};

/* The word of the name every field of the group must have, 0 for a field stock writes no name at. */
static const struct {
    unsigned int fields, title[FIELDS], description[FIELDS], name[FIELDS];
} groups[GROUPS] = {
    {2, {TITLE, TITLE}, {ROUGHNESS, SIZE}, {ROUGHNESS, SIZE}},                          /* GRAIN EFFECT */
    {3, {TRACKING, SPEED, ZONE}, {EXPLAINED, EXPLAINED + 1, EXPLAINED + 2}, {TRACKING, SPEED, ZONE}}, /* AF-C CUSTOM */
    {3, {TITLE, TITLE, TITLE}, {0}, {0}},                                               /* digits */
    {2, {0, TITLE}, {0, SIZE}, {0, SIZE}},                                              /* GRAIN EFFECT on an Fn button */
};

static struct menu_resource value_words[3] = {{{0, 0, STRONG}}, {{0, 0, WEAK}}, {{0, 0, OFF}}};
static struct menu_row value_rows[] = {{0, 0}, {1, 0}, {2, 0}, {ROW_END, 0}};
static struct menu_table values[FIELDS];
static struct menu_resource group_words[GROUPS][FIELDS], tab_words[GROUPS];
static struct menu_row group_rows[GROUPS][FIELDS + 1], tab_rows[GROUPS + 1], tabs_rows[2];
static struct menu_table group[GROUPS];
static struct menu_table tabs = {.kind = FOCAL_XP4_MENU_PAGE_KIND, .property = 9, .rows = tabs_rows};
static struct menu_table tab = {.kind = FOCAL_XP4_MENU_PAGE_KIND, .property = 9, .parent = (uintptr_t)&tabs,
                                .rows = tab_rows, .resources = tab_words};
volatile unsigned char ui_mode = 3, input_record_mode, menu_open, menu_function_button, check_fn_index;

struct menu_table *menu_table_by_key(unsigned int key) { (void)key; return &tab; }
void my_menu_tab_fill(unsigned int tab_key, unsigned int items_key, unsigned int first_item)
{
    (void)tab_key; (void)items_key; (void)first_item;
}
unsigned int menu_row_resource(unsigned int key, unsigned int row, unsigned int field)
{ (void)key; return tab_words[row].words[field]; }
int menucom_request(unsigned int property, unsigned int item) { (void)property; (void)item; return 0; }
unsigned int xpp_menu_property_values(unsigned int property) { (void)property; return 0; }
unsigned int xpp_menu_property_caption(unsigned int property) { (void)property; return 0; }
const struct menu_table *xpp_menu_property_page(unsigned int property) { (void)property; return 0; }
unsigned int menu_value_resource(unsigned int key, unsigned int property, unsigned int value, unsigned int field)
{ (void)key; (void)property; return value_words[value].words[field]; }
unsigned int menu_shown_value(unsigned int mode, unsigned int query, unsigned int table, unsigned int property)
{ (void)mode; (void)query; (void)table; (void)property; abort(); }
unsigned int setp_get(unsigned int property, unsigned int index) { (void)property; (void)index; abort(); }
unsigned int conv_lookup(unsigned int property, unsigned int value, unsigned int in, unsigned int out)
{ (void)property; (void)value; (void)in; (void)out; abort(); }
int Focalized_xppModValueText(unsigned int property, unsigned int value, char *out, unsigned int capacity)
{ (void)property; (void)value; (void)out; (void)capacity; return 0; }
int Focalized_xppToggleRefused(unsigned int property) { (void)property; return 0; }
/* The second field holds the second value, the others the first, until a check says otherwise. */
static unsigned int held[FIELDS] = {0, 1, 0};
unsigned int setp_effective_get(unsigned int property)
{
    if (property == FOCAL_XP4_PROPERTY_GRAIN_ROUGHNESS) return held[0];
    CHECK(property >= FIELD && property < FIELD + FIELDS);
    return held[property - FIELD];
}

/* A message id is its own text here. */
static unsigned short message[2];
const unsigned short *uilib_text_resolve(unsigned int id, unsigned int line)
{
    CHECK(!line);
    message[0] = (unsigned short)id;
    return message;
}
int Focal_StockText_decode(const unsigned short *stock, char *out, unsigned int capacity, unsigned int flags)
{
    (void)flags;
    return snprintf(out, capacity, "%#x", stock[0]) > 0;
}
void Focal_textSet(struct Focal_Text *text, const char *utf8) { snprintf(text->utf8, sizeof text->utf8, "%s", utf8); }

int main(void)
{
    unsigned int at, field;
    tabs_rows[0] = (struct menu_row){1, (uintptr_t)&tab};
    tabs_rows[1].key = ROW_END;
    for (field = 0; field < FIELDS; ++field)
        values[field] = (struct menu_table){.kind = FOCAL_XP4_MENU_PAGE_KIND, .property = (unsigned short)(FIELD + field),
                                            .rows = value_rows, .resources = value_words};
    for (at = 0; at < GROUPS; ++at) {
        for (field = 0; field < groups[at].fields; ++field) {
            group_rows[at][field] = (struct menu_row){field, (uintptr_t)&values[field]};
            group_words[at][field].words[0] = groups[at].title[field];
            group_words[at][field].words[3] = groups[at].description[field];
        }
        group_rows[at][field].key = ROW_END;
        group[at] = (struct menu_table){.kind = FOCAL_XP4_MENU_PAGE_KIND, .property = (unsigned short)(GROUP + at),
                                        .rows = group_rows[at], .resources = group_words[at]};
        tab_rows[at] = (struct menu_row){1 + at, (uintptr_t)&group[at]};
    }
    tab_rows[at].key = ROW_END;
    CHECK(Focalized_xt3MenuTabCount() == 1);
    for (at = 0; at < GROUPS; ++at) {
        struct Focalized_XppFields fields;
        const unsigned char path[] = {(unsigned char)at};
        CHECK(Focalized_xt3MenuFieldGroup(0, 0, 0, at, &fields) && fields.count == groups[at].fields);
        for (field = 0; field < fields.count; ++field) {
            struct Focal_Row row;
            char name[16];
            int listed = Focalized_xt3MenuListRow(0, path, 1, field, &row);
            CHECK(fields.field[field].name == groups[at].name[field]);
            CHECK(listed == (groups[at].name[field] != 0));
            if (!listed) continue;
            snprintf(name, sizeof name, "%#x", groups[at].name[field]);
            CHECK(!strcmp(row.label.utf8, name));
            CHECK(!strcmp(row.value.utf8, field == 1 ? "0x357" : "0x356"));
        }
        CHECK(!Focalized_xt3MenuGrainResource(&fields)); /* none of these is GRAIN EFFECT by its setting */
    }
#ifdef GRAIN_BADGES
    {   /* The badges stock's own list drew for STRONG and WEAK, LARGE and SMALL (X-S10 3.11, emulator). */
        static const unsigned int badges[2][2] = GRAIN_BADGES;
        struct Focalized_XppFields fields;
        values[0].property = FOCAL_XP4_PROPERTY_GRAIN_ROUGHNESS;
        CHECK(Focalized_xt3MenuFieldGroup(0, 0, 0, 0, &fields));
        for (held[0] = 0; held[0] < 2; ++held[0])
            for (held[1] = 0; held[1] < 2; ++held[1])
                CHECK(Focalized_xt3MenuGrainResource(&fields) == badges[held[0]][held[1]]);
        held[0] = 2;
        for (held[1] = 0; held[1] < 2; ++held[1]) CHECK(Focalized_xt3MenuGrainResource(&fields) == OFF);
    }
#endif
    return 0;
}
