#include "api.h"
#include "x70mod.h"
#include "../../include/fm_setting_applied.h"
#include "../../include/fm_stock_tone_range.h"
#include "stock_tone_range_rows.h"
#include "stock_tone_range.generated.h"
#include "x70_action_resources.h"
#include "x70_mod_settings.h"

/* The setting whose keys are SHOOTING MENU's rows. */
enum { SHOOTING_ROWS_SETTING = 5 };

static const struct { unsigned int setting, row; } stock[FM_STOCK_TONE_RANGE_COUNT] = {
    [FM_STOCK_TONE_RANGE_DYNAMIC_RANGE] = {SHOOTING_SETTING_DRANGE, SHOOTING_KEY_DRANGE},
    [FM_STOCK_TONE_RANGE_HIGHLIGHT] = {SHOOTING_SETTING_HIGHLIGHT, SHOOTING_KEY_HIGHLIGHT},
    [FM_STOCK_TONE_RANGE_SHADOW] = {SHOOTING_SETTING_SHADOW, SHOOTING_KEY_SHADOW},
};

X70_SHARED static unsigned int querying;
X70_SHARED static int started, row_open;
X70_SHARED static int (*is_held)(void);
X70_SHARED static void (*on_moved)(void);

int FM_StockToneRange_read(enum FM_StockToneRange setting)
{
    unsigned int id = stock[setting].setting;
    return uicom_map_setting_code(id, ui_profile_setting_read(id, 0, 0, 7), 1, 0);
}

void FM_StockToneRange_apply(enum FM_StockToneRange setting, int key)
{
    ui_apply_setting(stock[setting].setting, key);
}

bool FM_StockToneRange_available(enum FM_StockToneRange setting, int key)
{
    int status;
    ++querying;
    x70_mod_setting_availability_uncached(1);
    status = ui_setting_availability(stock[setting].setting, key);
    x70_mod_setting_availability_uncached(0);
    --querying;
    return status == 0;
}

int FM_StockToneRange_softestTone(void)
{
    return uicom_map_setting_code(SHOOTING_SETTING_HIGHLIGHT, 4, 3, 0);
}

int FM_StockToneRange_lastTone(void) { return 4; }

enum FM_StockToneRange FM_StockToneRange_named(unsigned int stock_setting)
{
    unsigned int i;
    for (i = 0; i < FM_STOCK_TONE_RANGE_COUNT; ++i)
        if (stock[i].setting == stock_setting) break;
    return (enum FM_StockToneRange)i;
}

/* Last stock call in the direct profile reload used by recipes and recalls.
 * 0x0107f660: ae43e2eb -> 0x00910520. Run stock reconciliation first. */
void ui_reconcile_record_setting_availability(int);
static void profile_reloaded(int reason)
{
    ui_reconcile_record_setting_availability(reason);
    if (on_moved) on_moved();
}
FM_HOOK_CALL(ui_caller_0107f668_helper_3,
              ui_reconcile_record_setting_availability, 1, profile_reloaded);

/* The three settings are applied by the owner itself, so their applications
 * never prompt it again. Otherwise a value stock does not keep (it stores
 * another DR than the one applied) is applied again for every application it
 * causes, an endless loop on the UI task. */
static void setting_applied(const struct FM_SettingApplied *applied)
{
    if (started && FM_StockToneRange_named(applied->setting) == FM_STOCK_TONE_RANGE_COUNT) on_moved();
}
FM_ON(FM_SettingApplied, setting_applied);

static int locked(unsigned int id, unsigned int key)
{
    unsigned int i;
    for (i = 0; i < FM_STOCK_TONE_RANGE_COUNT; ++i)
        if (id == stock[i].setting ||
            (id == SHOOTING_ROWS_SETTING && key == stock[i].row && !(row_open && !i))) break;
    return i < FM_STOCK_TONE_RANGE_COUNT && !querying && is_held();
}
static X70_SHARED struct x70_setting_constraint constraint = {.disabled = locked};

void FM_StockToneRange_setReason(uint32_t artwork) { constraint.reason = artwork; }
uint32_t FM_StockToneRange_rowArtwork(void) { return x70_action_resource_artwork(FM_STOCK_TONE_RANGE_CAPTION); }

bool FM_StockToneRange_start(int (*held)(void), void (*moved)(void), bool open_row)
{
    is_held = held;
    on_moved = moved;
    row_open = open_row;
    started = !x70_setting_constraint_register(&constraint);
    return started;
}
