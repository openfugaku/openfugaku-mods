/* X-T4 2.12: settings whose stock pages store them with more than, or something other than, the row apply that
 * lib/menu-provider-stock/xp4 uses. Each ends in the settings stock's own page leaves. */
#include "fm_stock_menu_xp4.h"
#include "fm_stock_settings_xp4.h"
#include "xt4_own_settings.h"
#include "xpp_menu_lists.h"

extern unsigned int setp_get(unsigned int property, unsigned int bank);
extern void setp_set(unsigned int property, unsigned int value, unsigned int bank);
extern unsigned int conv_lookup(unsigned int property, unsigned int value, unsigned int from, unsigned int to);

/* setp_conv_tables' columns; the settings in use are bank 0's. */
enum { KEY = 0, STORED = 1, IN_USE = 0 };

/* ---- FUNCTION SELECTION ------------------------------------------------- */

/* Where the dials, levers and switches stand, kept in settings of its own: a locked control reads from them. */
extern void lock_positions_record(void);
/* Drop the shutter speed (1), the aperture (2) or both (0) that a computer set. */
extern void remote_exposure_drop(unsigned int what, unsigned int also_kept);

enum {
    LOCK_STATE = FOCAL_XP4_PROPERTY_LOCK, LOCK_SELECTED = 2,
    LOCK_FIRST = FOCAL_XP4_PROPERTY_LOCK_FIRST, LOCK_LAST = FOCAL_XP4_PROPERTY_LOCK_LAST,
    LOCK_APERTURE = LOCK_FIRST + 1, LOCK_SHUTTER = LOCK_FIRST + 2, LOCK_MODE_DIAL = LOCK_FIRST + 7,
    LOCKED = 0, DROP_BOTH = 0, DROP_SHUTTER = 1, DROP_APERTURE = 2,
};

/* A box of the list. Stock takes the positions before it stores one, and as a control is freed while the
 * selected ones are locked, what a computer set for it goes. */
static enum FM_StockMenuXp4Own lock_choose(unsigned int property, unsigned int key)
{
    const unsigned int was = setp_get(property, IN_USE), now = conv_lookup(property, key, KEY, STORED);
    if (now == was) return FM_STOCK_MENU_OWN_DONE;
    lock_positions_record();
    setp_set(property, now, IN_USE);
    if (setp_get(property, IN_USE) != now) return FM_STOCK_MENU_OWN_REFUSED;
    if (was == LOCKED && setp_get(LOCK_STATE, IN_USE) == LOCK_SELECTED) {
        if (property == LOCK_APERTURE) remote_exposure_drop(DROP_APERTURE, 0);
        else if (property == LOCK_SHUTTER) remote_exposure_drop(DROP_SHUTTER, 0);
        else if (property == LOCK_MODE_DIAL) remote_exposure_drop(DROP_BOTH, 0);
    }
    return FM_STOCK_MENU_OWN_DONE;
}

/* ---- AF RANGE LIMITER --------------------------------------------------- */

/* Stock's list applies its rows through another setting, whose apply stores the list's own and hands AF the
 * range; that one reads nothing back. CUSTOM takes the range last set. */
static unsigned int range_held(unsigned int table, unsigned int property)
{
    (void)table;
    (void)property;
    return conv_lookup(FOCAL_XP4_PROPERTY_AF_RANGE, setp_get(FOCAL_XP4_PROPERTY_AF_RANGE, IN_USE), STORED, KEY);
}

static enum FM_StockMenuXp4Own range_choose(unsigned int key)
{
    const struct FM_Xp4SettingRows rows = {
        .property = FOCAL_XP4_PROPERTY_AF_RANGE_APPLY, .key = key, .native_key = key, .shown_key = range_held,
    };
    return FM_StockSettingsXp4ApplyRows(&rows).completion == FM_SETTING_COMMITTED ? FM_STOCK_MENU_OWN_DONE :
        FM_STOCK_MENU_OWN_REFUSED;
}

/* ---- CONNECTION MODE ---------------------------------------------------- */

/* Stock's list stores the mode as it is left. To and from the wireless one it also starts or stops the wireless
 * connection, a screen of its own: that goes on in stock's menu, on its list. */
extern int Focalized_xt3TreeHandOff(FM_MenuId id);

enum { CONNECTION = FOCAL_XP4_PROPERTY_CONNECTION, CONNECTION_WIRELESS = 3 };

static unsigned int connection_held(void)
{
    return conv_lookup(CONNECTION, setp_get(CONNECTION, IN_USE), STORED, KEY);
}

static enum FM_StockMenuXp4Own connection_choose(FM_MenuId id, unsigned int key)
{
    const unsigned int held = connection_held();
    if (held == key) return FM_STOCK_MENU_OWN_DONE;
    if (held == CONNECTION_WIRELESS || key == CONNECTION_WIRELESS)
        return Focalized_xt3TreeHandOff(id) ? FM_STOCK_MENU_OWN_DONE : FM_STOCK_MENU_OWN_REFUSED;
    setp_set(CONNECTION, conv_lookup(CONNECTION, key, KEY, STORED), IN_USE);
    return connection_held() == key ? FM_STOCK_MENU_OWN_DONE : FM_STOCK_MENU_OWN_REFUSED;
}

/* ---- EDIT/SAVE QUICK MENU ----------------------------------------------- */

/* Its list is the number of slots, and stock's OK on one opens the page that gives them their functions. Q's own
 * such page here shows the slots of the position the camera is in; the other's are given in stock's menu. */
extern int Focalized_xt3TreeQuickEdit(void);
extern volatile unsigned char input_record_mode;

static enum FM_StockMenuXp4Own slots_choose(FM_MenuId id, unsigned int property, unsigned int key)
{
    const struct FM_Xp4SettingRows rows = {.property = property, .key = key, .native_key = key};
    if (FM_StockSettingsXp4ApplyRows(&rows).completion != FM_SETTING_COMMITTED) return FM_STOCK_MENU_OWN_REFUSED;
    if ((property == FOCAL_XP4_PROPERTY_QUICK_COUNT_MOVIE) != (input_record_mode == FOCAL_XT3_RECORD_MODE_MOVIE) ||
        !Focalized_xt3TreeQuickEdit())
        (void)Focalized_xt3TreeHandOff(id);
    return FM_STOCK_MENU_OWN_DONE;
}

/* ---- START TIME SETTING ------------------------------------------------- */

/* CURRENT TIME starts the time code at the clock, as stock's row does without a question. RESET asks one, which stock's
 * menu shows. While a movie records no menu opens, and stock's answer dims the row. */
extern void ui_exe_record(unsigned int command, unsigned int a, unsigned int b, unsigned int c, unsigned int d);
extern void time_code_setup(void);

enum { START_TIME = FOCAL_XP4_PROPERTY_START_TIME, START_TIME_NOW = 1, UI_COMMAND_TIME_CODE = 0x2e, TIME_CODE_CLOCK = 1 };

static int start_time_now(void)
{
    if (!FM_StockSettingsXp4OnUiTask()) return 0;
    ui_exe_record(UI_COMMAND_TIME_CODE, TIME_CODE_CLOCK, 0, 0, 0);
    time_code_setup();
    ui_exe_record(0, 0, 0, 0, 0);
    return 1;
}

void FM_StockMenu_xp4OwnRow(const struct menu_table *table, unsigned int raw, struct FM_StockMenuXp4OwnRow *out)
{
    if (table->property == START_TIME) {
        out->command = table->rows[raw].key == START_TIME_NOW;
        return;
    }
    Focalized_xt4MyMenuRow(table, raw, out);
}

int FM_StockMenu_xp4OwnRun(const struct menu_table *table, unsigned int raw)
{
    if (table->property == START_TIME) return table->rows[raw].key == START_TIME_NOW && start_time_now();
    return Focalized_xt4MyMenuRun(table, raw);
}

enum FM_StockMenuXp4Own FM_StockMenu_xp4OwnApply(FM_MenuId id, unsigned int property, unsigned int key)
{
    if (!FM_StockSettingsXp4OnUiTask()) return FM_STOCK_MENU_NOT_OWN;
    if (Focalized_xt4MyMenuOwns(property)) {
        unsigned int raw;
        const struct menu_table *table = FM_StockMenu_xp4Row(id, &raw);
        return table ? Focalized_xt4MyMenuChoose(table, raw, property, key) : FM_STOCK_MENU_OWN_REFUSED;
    }
    if (property >= LOCK_FIRST && property <= LOCK_LAST) return lock_choose(property, key);
    if (property == FOCAL_XP4_PROPERTY_QUICK_COUNT || property == FOCAL_XP4_PROPERTY_QUICK_COUNT_MOVIE)
        return slots_choose(id, property, key);
    if (property == CONNECTION) return connection_choose(id, key);
    if (property == FOCAL_XP4_PROPERTY_AF_RANGE) return range_choose(key);
    return FM_STOCK_MENU_NOT_OWN;
}
