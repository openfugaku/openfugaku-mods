/* Host check of FILM SIMULATION's row in the X-Processor 4 menu model (model.c, xt3_menu_model.c): a film whose key
 * is a filter in the list an ACROS or MONOCHROME row opens has that filter's badge and caption on the row, for the
 * still film setting and for a movie one of another property. A setting whose rows open lists of another kind has
 * none, whatever keys those lists hold. The tables are shaped as the X-S10 3.11's; test_film_group.py builds the
 * check once per body with its target facts. */
#include "focal_xpp_menu_model.h"
#include "focal_xt3_menu_model.h"
#include "xpp_menu_lists.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ROW_END 0x7ffffffeu
#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__, #condition); exit(1); } } while (0)

enum {
    FILM = FOCAL_XP4_PROPERTY_FILM, FILM_MOVIE = 0x1449, OTHER = 0x144a, ACROS_LIST = 0x1447,
    PROVIA = 0, ACROS_ROW = 0x12, ACROS = 0x13, ACROS_R = 0x14, UNLISTED = 0x55,
    BADGE = 0xff000900, /* badge of film `key`: BADGE + key; its caption: message 0x100 + key */
    LIVE = FOCAL_XP4_MENU_LIVE_PICKER_KIND, PAGE = FOCAL_XP4_MENU_PAGE_KIND,
};

static struct menu_resource film_words[2] = {{{0, BADGE + PROVIA, 0x100 + PROVIA}}, {{0}}};
static struct menu_resource filter_words[2] = {{{0, BADGE + ACROS, 0x100 + ACROS}},
                                               {{0, BADGE + ACROS_R, 0x100 + ACROS_R}}};
static struct menu_row filter_rows[] = {{ACROS, 0}, {ACROS_R, 0}, {ROW_END, 0}};
static struct menu_table filters = {.kind = LIVE, .property = ACROS_LIST, .rows = filter_rows,
                                    .resources = filter_words};
static struct menu_table pages = {.kind = PAGE, .property = ACROS_LIST, .rows = filter_rows,
                                  .resources = filter_words};
static struct menu_row film_rows[] = {{PROVIA, 0}, {ACROS_ROW, (uintptr_t)&filters}, {ROW_END, 0}};
static struct menu_row other_rows[] = {{PROVIA, 0}, {ACROS_ROW, (uintptr_t)&pages}, {ROW_END, 0}};
static struct menu_table still = {.kind = LIVE, .property = FILM, .rows = film_rows, .resources = film_words};
static struct menu_table movie = {.kind = LIVE, .property = FILM_MOVIE, .rows = film_rows, .resources = film_words};
static struct menu_table other = {.kind = LIVE, .property = OTHER, .rows = other_rows, .resources = film_words};
static struct menu_row tab_rows[] = {{1, (uintptr_t)&still}, {2, (uintptr_t)&movie}, {3, (uintptr_t)&other},
                                     {ROW_END, 0}};
static struct menu_resource tab_words[3];
static struct menu_row tabs_rows[2];
static struct menu_table tabs = {.kind = PAGE, .property = 9, .rows = tabs_rows};
static struct menu_table tab = {.kind = PAGE, .property = 9, .parent = (uintptr_t)&tabs, .rows = tab_rows,
                                .resources = tab_words};

static unsigned int held;
volatile unsigned char ui_mode = 3, input_record_mode, menu_open, menu_function_button, check_fn_index;

/* The model asks the tab table by key; every REC tab key answers the one tab here. */
struct menu_table *menu_table_by_key(unsigned int key) { (void)key; return &tab; }
void my_menu_tab_fill(unsigned int tab_key, unsigned int items_key, unsigned int first_item)
{
    (void)tab_key; (void)items_key; (void)first_item;
}
unsigned int menu_row_resource(unsigned int key, unsigned int row, unsigned int field)
{ (void)key; (void)row; (void)field; return 0; }
unsigned int setp_effective_get(unsigned int property) { (void)property; return held; }
int menucom_request(unsigned int property, unsigned int item) { (void)property; (void)item; return 0; }
unsigned int xpp_menu_property_values(unsigned int property) { (void)property; return 0; }
unsigned int xpp_menu_property_caption(unsigned int property) { (void)property; return 0; }
const struct menu_table *xpp_menu_property_page(unsigned int property) { (void)property; return 0; }

/* The model table names these; the row values here are badges, not text. */
const unsigned short *uilib_text_resolve(unsigned int id, unsigned int line) { (void)id; (void)line; abort(); }
int Focal_StockText_decode(const unsigned short *stock, char *out, unsigned int capacity, unsigned int flags)
{ (void)stock; (void)out; (void)capacity; (void)flags; abort(); }
unsigned int setp_get(unsigned int property, unsigned int index) { (void)property; (void)index; abort(); }
unsigned int conv_lookup(unsigned int property, unsigned int value, unsigned int in, unsigned int out)
{ (void)property; (void)value; (void)in; (void)out; abort(); }

/* Stock's own list stands on the row that opens the filters for a key it does not list. */
unsigned int menu_shown_value(unsigned int mode, unsigned int query, unsigned int table, unsigned int property)
{
    (void)mode; (void)query; (void)table; (void)property;
    return held == PROVIA ? PROVIA : ACROS_ROW;
}

/* Stock's (property, key) search: PROVIA's word for a key it does not know. */
unsigned int menu_value_resource(unsigned int key, unsigned int property, unsigned int value, unsigned int field)
{
    (void)key; (void)property;
    return value == ACROS_ROW ? 0 : film_words[0].words[field];
}

static void check_film(unsigned int row, unsigned int property)
{
    static const unsigned int films[] = {PROVIA, ACROS, ACROS_R};
    unsigned int index;
    for (index = 0; index < sizeof films / sizeof films[0]; ++index) {
        held = films[index];
        CHECK(Focalized_xt3MenuValueRowResource(0, property) == BADGE + held);
        CHECK(Focalized_xt3MenuListValueRowResource(0, 0, 0, row) == BADGE + held);
        CHECK(!Focalized_xt3MenuHeldRowPage(0, 0, 0, row)); /* the page drops the row word of a held page */
    }
}

int main(void)
{
    tabs_rows[0] = (struct menu_row){1, (uintptr_t)&tab};
    tabs_rows[1].key = ROW_END;
    CHECK(Focalized_xt3MenuTabCount() == 1);
    check_film(0, FILM);
    check_film(1, FILM_MOVIE);
    /* The same keys behind rows that open pages: stock's own row for the setting, as before. */
    held = ACROS_R;
    CHECK(Focalized_xt3MenuValueRowResource(0, OTHER) == 0);
#ifdef FOCAL_XT3_MENU_HELD_PAGE_VALUES
    CHECK(Focalized_xt3MenuHeldRowPage(0, 0, 0, 2));
#endif
    held = UNLISTED;
    CHECK(Focalized_xt3MenuValueRowResource(0, FILM_MOVIE) == 0);
    return 0;
}
