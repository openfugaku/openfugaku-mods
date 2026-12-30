/* Host check of a list whose first row opens a second list, as FACE/EYE DETECTION SETTING's does, in the X-Processor 4
 * menu model (model.c, xt3_menu_model.c): stock's getter answers the second setting with the value now in effect
 * unless stock's own menu is open, and the row wants the choice that is stored. The settings a body names
 * (FOCAL_XT3_MENU_STORED_CHOICES) read the stored choice while the first setting is on and while it is off; any other
 * setting reads what the getter answers. A list a body names in FOCAL_XT3_MENU_SECOND_LIST_VALUES shows its second
 * list's value though the held row has a word of its own. test_film_group.py builds the check once per body with
 * its target facts. */
#include "focal_xpp_menu_model.h"
#include "focal_xt3_menu_model.h"
#include "xpp_menu_lists.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#define ROW_END 0x7ffffffeu
#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__, #condition); exit(1); } } while (0)

enum {
    PLAIN = 0x1450,       /* a setting no body names */
    ON = 0, OFF = 1, OFF_WORD = 0xb12, ON_WORD = 0xb11, STORED_OFFSET = 0x20,
    EYES_OFF = 3, EYES = 4, EYE_ICON = 0xff000ad0,
    PAGE = FOCAL_XP4_MENU_PAGE_KIND,
};

static struct menu_resource eye_words[EYES] = {{{0, EYE_ICON + EYES_OFF}}, {{0, EYE_ICON}}, {{0, EYE_ICON + 1}},
                                               {{0, EYE_ICON + 2}}};
static struct menu_row eye_rows[EYES + 1] = {{EYES_OFF, 0}, {0, 0}, {1, 0}, {2, 0}, {ROW_END, 0}};
static struct menu_table eyes = {.kind = PAGE, .rows = eye_rows, .resources = eye_words};
static struct menu_resource face_words[2] = {{{0, 0}}, {{0, OFF_WORD}}};
static struct menu_row face_rows[] = {{ON, (uintptr_t)&eyes}, {OFF, 0}, {ROW_END, 0}};
static struct menu_table faces = {.kind = PAGE, .rows = face_rows, .resources = face_words};
static struct menu_row tab_rows[] = {{1, (uintptr_t)&faces}, {ROW_END, 0}};
static struct menu_resource tab_words[1];
static struct menu_row tabs_rows[2];
static struct menu_table tabs = {.kind = PAGE, .property = 9, .rows = tabs_rows};
static struct menu_table tab = {.kind = PAGE, .property = 9, .parent = (uintptr_t)&tabs, .rows = tab_rows,
                                .resources = tab_words};

static unsigned int face, eye;
volatile unsigned char ui_mode = 3, input_record_mode, menu_open, menu_function_button, check_fn_index;

struct menu_table *menu_table_by_key(unsigned int key) { (void)key; return &tab; }
void my_menu_tab_fill(unsigned int tab_key, unsigned int items_key, unsigned int first_item)
{
    (void)tab_key; (void)items_key; (void)first_item;
}
unsigned int menu_row_resource(unsigned int key, unsigned int row, unsigned int field)
{ (void)key; (void)row; (void)field; return 0; }
static int row_state;       /* stock's answer for every row: 0 shown, 2 disabled */
int menucom_request(unsigned int property, unsigned int item) { (void)property; (void)item; return row_state; }
unsigned int xpp_menu_property_values(unsigned int property) { (void)property; return 0; }
unsigned int xpp_menu_property_caption(unsigned int property) { (void)property; return 0; }
const struct menu_table *xpp_menu_property_page(unsigned int property) { (void)property; return 0; }
const unsigned short *uilib_text_resolve(unsigned int id, unsigned int line) { (void)id; (void)line; abort(); }
int Focal_StockText_decode(const unsigned short *stock, char *out, unsigned int capacity, unsigned int flags)
{ (void)stock; (void)out; (void)capacity; (void)flags; abort(); }
unsigned int menu_value_resource(unsigned int key, unsigned int property, unsigned int value, unsigned int field)
{ (void)key; (void)property; (void)value; (void)field; return 0; }

/* Stock's getter away from its own menu: no eye choice is in effect while face detection is off. */
unsigned int setp_effective_get(unsigned int property)
{
    if (property == faces.property) return face;
    return face == OFF ? EYES_OFF : eye;
}

/* The stored value and its conversion to a row key (table word 1 to word 0). */
unsigned int setp_get(unsigned int property, unsigned int index)
{
    CHECK(property == eyes.property && !index);
    return eye + STORED_OFFSET;
}
unsigned int conv_lookup(unsigned int property, unsigned int value, unsigned int in, unsigned int out)
{
    CHECK(property == eyes.property && in == 1 && out == 0);
    return value - STORED_OFFSET;
}
unsigned int menu_shown_value(unsigned int mode, unsigned int query, unsigned int table, unsigned int property)
{ (void)mode; (void)query; (void)table; (void)property; return face; }

static void check_eyes(unsigned int list, unsigned int property, int stored)
{
    faces.property = (unsigned short)list;
    eyes.property = (unsigned short)property;
    for (face = ON; face <= OFF; ++face)
        for (eye = 0; eye < EYES; ++eye) {
            unsigned int shown = stored || face == ON ? eye : EYES_OFF;
            CHECK(Focalized_xppShownKey(property) == shown);
            CHECK(Focalized_xppSettingGet(property) == shown);
#ifdef FOCAL_XT3_MENU_ROW_CHOICE_LISTS
            /* The tab's row: the eye choice while face detection is on; OFF is the list's own row word. */
            if (stored)
                CHECK(Focalized_xt3MenuRowChoiceResource(0, 0, 0, 0) == (face == ON ? EYE_ICON + eye : 0));
#endif
        }
}

/* The held row's own word: a row-choice list keeps it, a second-list value goes before it, but not on a disabled row. */
static void check_second_value(unsigned int list, int named)
{
    faces.property = (unsigned short)list;
    eyes.property = PLAIN;
    face_words[ON].words[1] = ON_WORD;
    for (face = ON; face <= OFF; ++face)
        for (eye = 0; eye < EYES; ++eye)
            CHECK(Focalized_xt3MenuRowChoiceResource(0, 0, 0, 0) == (named && face == ON ? EYE_ICON + eye : 0));
    face = ON;
    eye = 0;
    row_state = 2;
    CHECK(!Focalized_xt3MenuRowChoiceResource(0, 0, 0, 0));
    row_state = 0;
    face_words[ON].words[1] = 0;
}

int main(void)
{
    tabs_rows[0] = (struct menu_row){1, (uintptr_t)&tab};
    tabs_rows[1].key = ROW_END;
    CHECK(Focalized_xt3MenuTabCount() == 1);
    check_eyes(PLAIN - 1, PLAIN, 0);
    check_second_value(PLAIN - 1, 0);
#ifdef FOCAL_XT3_MENU_SECOND_LIST_VALUES
    {
        static const unsigned short second[] = {FOCAL_XT3_MENU_SECOND_LIST_VALUES};
        unsigned int at;
        for (at = 0; at < sizeof second / sizeof second[0]; ++at) check_second_value(second[at], 1);
    }
#endif
#ifdef FOCAL_XT3_MENU_STORED_CHOICES
    {
        static const unsigned short named[] = {FOCAL_XT3_MENU_STORED_CHOICES};
        static const unsigned short lists[] = {FOCAL_XT3_MENU_ROW_CHOICE_LISTS};
        unsigned int at;
        for (at = 0; at < sizeof named / sizeof named[0]; ++at) check_eyes(lists[at], named[at], 1);
    }
#endif
    return 0;
}
