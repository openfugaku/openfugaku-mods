/* Host check of the film badge of a custom setting's slot in the X-Processor 4 menu model (xt3_menu_model.c): the film
 * stored for the slot's profile, read through the entry of stock's settings getter that takes four arguments. On a body
 * whose getter takes a fifth, the copy C1..C4 are read from (XPP_BACKUP_GET_COPY_ARGUMENT), a four-argument call of the
 * getter itself reads the copy an unset stack word picks. test_film_group.py builds the check once per body with its
 * target facts. */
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
    FILM = FOCAL_XP4_PROPERTY_FILM, SLOT = FOCAL_XP4_PROPERTY_CUSTOM_SELECT, SLOTS = 4,
    BADGE = 0xff000900, /* badge of film `key`: BADGE + key */
    PROFILE_OFFSET = 1, STORED_OFFSET = 0x20,
    PAGE = FOCAL_XP4_MENU_PAGE_KIND,
};

static struct menu_resource slot_words[SLOTS];
static struct menu_row slot_rows[SLOTS + 1] = {{0, 0}, {1, 0}, {2, 0}, {3, 0}, {ROW_END, 0}};
static struct menu_table slots = {.kind = PAGE, .property = SLOT, .rows = slot_rows, .resources = slot_words};
static struct menu_row tab_rows[] = {{1, (uintptr_t)&slots}, {ROW_END, 0}};
static struct menu_resource tab_words[1];
static struct menu_row tabs_rows[2];
static struct menu_table tabs = {.kind = PAGE, .property = 9, .rows = tabs_rows};
static struct menu_table tab = {.kind = PAGE, .property = 9, .parent = (uintptr_t)&tabs, .rows = tab_rows,
                                .resources = tab_words};

volatile unsigned char ui_mode = 3, input_record_mode, menu_open, menu_function_button, check_fn_index;

struct menu_table *menu_table_by_key(unsigned int key) { (void)key; return &tab; }
void my_menu_tab_fill(unsigned int tab_key, unsigned int items_key, unsigned int first_item)
{
    (void)tab_key; (void)items_key; (void)first_item;
}
unsigned int menu_row_resource(unsigned int key, unsigned int row, unsigned int field)
{ (void)key; (void)row; (void)field; return 0; }
int menucom_request(unsigned int property, unsigned int item) { (void)property; (void)item; return 0; }
unsigned int xpp_menu_property_values(unsigned int property) { (void)property; return 0; }
unsigned int xpp_menu_property_caption(unsigned int property) { (void)property; return 0; }
const struct menu_table *xpp_menu_property_page(unsigned int property) { (void)property; return 0; }
const unsigned short *uilib_text_resolve(unsigned int id, unsigned int line) { (void)id; (void)line; abort(); }
int Focal_StockText_decode(const unsigned short *stock, char *out, unsigned int capacity, unsigned int flags)
{ (void)stock; (void)out; (void)capacity; (void)flags; abort(); }
unsigned int menu_shown_value(unsigned int mode, unsigned int query, unsigned int table, unsigned int property)
{ (void)mode; (void)query; (void)table; (void)property; return 0; }
unsigned int setp_effective_get(unsigned int property) { (void)property; return 0; }
unsigned int setp_get(unsigned int property, unsigned int index) { (void)property; (void)index; abort(); }

unsigned int menu_value_resource(unsigned int key, unsigned int property, unsigned int value, unsigned int field)
{
    (void)key; (void)field;
    CHECK(property == FILM);
    return BADGE + value;
}

/* The slot's profile, and a film's key from its stored code. */
unsigned int conv_lookup(unsigned int property, unsigned int value, unsigned int in, unsigned int out)
{
    if (property == SLOT) {
        CHECK(in == 0 && out == 1);
        return value + PROFILE_OFFSET;
    }
    CHECK(property == FILM && in == 1 && out == 0);
    return value - STORED_OFFSET;
}

static unsigned int stored_film(unsigned int property, unsigned int bank, unsigned int stored, unsigned int profile)
{
    CHECK(property == FILM && !bank && !stored);
    return profile + STORED_OFFSET;     /* profile n holds film n */
}

unsigned int backup_get(unsigned int property, unsigned int bank, unsigned int stored, unsigned int profile)
{
#ifdef XPP_BACKUP_GET_COPY_ARGUMENT
    fprintf(stderr, "the getter was called without its fifth argument\n");
    exit(1);
#endif
    return stored_film(property, bank, stored, profile);
}

unsigned int backup_get_by_profile(unsigned int property, unsigned int bank, unsigned int stored, unsigned int profile)
{
    return stored_film(property, bank, stored, profile);
}

int main(void)
{
    static const unsigned char path[1] = {0};
    unsigned int slot;
    tabs_rows[0] = (struct menu_row){1, (uintptr_t)&tab};
    tabs_rows[1].key = ROW_END;
    CHECK(Focalized_xt3MenuTabCount() == 1);
    for (slot = 0; slot < SLOTS; ++slot)
        CHECK(Focalized_xt3MenuCustomRowResource(0, path, 1, slot) == BADGE + slot + PROFILE_OFFSET);
    return 0;
}
