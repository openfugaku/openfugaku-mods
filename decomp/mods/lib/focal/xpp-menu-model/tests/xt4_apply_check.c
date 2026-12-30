/* A value chosen on the Focal page of the X-T4 2.12 (choices_apply_setparam.c, the target field setp_menu_open_bit)
 * over stand-ins for stock's routines: what reaches INPUT, and what the shooting task is handed and when. The body names no property-to-INPUT
 * sync (lib/stock-settings' test_xt4_names_no_input_sync says why), so the weak reference is null here as well. */
#include "focal_xpp_menu_model.h"
#include "xpp_menu_lists.h"
#include "xpp_menu_property.h"
#include "x70_lifetime.h"
#include "x70_menu.h"
#include <assert.h>

/* DUAL DISPLAY SETTING (UI_SETP_SPLIT_DISPLAY): its apply only stores the property, and its REC reader keeps
 * answering INPUT's copy until stock derives INPUT anew. FILM SIMULATION's apply sets INPUT itself. */
enum { DUAL_DISPLAY = 0x2b0, FILM = 0x100, MOD_ROW = 0x7101, REC = 3, MENU_OPEN_BIT = 2, OTHER_BIT = 0x40 };

struct input { unsigned int film, white_balance, iso, dual_display, power_save; };
static struct input input, shooting;
static unsigned int stored_dual_display;
static int publishes, level_3, blocked, menu_at_publish, notices, mod_choices;

volatile unsigned char ui_mode = REC, input_record_mode, menu_open, menu_function_button;
volatile unsigned int input_power_save_timing;

unsigned int setp_effective_get(unsigned int property)
{
    return property == DUAL_DISPLAY ? input.dual_display : input.film;
}
int avail_is_allowed(unsigned int mode, unsigned int property, unsigned int value)
{
    (void)mode; (void)property; (void)value;
    return 1;
}
int setp_check_dependencies(unsigned int level, unsigned int property, unsigned int row)
{
    (void)property; (void)row;
    return level == 3u ? level_3 : 1;
}
void ui_input_set_power_save_timing(unsigned int word) { input_power_save_timing = word; }
void setp_apply_row(unsigned int property, unsigned int value)
{
    assert(menu_open == 1);
    if (property == DUAL_DISPLAY) stored_dual_display = value;
    else input.film = value;
    /* Stock's applier ends by copying the menu session flag into the power-save word. */
    ui_input_set_power_save_timing(input_power_save_timing | MENU_OPEN_BIT);
}
int rec_setparam_blocked(void) { return blocked; }
int rec_setparam(void)
{
    ++publishes;
    menu_at_publish = menu_open;
    input.power_save = input_power_save_timing;
    shooting = input;
    return 0;
}

/* The timer a refused publish waits on; tick() is its time passing, up to the UI task. */
static void (*timer_due)(void);
int x70_timer_start(struct x70_timer *timer, unsigned int id, unsigned int ms, void (*callback)(void))
{
    (void)timer;
    assert(id == X70_TIMER_ONESHOT && ms == 100u && !timer_due);
    timer_due = callback;
    return 0;
}
int x70_menu_post(void (*callback)(void)) { callback(); return 0; }
static int tick(void)
{
    void (*const due)(void) = timer_due;
    timer_due = 0;
    if (due) due();
    return due != 0;
}

void menu_setparam(unsigned int property, unsigned int row, unsigned int flags)
{
    (void)property; (void)row;
    assert(flags == 0xf000u);
}
void ui_exe_record(unsigned int command, unsigned int a, unsigned int b, unsigned int c, unsigned int d)
{
    assert(!command && !a && !b && !c && !d);
}
void ui_setp_publish_after_apply(void) { ++notices; }
int xpp_menu_property_choose(unsigned int property, unsigned int key)
{
    assert(menu_open == 1 && property == MOD_ROW);
    ++mod_choices;
    return key == 1u;
}

/* The rest of choices.c lists a setting's values from the stock tables; no list is opened here. */
unsigned int menu_value_resource(unsigned int key, unsigned int property, unsigned int value, unsigned int field)
{
    (void)key; (void)property; (void)value; (void)field;
    return 0;
}
int menucom_request(unsigned int property, unsigned int item) { (void)property; (void)item; return 1; }
struct menu_table *menu_table_by_key(unsigned int key) { (void)key; return 0; }
unsigned int Focalized_xppMenuTabKey(const struct Focalized_XppMenuModel *model, unsigned int tab)
{
    (void)model; (void)tab;
    return 0;
}
unsigned int Focalized_xppRawRow(const struct Focalized_XppMenuModel *model, const struct menu_table *table,
                                 unsigned int shown)
{
    (void)model; (void)table;
    return shown;
}
const struct menu_table *Focalized_xppRowChild(const struct menu_table *table, unsigned int raw)
{
    (void)table; (void)raw;
    return 0;
}
unsigned int Focalized_xppFieldKey(const struct Focalized_XppField *field, unsigned int rank)
{
    (void)field;
    return rank;
}
unsigned int Focalized_xppShownKey(unsigned int property) { return property; }
unsigned int Focalized_xppSettingGet(unsigned int property) { return property; }
unsigned int Focalized_xppListedKey(unsigned int table, unsigned int property) { (void)table; return property; }
void Focalized_xppRowStatesForget(void) {}
int Focalized_xppRowState(unsigned int property, unsigned int key) { (void)property; (void)key; return 1; }
volatile unsigned char *Focalized_xppSlotByte(const struct Focalized_XppMenuModel *model,
                                              const struct menu_table *list, unsigned int property,
                                              unsigned int key, unsigned char *button)
{
    (void)model; (void)list; (void)property; (void)key; (void)button;
    return 0;
}
int Focalized_xppBindSlot(const struct Focalized_XppMenuModel *model, unsigned int property, unsigned int slot)
{
    (void)model; (void)property; (void)slot;
    return 0;
}
unsigned int xpp_menu_property_values(unsigned int property) { (void)property; return 0; }
const char *xpp_menu_property_label(unsigned int property, unsigned int index) { (void)property; (void)index; return 0; }
int xpp_menu_property_allowed(unsigned int property, unsigned int index) { (void)property; (void)index; return 1; }
int xpp_menu_property_keeps_open(unsigned int property, unsigned int index) { (void)property; (void)index; return 0; }
int xpp_menu_property_current(unsigned int property) { (void)property; return -1; }
const struct menu_table *xpp_menu_hidden_setting(unsigned int property) { (void)property; return 0; }
void xpp_menu_stock_like(unsigned int property, unsigned int *key) { (void)property; (void)key; }
int xpp_menu_stock_apply(unsigned int *args) { (void)args; return 0; }
int Focal_xt3QuickMovieApply(const unsigned int *row) { (void)row; return 0; }

static void start(void)
{
    input = (struct input){.film = 6, .white_balance = 3, .iso = 0x11};
    shooting = input;
    input_power_save_timing = OTHER_BIT;
    stored_dual_display = 0;
    publishes = notices = mod_choices = blocked = 0;
    level_3 = 1;
    menu_open = 0;
    menu_at_publish = -1;
}

static int same_picture_settings(void)
{
    return shooting.film == 6 && shooting.white_balance == 3 && shooting.iso == 0x11 &&
           input.film == 6 && input.white_balance == 3 && input.iso == 0x11;
}

int main(void)
{
    struct Focalized_XppChoices choices;
    struct Focalized_XppChoice choice;

    /* The value the REC reader does not show yet: stored, published, and nothing else in INPUT moves. */
    start();
    assert(Focalized_xppKeyApply(DUAL_DISPLAY, 1) == 1);
    assert(stored_dual_display == 1 && setp_effective_get(DUAL_DISPLAY) == 0 && notices == 1);
    assert(publishes == 1 && same_picture_settings());

    /* The publish follows the menu flag: the shooting task is never told that a menu is open. */
    assert(!menu_open && !menu_at_publish && shooting.power_save == OTHER_BIT && input_power_save_timing == OTHER_BIT);

    /* A setting whose apply reaches INPUT itself gets to the shooting task with the one publish. */
    start();
    assert(Focalized_xppKeyApply(FILM, 8) == 1);
    assert(publishes == 1 && shooting.film == 8 && shooting.white_balance == 3 && shooting.iso == 0x11);

    /* Stock names no publish for the setting, or refuses one now: none, and the bit is still cleared. */
    start();
    level_3 = 0;
    assert(Focalized_xppKeyApply(DUAL_DISPLAY, 1) == 1 && !publishes && input_power_save_timing == OTHER_BIT);
    start();
    blocked = 1;
    assert(Focalized_xppKeyApply(DUAL_DISPLAY, 1) == 1 && !publishes && input_power_save_timing == OTHER_BIT);

    /* The refused one is sent once stock takes it again, without the menu bit; it is given up after a minute, and
     * where stock's menu is open meanwhile. */
    for (int waits = 0; waits < 3; ++waits) assert(tick() && !publishes);
    blocked = 0;
    assert(tick() && publishes == 1 && !tick() && shooting.power_save == OTHER_BIT);
    start();
    blocked = 1;
    assert(Focalized_xppKeyApply(DUAL_DISPLAY, 1) == 1);
    int waits = 0;
    while (tick()) ++waits;
    assert(waits == 600 && !publishes);
    assert(Focalized_xppKeyApply(DUAL_DISPLAY, 1) == 1);
    menu_open = 1;
    assert(tick() && !tick() && !publishes);

    /* Stock's own menu holds the session: its close clears the bit and publishes. */
    start();
    menu_open = 1;
    assert(Focalized_xppKeyApply(DUAL_DISPLAY, 1) == 1 && !publishes && menu_open == 1);

    /* A mod's row goes to its mod, after which nothing is published here. */
    start();
    Focalized_xppChoicesBind(&choices, &choice, 1);
    choices.property = MOD_ROW;
    choices.count = choices.allowed_count = choices.mod = 1;
    choice.key = choice.allowed = 1;
    choice.property = MOD_ROW;
    assert(Focalized_xppMenuApplyChoice(&choices, 0) == 1 && mod_choices == 1 && !publishes);
    return 0;
}
