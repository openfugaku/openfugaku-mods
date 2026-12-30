/* Host check of the menu model's row rules (xt3_menu_model.c). A FLASH tab row has a value only from the flash unit
 * state stock's row-value reader asks for; a row, stock's or lib/menu's, leaves the list on answer 3.
 * test_menu_rows.py builds it once per body, with the body's target facts and, as CHECK_*, the numbers read from
 * that body's stock reader. */
#include "xt3_menu_model.c"

#include <stdio.h>
#include <stdlib.h>

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__, #condition); exit(1); } } while (0)

enum { FLASH_TAB, OTHER_TAB, OTHER_SETTING = 0x1ff };

static unsigned char record[0x40];
const unsigned char *flash_unit_record;
static unsigned int item_rule_asks;

struct menu_table *menu_table_by_key(unsigned int key) { (void)key; return 0; }
#ifdef FOCAL_XT3_MY_MENU_FIRST_ITEM
volatile unsigned char input_record_mode;
static unsigned int menu_filled, filled_tab;
void my_menu_tab_fill(unsigned int tab_key, unsigned int items_key, unsigned int first_item)
{
    CHECK(items_key == FOCAL_XT3_MY_MENU_ITEMS_KEY);
    CHECK(first_item == (tab_key == FOCAL_XP4_TAB_MY_MENU ? FOCAL_XT3_MY_MENU_FIRST_ITEM
                                                          : FOCAL_XT3_MY_MENU_MOVIE_FIRST_ITEM));
    filled_tab = tab_key;
    ++menu_filled;
}
#endif
int menucom_request(unsigned int property, unsigned int item) { (void)property; (void)item; abort(); }
static int row_answer;
int Focalized_xppRowState(unsigned int property, unsigned int item) { (void)property; (void)item; return row_answer; }
const struct menu_table *Focalized_xppRowChild(const struct menu_table *table, unsigned int row)
{ (void)table; (void)row; abort(); }
unsigned int xpp_menu_property_values(unsigned int property) { (void)property; return 0; }
unsigned int Focalized_xppShownKey(unsigned int property) { (void)property; return 0; }
int menu_value_hidden(unsigned int key, unsigned int property, unsigned int value)
{
    (void)value;
    CHECK(key == FOCALIZED_XT3_KEY_FLASH && property == OTHER_SETTING);
    ++item_rule_asks;
    return 1;
}

static void shown_from(unsigned int property, unsigned int first)
{
    unsigned int state;
    for (state = 0; state < 6; ++state) {
        /* Every other byte of the record says the opposite. */
        memset(record, state < first ? 0xff : 0, sizeof record);
        record[CHECK_STATE] = (unsigned char)state;
        CHECK(Focalized_xt3MenuValueHidden(FLASH_TAB, property) == (state < first));
    }
}

int main(void)
{
    xt3_shown_read = 1;
    xt3_shown_count = 2;
    xt3_shown_keys[FLASH_TAB] = FOCALIZED_XT3_KEY_FLASH;
    xt3_shown_keys[OTHER_TAB] = FOCALIZED_XT3_KEY_IMAGE_QUALITY;
    CHECK(Focalized_xt3MenuValueHidden(FLASH_TAB, CHECK_COMMANDER) == 1); /* no record yet */
    flash_unit_record = record;
    shown_from(CHECK_COMMANDER, 3);
    shown_from(CHECK_CHANNEL, 3);
    shown_from(CHECK_LED, 2);
    CHECK(item_rule_asks == 0);
    CHECK(Focalized_xt3MenuValueHidden(FLASH_TAB, OTHER_SETTING) == 1 && item_rule_asks == 1);
    CHECK(Focalized_xt3MenuValueHidden(OTHER_TAB, OTHER_SETTING) == 0 && item_rule_asks == 1);

    /* A stock row and a lib/menu row alike leave the list on answer 3 only. */
    for (row_answer = 0; row_answer < 4; ++row_answer) {
        CHECK(xt3_row_hidden(XT3_MENU_GROUP_PROPERTY, 1) == (row_answer == XT3_MENU_ITEM_HIDDEN));
        CHECK(xt3_row_hidden(XT3_MENU_GROUP_PROPERTY, XT3_MOD_ROW_KEY) == (row_answer == XT3_MENU_ITEM_HIDDEN));
    }

#ifdef FOCAL_XT3_MY_MENU_FIRST_ITEM
    /* Stock fills the MY MENU tab of the menu shown, each time the tabs are read. */
    CHECK(Focalized_xt3MenuTabCount() == 0 && menu_filled == 1 && filled_tab == FOCAL_XP4_TAB_MY_MENU);
    input_record_mode = FOCAL_XT3_RECORD_MODE_MOVIE;
    CHECK(Focalized_xt3MenuTabCount() == 0 && menu_filled == 2 && filled_tab == FOCAL_XT3_MY_MENU_MOVIE_TAB_KEY);
#endif
    return 0;
}
